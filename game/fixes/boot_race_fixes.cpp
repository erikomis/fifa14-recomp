// Fixes and guards for the intermittent "Call to invalid or unregistered
// function at guest address 0x00000000" stops during FIFA 14's boot/loading.
// Same engine family as World Cup 14 (see that port's boot_race_fixes.cpp and
// lua_errors.cpp); the addresses below are FIFA 14's.
//
// 1. Lua errors (FIX; called from 0x8385D35C, preceded by "KeBugCheckEx 0").
//    default.xex embeds Lua 5.1. sub_838570F8 is luaD_rawrunprotected: it links
//    a lua_longjmp into L->errorJmp (L+112), calls setjmp (sub_8398AB00) and
//    runs a function. sub_83857AD0 is luaD_throw: it longjmps (sub_8398C2F0)
//    back. Recompiled, the guest longjmp only restores the guest registers and
//    then *returns* into luaD_throw, which goes on to the panic path and
//    exit() (sub_824B5FA8 -> KeBugCheck(0), which the POSIX runtime survives
//    once), then returns into code that believed the throw never returns:
//    tryfuncTM (sub_838575D8, "attempt to call a nil value") grows the stack
//    of a garbage lua_State and luaM_realloc_ (sub_8385D330) calls
//    g->frealloc == 0. Any script error the game itself catches with pcall
//    ended the game that way; whether a script errors during loading depends
//    on what the other loading threads have registered by then.
//    Both functions are done with the host's setjmp/longjmp instead, exactly
//    as in the World Cup 14 port (frame layout checked: identical).
//
// 2. Guards (MITIGATION + LOG; root causes not proven from the code). Three
//    places call through an object another thread has not finished with. Each
//    guard only acts when the original would call address 0 (= stop the
//    game), and logs what it saw so the real race can be found:
//    - sub_83689B98 (called from 0x83689C64): the 2D batch draw binds the up
//      to four textures of the batch's texture set (r7) through vtable slot
//      44. Seen with slot 0 = 0x0000A520 / 0x0000A200: not an object. The
//      batch is dropped for that frame.
//    - sub_8248ACE8 (called from 0x8248AD4C): the message dispatcher calls
//      vtable slot 0 of every handler of a message's handler list. Seen with
//      a list element = 0x0000A12C. The rest of that list is skipped.
//    - sub_83AE4C48 (called from 0x83AE4FCC): hands out the pre-made object
//      cached in the table at this+16 through its vtable slot 36. Seen with
//      an object whose vtable (or that slot) was still 0. It waits a moment
//      for the object (capped), else returns the function's own error (-1).
//    Also logging only: sub_83689278 / sub_83689B98 report when two threads
//    are inside the (lock-free, single-threaded by design) 2D batcher at once.

#include <atomic>
#include <chrono>
#include <csetjmp>
#include <thread>
#include <vector>

#include <rex/hook.h>
#include <rex/logging.h>
#include <rex/ppc/func.h>
#include <rex/system/kernel_state.h>
#include <rex/system/xthread.h>
#include <rex/types.h>

REX_EXTERN(__imp__sub_83857AD0);
REX_EXTERN(__imp__sub_83689B98);
REX_EXTERN(__imp__sub_83689278);
REX_EXTERN(__imp__sub_83AE4C48);

bool Fifa14RepairTextureSet(uint32_t set);  // ui_object_watch.cpp

