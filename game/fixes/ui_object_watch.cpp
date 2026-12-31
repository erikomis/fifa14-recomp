// Watches (and where it can, repairs) the 2D/UI objects that the intermittent
// "call to guest address 0" stops go through, to find out which of these is
// happening (not known yet; see boot_race_fixes.cpp for the symptoms):
//   A. the object is filled with a bad value from the start (a texture table
//      entry that is still a file offset when the set is built),
//   B. a live object gets one word overwritten later (seen values: 0xA200,
//      0xA3C0, 0xA520, 0xEC90, 0xF910 where a pointer should be), or
//   C. the object was destroyed and its memory reused while the display list
//      still points at it.
//
// Two kinds of objects are followed, from the code:
// - texture sets (20 bytes: 4 texture pointers + reference count), filled by
//   sub_83688C80 through sub_8367E5E0 (set, index, texture) and destroyed by
//   sub_836814F0. The geometry record caches its set for ever (record+24), so
//   a set filled with a bad value stays bad: the menu never recovers.
// - geometries (36 bytes, vtable 0x8219F570; +4 data, +8 stream, +12 texture
//   provider, +16 batcher), built by sub_8368B100, deleted by sub_8368D6B0,
//   drawn by sub_8368F030 (vtable slot 11, called from sub_8367FE20).
//
// Every finding is logged with the thread and up to three return addresses.
// Repairs only ever replace a value that cannot be a pointer (below 0x10000)
// by the value this file saw the game itself store there.

#include <atomic>
#include <chrono>
#include <mutex>
#include <thread>
#include <unordered_map>

#include <rex/hook.h>
#include <rex/logging.h>
#include <rex/ppc/func.h>
#include <rex/system/kernel_state.h>
#include <rex/system/xthread.h>
#include <rex/types.h>

REX_EXTERN(__imp__sub_8367E5E0);
REX_EXTERN(__imp__sub_836814F0);
REX_EXTERN(__imp__sub_83688C80);
REX_EXTERN(__imp__sub_8368B100);
REX_EXTERN(__imp__sub_8368D6B0);
REX_EXTERN(__imp__sub_8368F030);
REX_EXTERN(__imp__sub_8367FE20);

bool Fifa14RepairTextureSet(uint32_t set);

