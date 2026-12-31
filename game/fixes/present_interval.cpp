#include "present_interval.h"
#include "fifa14_addresses.h"

#include <array>
#include <atomic>
#include <chrono>
#include <string>

#include <fmt/format.h>

#include <rex/cvar.h>
#include <rex/hook.h>
#include <rex/logging.h>

REXCVAR_DEFINE_INT32(present_interval_cap, 1, "Game",
                     "Highest present interval (vblanks per frame) the game may use.")
    .range(0, 15);

REXCVAR_DEFINE_INT32(present_late_tolerance, 100, "Game",
                     "How far into a vblank period, in percent, a late frame may still flip.")
    .range(0, 100);

namespace {
std::atomic<uint64_t> g_frames_queued{0};
}

uint64_t GuestFramesQueued() { return g_frames_queued.load(std::memory_order_relaxed); }

#ifdef FIFA14_ADDR_PRESENT_QUEUE
REX_EXTERN(FIFA14_IMP(FIFA14_ADDR_PRESENT_QUEUE));

REX_HOOK_RAW(FIFA14_SUB(FIFA14_ADDR_PRESENT_QUEUE)) {
  g_frames_queued.fetch_add(1, std::memory_order_relaxed);
  uint32_t interval = (ctx.r3.u32 >> 8) & 0xF;
  uint32_t cap = uint32_t(REXCVAR_GET(present_interval_cap));
  if (cap && interval > cap) {
    ctx.r3.u64 = (ctx.r3.u32 & ~uint32_t(0xF00)) | (cap << 8);
  }
  uint32_t tolerance = uint32_t(REXCVAR_GET(present_late_tolerance));
  if (tolerance) {
    ctx.r3.u64 = (ctx.r3.u32 & ~uint32_t(0xFF)) | tolerance;
  }
  FIFA14_IMP(FIFA14_ADDR_PRESENT_QUEUE)(ctx, base);
}
#endif
