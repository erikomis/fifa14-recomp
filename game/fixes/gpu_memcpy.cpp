#include "fifa14_addresses.h"

#include <atomic>
#include <chrono>
#include <cstring>

#include <rex/hook.h>
#include <rex/logging.h>
#include <rex/runtime.h>
#include <rex/system/kernel_state.h>
#include <rex/types.h>

namespace {
constexpr uint32_t kPhysicalViewsBase = 0xA0000000;

// Readback statistics (synchronous GPU waits on the guest thread), logged at most
// every 2 s while readbacks happen, to find stalls such as the drops near the goal.
struct ReadbackStats {
  std::atomic<uint32_t> calls{0}, copies{0};
  std::atomic<uint64_t> bytes{0}, wait_us{0}, max_us{0};
  std::atomic<int64_t> last_log{0};
} g_stats;

std::atomic<uint32_t> g_partial_copy_logs{0};

void NoteReadback(uint32_t length, std::chrono::steady_clock::time_point started,
                  uint32_t caller) {
  auto now = std::chrono::steady_clock::now();
  uint64_t us = std::chrono::duration_cast<std::chrono::microseconds>(now - started).count();
  g_stats.calls++;
  g_stats.bytes += length;
  g_stats.wait_us += us;
  uint64_t prev = g_stats.max_us.load();
  while (us > prev && !g_stats.max_us.compare_exchange_weak(prev, us)) {}
  int64_t now_ms =
      std::chrono::duration_cast<std::chrono::milliseconds>(now.time_since_epoch()).count();
  int64_t last = g_stats.last_log.load();
  if (now_ms - last >= 2000 && g_stats.last_log.compare_exchange_strong(last, now_ms)) {
    REXLOG_INFO("gpu readback: {} untile readbacks, {} KiB, {:.1f} ms waited (max {:.1f}), "
                "{} gpu copies; last {} KiB from {:08X}",
                g_stats.calls.exchange(0), g_stats.bytes.exchange(0) >> 10,
                g_stats.wait_us.exchange(0) / 1000.0, g_stats.max_us.exchange(0) / 1000.0,
                g_stats.copies.exchange(0), length >> 10, caller);
  }
}
}  // namespace

#ifdef FIFA14_ADDR_MEMCPY
REX_EXTERN(FIFA14_IMP(FIFA14_ADDR_MEMCPY));

// CRT memcpy (5443 call sites: every vector growth and struct copy of the game
// goes through it, not only texture copies).
//
// When the source overlaps a page whose current contents exist only on the GPU
// (resolve output), the copy is queued on the GPU. It used to be done *only*
// there, and the CPU copy was skipped. That is wrong for everything that is not
// resolve output: the "GPU newer" state is kept per 4 KiB page and is set for
// every page a resolve or a queued copy touches, while the game's heaps live in
// the same physical memory (0xA0000000+) and share those pages. A memcpy of a
// plain heap object that happened to sit on such a page (a vector moving its
// elements to a bigger block, a struct copy) was dropped, the destination kept
// whatever was there before, and its pages were flagged in turn. This is the
// suspected cause (from the code, not yet confirmed on the device) of the
// intermittent "call to guest address 0" stops during loading: a handler list
// holding 0x0000A12C, a texture set holding 0x0000A200, objects with a null
// vtable (see boot_race_fixes.cpp), around the time the kit textures are
// resolved and read back.
//
// The CPU copy is now always done as well. It goes through the physical view,
// which is never write-protected, so it does not fire the GPU's write watches:
// the destination stays GPU-owned for real resolve data, exactly as before.
REX_HOOK_RAW(FIFA14_SUB(FIFA14_ADDR_MEMCPY)) {
  uint32_t dst = ctx.r3.u32;
  uint32_t src = ctx.r4.u32;
  uint32_t length = ctx.r5.u32;
  if (length && src >= kPhysicalViewsBase) {
    auto* graphics = rex::Runtime::instance()->graphics_system();
    auto* memory = REX_KERNEL_MEMORY();
    uint32_t src_physical = memory->GetPhysicalAddress(src);
    if (graphics && src_physical != UINT32_MAX &&
        graphics->IsGpuMemoryNewer(src_physical, length)) {
      uint32_t dst_physical =
          dst >= kPhysicalViewsBase ? memory->GetPhysicalAddress(dst) : UINT32_MAX;
      if (dst_physical != UINT32_MAX &&
          graphics->CopyGpuMemory(dst_physical, src_physical, length)) {
        std::memmove(memory->TranslatePhysical<uint8_t*>(dst_physical),
                     memory->TranslatePhysical<const uint8_t*>(src_physical), length);
        g_stats.copies++;
        // Not a whole-page copy: most likely heap data on a flagged page, the
        // case the CPU copy above is for. Logged to confirm it on the device.
        if (((src | dst | length) & 0xFFF) && g_partial_copy_logs.fetch_add(1) < 30) {
          REXLOG_INFO("gpu memcpy: {} bytes {:08X} -> {:08X} overlap GPU-newer pages without "
                      "being page-aligned (heap data?), copied on the CPU too; called from {:08X}",
                      length, src, dst, uint32_t(ctx.lr));
        }
        return;
      }
    }
  }
  FIFA14_IMP(FIFA14_ADDR_MEMCPY)(ctx, base);
}
#endif