namespace {

uint32_t Load(uint32_t address) {
  return *REX_KERNEL_MEMORY()->TranslateVirtual<rex::be<uint32_t>*>(address);
}
void Store(uint32_t address, uint32_t value) {
  *REX_KERNEL_MEMORY()->TranslateVirtual<rex::be<uint32_t>*>(address) = value;
}
bool IsPointer(uint32_t value) { return value >= 0x10000; }
// Non-zero, but not an address: what the crashes found in place of pointers.
bool IsBad(uint32_t value) { return value && !IsPointer(value); }

uint32_t ThreadId() { return rex::system::XThread::GetCurrentThreadId(); }

int64_t NowMs() {
  static const auto start = std::chrono::steady_clock::now();
  return std::chrono::duration_cast<std::chrono::milliseconds>(
             std::chrono::steady_clock::now() - start).count();
}

// Return addresses above the hooked function: its caller (lr), then the
// callers' saved link registers (stored at entry sp - 8 by the prologues).
struct Callers {
  uint32_t a = 0, b = 0, c = 0;
};
Callers CallersOf(const PPCContext& ctx) {
  Callers callers;
  callers.a = uint32_t(ctx.lr);
  uint32_t sp = ctx.r1.u32;
  auto valid = [](uint32_t value) { return value >= 0x10000 && !(value & 3); };
  if (!valid(sp)) return callers;
  uint32_t up = Load(sp);
  if (!valid(up)) return callers;
  callers.b = Load(up - 8);
  uint32_t up2 = Load(up);
  if (valid(up2)) callers.c = Load(up2 - 8);
  return callers;
}

constexpr uint32_t kMaxLogs = 40;
std::atomic<uint32_t> g_logs{0};
bool MayLog() { return g_logs.fetch_add(1) < kMaxLogs; }

std::mutex g_mutex;

// --- texture sets -----------------------------------------------------------
struct SetShadow {
  uint32_t slot[4] = {};
};
std::unordered_map<uint32_t, SetShadow> g_sets;

// --- geometries -------------------------------------------------------------
struct Geometry {
  uint32_t vtable = 0, data = 0, stream = 0, batcher = 0;
  uint32_t thread = 0;
  Callers callers;
  int64_t time = 0;
};
std::unordered_map<uint32_t, Geometry> g_live;
// The last deletion of each address (bounded).
std::unordered_map<uint32_t, Geometry> g_dead;
constexpr size_t kMaxDead = 8192;

enum class GeometryState { kGood, kRepaired, kNotLive };

// Compares a geometry with what its constructor stored; puts back the words
// that are no longer pointers. `where` only names the caller in the log.
GeometryState CheckGeometry(uint32_t object, const char* where, uint32_t lr) {
  Geometry live, dead;
  bool is_live = false, was_deleted = false;
  {
    std::lock_guard lock(g_mutex);
    if (auto it = g_live.find(object); it != g_live.end()) {
      live = it->second;
      is_live = true;
    } else if (auto it = g_dead.find(object); it != g_dead.end()) {
      dead = it->second;
      was_deleted = true;
    }
  }
  if (!is_live) {
    if (MayLog()) {
      if (was_deleted) {
        REXLOG_WARN("ui watch: {} of geometry {:08X} that was DELETED {} ms ago by thread {:08X} "
                    "(callers {:08X} {:08X} {:08X}); now {:08X} {:08X} {:08X} {:08X} {:08X}; "
                    "thread {:08X}, called from {:08X}",
                    where, object, NowMs() - dead.time, dead.thread, dead.callers.a,
                    dead.callers.b, dead.callers.c, Load(object), Load(object + 4),
                    Load(object + 8), Load(object + 12), Load(object + 16), ThreadId(), lr);
      } else {
        REXLOG_WARN("ui watch: {} of {:08X}, which no constructor call made a geometry; now "
                    "{:08X} {:08X} {:08X} {:08X} {:08X}; thread {:08X}, called from {:08X}",
                    where, object, Load(object), Load(object + 4), Load(object + 8),
                    Load(object + 12), Load(object + 16), ThreadId(), lr);
      }
    }
    return GeometryState::kNotLive;
  }
  uint32_t vtable = Load(object), data = Load(object + 4), batcher = Load(object + 16);
  if (vtable == live.vtable && data == live.data && batcher == live.batcher) {
    return GeometryState::kGood;
  }
  if (MayLog()) {
    REXLOG_WARN("ui watch: {} of LIVE geometry {:08X} whose words changed: now {:08X} {:08X} "
                "{:08X} {:08X} {:08X} {:08X} {:08X} {:08X} {:08X}, built with vtable {:08X} data "
                "{:08X} stream {:08X} batcher {:08X} {} ms ago by thread {:08X} (callers {:08X} "
                "{:08X} {:08X}); thread {:08X}, called from {:08X}",
                where, object, vtable, data, Load(object + 8), Load(object + 12), batcher,
                Load(object + 20), Load(object + 24), Load(object + 28), Load(object + 32),
                live.vtable, live.data, live.stream, live.batcher, NowMs() - live.time,
                live.thread, live.callers.a, live.callers.b, live.callers.c, ThreadId(), lr);
  }
  if (vtable != live.vtable) Store(object, live.vtable);
  if (!IsPointer(data) && IsPointer(live.data)) Store(object + 4, live.data);
  if (!IsPointer(batcher) && IsPointer(live.batcher)) Store(object + 16, live.batcher);
  return GeometryState::kRepaired;
}

}  // namespace

// For the 2D batch guard (boot_race_fixes.cpp): puts back the slots of a set
// that hold a non-pointer where the game had stored a texture. True if every
// slot is usable afterwards.
bool Fifa14RepairTextureSet(uint32_t set) {
  SetShadow shadow;
  bool known = false;
  {
    std::lock_guard lock(g_mutex);
    if (auto it = g_sets.find(set); it != g_sets.end()) {
      shadow = it->second;
      known = true;
    }
  }
  uint32_t before[4], repaired = 0;
  bool usable = true;
  for (uint32_t i = 0; i < 4; ++i) {
    before[i] = Load(set + i * 4);
    if (!IsBad(before[i])) continue;
    if (known && IsPointer(shadow.slot[i])) {
      Store(set + i * 4, shadow.slot[i]);
      ++repaired;
    } else {
      usable = false;
    }
  }
  if (MayLog()) {
    REXLOG_WARN("ui watch: texture set {:08X} holds {:08X} {:08X} {:08X} {:08X} (refs {}); the "
                "game had stored {:08X} {:08X} {:08X} {:08X}{}: {} slot(s) put back, set {}",
                set, before[0], before[1], before[2], before[3], int32_t(Load(set + 16)),
                shadow.slot[0], shadow.slot[1], shadow.slot[2], shadow.slot[3],
                known ? "" : " (set never seen being filled)", repaired,
                usable ? "usable again" : "still not usable");
  }
  return usable;
}

// (set r3, index r4, texture r5): set->slot[index] = texture.
REX_HOOK_RAW(sub_8367E5E0) {
  const uint32_t set = ctx.r3.u32, index = ctx.r4.u32, texture = ctx.r5.u32;
  if (index < 4) {
    if (IsBad(texture) && MayLog()) {
      Callers callers = CallersOf(ctx);
      REXLOG_WARN("ui watch: the game itself stores {:08X} as texture {} of set {:08X}; thread "
                  "{:08X}, callers {:08X} {:08X} {:08X}",
                  texture, index, set, ThreadId(), callers.a, callers.b, callers.c);
    }
    std::lock_guard lock(g_mutex);
    g_sets[set].slot[index] = texture;
  }
  __imp__sub_8367E5E0(ctx, base);
}

