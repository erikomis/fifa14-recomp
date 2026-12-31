// fifa14 - ReXGlue Recompiled Project

#include "generated/default/fifa14_init.h"

#include "fifa14_app.h"

#include <cstdint>

REX_DEFINE_APP(fifa14, Fifa14App::Create)

#ifdef _WIN32
extern "C" {
__declspec(dllexport) uint32_t NvOptimusEnablement = 0x00000001;
__declspec(dllexport) uint32_t AmdPowerXpressRequestHighPerformance = 1;
}
#endif
