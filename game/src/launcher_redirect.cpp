#include "launcher_redirect.h"

#include <rex/cvar.h>

REXCVAR_DEFINE_BOOL(from_launcher, false, "Game",
                    "Started by the launcher's Play button");

void OpenLauncherIfNoGame(const std::filesystem::path&) {}