// Texture set destructor (zeroes the slots, frees the block).
REX_HOOK_RAW(sub_836814F0) {
  {
    std::lock_guard lock(g_mutex);
    g_sets.erase(ctx.r3.u32);
  }
  __imp__sub_836814F0(ctx, base);
}

// (geometry r3, first texture id r4, set r5): fills the set from the
// geometry's texture provider (geometry+12, vtable slot 1 = texture by id).
// If the provider hands out something that is not a pointer, it is asked
// again for a short while: tells a table that is still being set up by
// another thread (the value changes) from one that stays wrong.
REX_HOOK_RAW(sub_83688C80) {
  const PPCContext entry = ctx;
  const uint32_t geometry = ctx.r3.u32, first_id = ctx.r4.u32, set = ctx.r5.u32;
  __imp__sub_83688C80(ctx, base);
  if (!set || !geometry) return;
  auto bad = [set] {
    for (uint32_t i = 0; i < 4; ++i) {
      if (IsBad(Load(set + i * 4))) return true;
    }
    return false;
  };
  if (!bad()) return;
  const uint32_t first[4] = {Load(set), Load(set + 4), Load(set + 8), Load(set + 12)};
  const uint32_t provider = Load(geometry + 12);
  const uint32_t provider_vtable = IsPointer(provider) ? Load(provider) : 0;
  const PPCContext result = ctx;
  const auto started = std::chrono::steady_clock::now();
  uint32_t tries = 0;
  bool still_bad = true;
  while (still_bad && std::chrono::steady_clock::now() - started < std::chrono::milliseconds(150)) {
    std::this_thread::sleep_for(std::chrono::milliseconds(2));
    ctx = entry;
    __imp__sub_83688C80(ctx, base);
    ++tries;
    still_bad = bad();
  }
  ctx = result;
  if (MayLog()) {
    Callers callers = CallersOf(entry);
    REXLOG_WARN("ui watch: texture provider {:08X} (vtable {:08X}) of geometry {:08X} gave "
                "{:08X} {:08X} {:08X} {:08X} for ids from {}; after {} more tries ({} ms): "
                "{:08X} {:08X} {:08X} {:08X} ({}); thread {:08X}, callers {:08X} {:08X} {:08X}",
                provider, provider_vtable, geometry, first[0], first[1], first[2], first[3],
                int32_t(first_id), tries,
                std::chrono::duration_cast<std::chrono::milliseconds>(
                    std::chrono::steady_clock::now() - started).count(),
                Load(set), Load(set + 4), Load(set + 8), Load(set + 12),
                still_bad ? "STILL not pointers" : "now pointers: the table was not ready",
                ThreadId(), callers.a, callers.b, callers.c);
  }
}

// Geometry constructor (this r3, stream r4, batcher r5).
REX_HOOK_RAW(sub_8368B100) {
  const uint32_t object = ctx.r3.u32;
  Geometry geometry;
  geometry.thread = ThreadId();
  geometry.callers = CallersOf(ctx);
  geometry.time = NowMs();
  __imp__sub_8368B100(ctx, base);
  geometry.vtable = Load(object);
  geometry.data = Load(object + 4);
  geometry.stream = Load(object + 8);
  geometry.batcher = Load(object + 16);
  std::lock_guard lock(g_mutex);
  g_live[object] = geometry;
  g_dead.erase(object);
}

// Geometry deleting destructor (this r3, flags r4).
REX_HOOK_RAW(sub_8368D6B0) {
  const uint32_t object = ctx.r3.u32;
  {
    Geometry dead;
    dead.thread = ThreadId();
    dead.callers = CallersOf(ctx);
    dead.time = NowMs();
    std::lock_guard lock(g_mutex);
    g_live.erase(object);
    if (g_dead.size() >= kMaxDead) g_dead.clear();
    g_dead[object] = dead;
  }
  __imp__sub_8368D6B0(ctx, base);
}

// Geometry draw (this r3, state r4). A geometry that is not live any more is
// not drawn: the original would walk freed memory.
REX_HOOK_RAW(sub_8368F030) {
  if (CheckGeometry(ctx.r3.u32, "draw", uint32_t(ctx.lr)) == GeometryState::kNotLive) {
    return;
  }
  __imp__sub_8368F030(ctx, base);
}

// (drawable r3, state r4): calls the drawable's vtable slot 11 (the geometry
// draw above, for geometries). Only acts when that call would go to address 0,
// which is one of the observed stops (called from 0x8367FF28).
REX_HOOK_RAW(sub_8367FE20) {
  const uint32_t object = ctx.r3.u32;
  if (object) {
    uint32_t vtable = IsPointer(object) ? Load(object) : 0;
    if (!IsPointer(vtable) || Load(vtable + 44) == 0) {
      if (CheckGeometry(object, "draw call through a broken vtable", uint32_t(ctx.lr)) !=
          GeometryState::kRepaired) {
        return;
      }
    }
  }
  __imp__sub_8367FE20(ctx, base);
}