namespace {

uint32_t Load(uint32_t address) {
  return *REX_KERNEL_MEMORY()->TranslateVirtual<rex::be<uint32_t>*>(address);
}
void Store(uint32_t address, uint32_t value) {
  *REX_KERNEL_MEMORY()->TranslateVirtual<rex::be<uint32_t>*>(address) = value;
}

// Would "object->vtable[slot_offset / 4]()" call address 0 (or go through a
// value that is not a pointer at all)? Reads only what the original reads.
bool CallWouldBeNull(uint32_t object, uint32_t slot_offset) {
  if (object < 0x10000) return true;
  uint32_t vtable = Load(object);
  if (vtable < 0x10000) return true;
  return Load(vtable + slot_offset) == 0;
}

uint32_t CurrentThreadId() {
  return rex::system::XThread::GetCurrentThreadId();
}

// ---------------------------------------------------------------------------
// 1. Lua
// ---------------------------------------------------------------------------
// lua_State and the protected call's frame, from sub_838570F8 / sub_83857AD0.
constexpr uint32_t kErrorJmp = 112;    // lua_State: the innermost lua_longjmp
constexpr uint32_t kFrameSize = 1472;  // the original's guest frame
constexpr uint32_t kLongJmp = 80;      // its lua_longjmp, in that frame
constexpr uint32_t kPrevious = 0;      // lua_longjmp: the enclosing one
constexpr uint32_t kStatus = 1360;     // lua_longjmp: the error code (frame+1440)

struct ProtectedCall {
  uint32_t long_jmp;  // its lua_longjmp (guest)
  std::jmp_buf* host;
};
// The protected calls running on this thread, innermost last.
thread_local std::vector<ProtectedCall> g_protected_calls;
std::atomic<uint32_t> g_caught_errors{0};

// ---------------------------------------------------------------------------
// 2. Guards
// ---------------------------------------------------------------------------
constexpr uint32_t kMaxGuardLogs = 20;
std::atomic<uint32_t> g_batch_logs{0};
std::atomic<uint32_t> g_dispatch_logs{0};
std::atomic<uint32_t> g_cache_logs{0};
std::atomic<uint32_t> g_batch_overlap_logs{0};

// Which thread is inside the 2D batcher (0 = none). Logging only.
std::atomic<uint32_t> g_batch_thread{0};
thread_local int g_batch_depth = 0;

struct BatchUse {
  BatchUse(const char* where, uint32_t object, uint32_t lr) {
    if (g_batch_depth++ == 0) {
      uint32_t self = CurrentThreadId();
      uint32_t other = g_batch_thread.exchange(self);
      if (other && other != self && g_batch_overlap_logs.fetch_add(1) < 10) {
        REXLOG_WARN("boot race: 2D batcher used by threads {:08X} and {:08X} at once "
                    "({} of {:08X}, called from {:08X})",
                    other, self, where, object, lr);
      }
    }
  }
  ~BatchUse() {
    if (--g_batch_depth == 0) g_batch_thread.store(0);
  }
};

constexpr auto kCacheWaitLimit = std::chrono::milliseconds(100);

}  // namespace

// luaD_rawrunprotected(L, f, ud): runs f(L, ud), returns the error code (0 if none).
REX_HOOK_RAW(sub_838570F8) {
  const uint32_t L = ctx.r3.u32;
  const uint32_t f = ctx.r4.u32;
  const uint32_t ud = ctx.r5.u32;
  const uint32_t sp = ctx.r1.u32;
  const uint32_t frame = sp - kFrameSize;
  const uint32_t long_jmp = frame + kLongJmp;
  Store(frame, sp);  // back chain
  Store(long_jmp + kPrevious, Load(L + kErrorJmp));
  Store(long_jmp + kStatus, 0);
  Store(L + kErrorJmp, long_jmp);

  const PPCContext entry = ctx;
  std::jmp_buf host;
  const size_t depth = g_protected_calls.size();
  g_protected_calls.push_back({long_jmp, &host});
  if (setjmp(host) == 0) {
    ctx.r1.u32 = frame;
    ctx.r3.u64 = L;
    ctx.r4.u64 = ud;
    rex::runtime::ResolveIndirectFunction(f)(ctx, base);
  }
  // After a throw, the calls it jumped out of are gone too.
  g_protected_calls.resize(depth);

  uint32_t status = Load(long_jmp + kStatus);
  if (status) {
    ctx = entry;  // the registers as the setjmp would have restored them
    if (g_caught_errors.fetch_add(1) < 10) {
      REXLOG_INFO("lua: an error caught by the script (status {})", status);
    }
  }
  Store(L + kErrorJmp, Load(long_jmp + kPrevious));
  ctx.r1.u32 = sp;
  ctx.lr = entry.lr;
  ctx.r3.u64 = status;
}