#ifdef FIFA14_ADDR_XG_UNTILE_SURFACE
REX_EXTERN(FIFA14_IMP(FIFA14_ADDR_XG_UNTILE_SURFACE));

namespace {
template <typename Graphics>
uint32_t UntileReadbackLength(Graphics* graphics, uint32_t start, uint32_t length) {
  constexpr uint32_t kPage = 0x1000;
  constexpr uint32_t kMaxRun = 0x1000000;
  uint32_t end = (start + length + kPage - 1) & ~(kPage - 1);
  while (end - start < kMaxRun && graphics->IsGpuMemoryNewer(end, kPage)) {
    end += kPage;
  }
  return end - start;
}
}  // namespace

REX_HOOK_RAW(FIFA14_SUB(FIFA14_ADDR_XG_UNTILE_SURFACE)) {
  uint32_t src = ctx.r6.u32;
  if (src >= kPhysicalViewsBase) {
    uint64_t width = (ctx.r7.u32 + 31) & ~31u;
    uint64_t height = (ctx.r8.u32 + 31) & ~31u;
    uint64_t length = width * height * ctx.r10.u32;
    auto* graphics = rex::Runtime::instance()->graphics_system();
    uint32_t src_physical = REX_KERNEL_MEMORY()->GetPhysicalAddress(src);
    if (graphics && src_physical != UINT32_MAX && length && length <= 0x4000000 &&
        graphics->IsGpuMemoryNewer(src_physical, uint32_t(length))) {
      uint32_t readback_length = UntileReadbackLength(graphics, src_physical, uint32_t(length));
      auto started = std::chrono::steady_clock::now();
      graphics->ReadbackGpuMemory(src_physical, readback_length);
      NoteReadback(readback_length, started, uint32_t(ctx.lr));
    }
  }
  FIFA14_IMP(FIFA14_ADDR_XG_UNTILE_SURFACE)(ctx, base);
}
#endif

#ifdef FIFA14_ADDR_CROWD_SAMPLE
REX_EXTERN(FIFA14_IMP(FIFA14_ADDR_CROWD_SAMPLE));

namespace {
constexpr uint32_t kCrowdPageSize = 0x1000;
constexpr uint32_t kCrowdMaxSurfaceReadback = 0x400000;

bool ReadbackGpuNewerRun(uint32_t guest_address) {
  if (guest_address < kPhysicalViewsBase) return false;
  auto* graphics = rex::Runtime::instance()->graphics_system();
  uint32_t physical = REX_KERNEL_MEMORY()->GetPhysicalAddress(guest_address);
  if (!graphics || physical == UINT32_MAX || !graphics->IsGpuMemoryNewer(physical, 1)) {
    return false;
  }
  uint32_t start = physical & ~(kCrowdPageSize - 1);
  uint32_t end = start + kCrowdPageSize;
  while (end - start < kCrowdMaxSurfaceReadback && graphics->IsGpuMemoryNewer(end, kCrowdPageSize)) {
    end += kCrowdPageSize;
  }
  return graphics->ReadbackGpuMemory(start, end - start);
}
}  // namespace

REX_HOOK_RAW(FIFA14_SUB(FIFA14_ADDR_CROWD_SAMPLE)) {
  uint32_t surface = REX_KERNEL_MEMORY()->TranslateVirtual<rex::be<uint32_t>*>(ctx.r4.u32)[0];
  ReadbackGpuNewerRun(surface);
  FIFA14_IMP(FIFA14_ADDR_CROWD_SAMPLE)(ctx, base);
}
#endif
