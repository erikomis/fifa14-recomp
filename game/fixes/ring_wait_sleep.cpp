#include "fifa14_addresses.h"

#include <chrono>

#include <rex/hook.h>
#include <rex/thread.h>

#ifdef FIFA14_ADDR_RING_WAIT
REX_EXTERN(FIFA14_IMP(FIFA14_ADDR_RING_WAIT));

REX_HOOK_RAW(FIFA14_SUB(FIFA14_ADDR_RING_WAIT)) {
  FIFA14_IMP(FIFA14_ADDR_RING_WAIT)(ctx, base);
  if (ctx.r3.u32 == 1) {
    rex::thread::Sleep(std::chrono::microseconds(100));
  }
}
#endif