// luaD_throw(L, errcode): to the protected call in L->errorJmp, or the panic.
REX_HOOK_RAW(sub_83857AD0) {
  uint32_t long_jmp = Load(ctx.r3.u32 + kErrorJmp);
  if (long_jmp) {
    for (auto call = g_protected_calls.rbegin(); call != g_protected_calls.rend(); ++call) {
      if (call->long_jmp == long_jmp) {
        Store(long_jmp + kStatus, ctx.r4.u32);
        std::longjmp(*call->host, 1);
      }
    }
    REXLOG_WARN("lua: error {} with no protected call of this thread at {:08X}", ctx.r4.u32,
                long_jmp);
  } else {
    REXLOG_WARN("lua: error {} outside any protected call (L {:08X}, called from {:08X})",
                ctx.r4.u32, ctx.r3.u32, uint32_t(ctx.lr));
  }
  __imp__sub_83857AD0(ctx, base);
}

// 2D batcher: add vertices (r3 batcher, r5 texture set, r7 vertex count). It
// flushes through sub_83689B98 when the state changes. Only watched here.
REX_HOOK_RAW(sub_83689278) {
  BatchUse use("add", ctx.r3.u32, uint32_t(ctx.lr));
  __imp__sub_83689278(ctx, base);
}

// 2D batch draw (r6 vertex count, r7 texture set: four texture pointers, then
// its reference count at +16).
REX_HOOK_RAW(sub_83689B98) {
  BatchUse use("draw", ctx.r3.u32, uint32_t(ctx.lr));
  const uint32_t set = ctx.r7.u32;
  if (set && ctx.r6.u32) {
    for (uint32_t i = 0; i < 4; ++i) {
      uint32_t texture = Load(set + i * 4);
      if (texture && CallWouldBeNull(texture, 44)) {
        // ui_object_watch.cpp: puts back the texture the game had stored there,
        // if a non-pointer replaced it; the batch is then drawn normally.
        if (texture < 0x10000 && Fifa14RepairTextureSet(set) &&
            !CallWouldBeNull(Load(set + i * 4), 44)) {
          continue;
        }
        if (g_batch_logs.fetch_add(1) < kMaxGuardLogs) {
          REXLOG_WARN("boot race: 2D batch dropped, texture set {:08X} is not valid "
                      "({:08X} {:08X} {:08X} {:08X}, refs {}), thread {:08X}, called from {:08X}",
                      set, Load(set), Load(set + 4), Load(set + 8), Load(set + 12),
                      int32_t(Load(set + 16)), CurrentThreadId(), uint32_t(ctx.lr));
        }
        return;
      }
    }
  }
  __imp__sub_83689B98(ctx, base);
}

