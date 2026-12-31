// FIFA 14 internal frame limiter hook.
// Lifts the game's 40 FPS cutscene/replay/celebration target up to 60 FPS
// (frame_rate_floor = 60) and sleeps instead of busy-spinning to keep the
// Snapdragon CPU cool and avoid thermal throttling below 60 FPS.

#include "../fixes/fifa14_addresses.h"

#include <algorithm>
#include <atomic>
#include <chrono>
#include <cstdint>

#include <rex/chrono/clock.h>
#include <rex/cvar.h>
#include <rex/hook.h>
#include <rex/logging.h>
#include <rex/thread.h>

REXCVAR_DEFINE_INT32(frame_rate_floor, 60, "Game",
                     "Raise the game's own frame-rate target to at least this many FPS")
    .range(0, 240);
REXCVAR_DEFINE_INT32(frame_rate_cap, 0, "Game",
                     "Lower the game's own frame-rate target to at most this many FPS (0 = uncapped)")
    .range(0, 240);
REXCVAR_DEFINE_INT32(frame_rate_cutscene, 0, "Game",
                     "Override cutscene FPS target (0 = use frame_rate_floor)")
    .range(0, 240);

#ifdef FIFA14_ADDR_FRAME_LIMITER
REX_EXTERN(FIFA14_IMP(FIFA14_ADDR_FRAME_LIMITER));

namespace {
std::atomic<int32_t> g_last_logged_target{-1};
std::atomic<uint32_t> g_logged_changes{0};

uint64_t LoadGuestU64(uint8_t* base, uint32_t address) {
  return __builtin_bswap64(*reinterpret_cast<volatile uint64_t*>(base + address));
}

void SleepUntilNearDeadline(uint8_t* base, uint32_t limiter, int32_t fps) {
  if (fps <= 0) return;
  int64_t deadline =
      int64_t(LoadGuestU64(base, limiter + 24)) / fps + int64_t(LoadGuestU64(base, limiter));
  int64_t frequency = int64_t(rex::chrono::Clock::guest_tick_frequency());
  // Leave 2 ms margin for Android timer slack so the frame never misses 60 Hz.
  // (Narrower margins - 0.5 ms, or none on the 200 Hz main-loop tick - made the
  // intermittent boot crash near certain on 2026-12-31: the main thread sleeping more
  // changes thread timing during start-up. Revisit once the boot race is fixed.)
  int64_t margin = frequency / 500;
  while (true) {
    int64_t remaining = deadline - int64_t(rex::chrono::Clock::QueryGuestTickCount()) - margin;
    if (remaining <= 0) return;
    rex::thread::Sleep(
        std::chrono::microseconds(std::min<int64_t>(remaining * 1000000 / frequency, 1500)));
  }
}
}  // namespace

REX_HOOK_RAW(FIFA14_SUB(FIFA14_ADDR_FRAME_LIMITER)) {
  int32_t target = ctx.r4.s32;
  if (target != 200 && g_last_logged_target.exchange(target, std::memory_order_relaxed) != target &&
      g_logged_changes.fetch_add(1, std::memory_order_relaxed) < 50) {
    REXLOG_INFO("frame limiter target {} fps", target);
  }
  int32_t floor = REXCVAR_GET(frame_rate_floor);
  if (floor > 0 && target > 0 && target < floor) {
    ctx.r4.s64 = floor;
  }
  int32_t cap = REXCVAR_GET(frame_rate_cap);
  if (cap > 0 && ctx.r4.s32 > cap) {
    ctx.r4.s64 = cap;
  }
  int32_t cutscene = REXCVAR_GET(frame_rate_cutscene);
  if (cutscene > 0 && target > 0 && target < 200) {
    ctx.r4.s64 = cutscene;
  }
  SleepUntilNearDeadline(base, ctx.r3.u32, ctx.r4.s32);
  FIFA14_IMP(FIFA14_ADDR_FRAME_LIMITER)(ctx, base);
}
#endif