// Message dispatch to one handler list (r4: begin at +4, end at +8), the
// original's loop with a check before each call:
//   for (it = list->begin; it != list->end; ++it) (*it)->vtable[0](*it, r5..r10)
// The end is read again on every pass, as in the original.
REX_HOOK_RAW(sub_8248ACE8) {
  const uint32_t list = ctx.r4.u32;
  if (!list) return;
  const uint64_t a4 = ctx.r5.u64, a5 = ctx.r6.u64, a6 = ctx.r7.u64;
  const uint64_t a7 = ctx.r8.u64, a8 = ctx.r9.u64, a9 = ctx.r10.u64;
  const uint64_t lr = ctx.lr;
  const uint32_t sp = ctx.r1.u32;
  const uint32_t frame = sp - 160;  // the original's frame
  Store(frame, sp);                 // back chain
  ctx.r1.u32 = frame;

  for (uint32_t it = Load(list + 4); it != Load(list + 8); it += 4) {
    uint32_t handler = Load(it);
    if (CallWouldBeNull(handler, 0)) {
      if (g_dispatch_logs.fetch_add(1) < kMaxGuardLogs) {
        REXLOG_WARN("boot race: message handler {:08X} at {:08X} is not valid, rest of list "
                    "{:08X} skipped (begin {:08X} end {:08X}, dispatcher {:08X}, thread {:08X}, "
                    "called from {:08X})",
                    handler, it, list, Load(list + 4), Load(list + 8), ctx.r3.u32,
                    CurrentThreadId(), uint32_t(lr));
      }
      break;
    }
    ctx.r3.u64 = handler;
    ctx.r4.u64 = a4;
    ctx.r5.u64 = a5;
    ctx.r6.u64 = a6;
    ctx.r7.u64 = a7;
    ctx.r8.u64 = a8;
    ctx.r9.u64 = a9;
    ctx.lr = 0x8248AD4C;
    rex::runtime::ResolveIndirectFunction(Load(Load(handler)))(ctx, base);
  }

  ctx.r1.u32 = sp;
  ctx.lr = lr;
}

// r3 this, r4 type, r5 out. Follows the original's own search order to see
// whether this call ends at 0x83AE4FAC (the cached object of the table at
// this+16 / count this+20, entries of 24 bytes: object +0, type +16).
REX_HOOK_RAW(sub_83AE4C48) {
  const uint32_t self = ctx.r3.u32;
  const uint32_t type = ctx.r4.u32;
  auto has_type = [](uint32_t table, uint32_t count, uint32_t wanted, uint32_t* entry) {
    for (uint32_t i = 0; i < count; ++i) {
      if (Load(table + i * 24 + 16) == wanted) {
        *entry = table + i * 24;
        return true;
      }
    }
    return false;
  };
  uint32_t entry = 0;
  bool cached = false;
  if (self) {
    uint32_t first_count = Load(self + 12);
    bool earlier = first_count && type != 1 && has_type(Load(self + 8), first_count, type, &entry);
    if (!earlier && type == 1 && Load(self + 24) && Load(self + 28)) {
      earlier = has_type(Load(self + 24), Load(self + 28), 1, &entry);
    }
    if (!earlier && Load(self + 16) && Load(self + 20)) {
      cached = has_type(Load(self + 16), Load(self + 20), type, &entry);
    }
  }
  if (cached && CallWouldBeNull(Load(entry), 36)) {
    const uint32_t object_before = Load(entry);
    const uint32_t vtable_before = object_before >= 0x10000 ? Load(object_before) : 0;
    auto started = std::chrono::steady_clock::now();
    bool ready = false;
    while (!ready && std::chrono::steady_clock::now() - started < kCacheWaitLimit) {
      std::this_thread::sleep_for(std::chrono::milliseconds(1));
      ready = !CallWouldBeNull(Load(entry), 36);
    }
    auto waited = std::chrono::duration_cast<std::chrono::milliseconds>(
                      std::chrono::steady_clock::now() - started).count();
    if (g_cache_logs.fetch_add(1) < kMaxGuardLogs) {
      REXLOG_WARN("boot race: cached object {:08X} (vtable {:08X}) of {:08X} type {} not ready, "
                  "{} after {} ms; thread {:08X}, called from {:08X}",
                  object_before, vtable_before, self, type,
                  ready ? "ready" : "still not ready, returning an error", waited,
                  CurrentThreadId(), uint32_t(ctx.lr));
    }
    if (!ready) {
      ctx.r3.s64 = -1;  // the original's own failure return (0x83AE4DF8)
      return;
    }
  }
  __imp__sub_83AE4C48(ctx, base);
}
