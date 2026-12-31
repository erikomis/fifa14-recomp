#include "game_window.h"

#include <rex/cvar.h>
#include <rex/ui/keybinds.h>
#include <rex/ui/window.h>

REXCVAR_DEFINE_BOOL(debug_keys, false, "Game",
                    "The SDK's overlays on their keys: F3 debug, F4 settings, F7 achievements");

REXCVAR_DEFINE_INT32(windowed_width, 0, "Game", "Windowed width in pixels (0 = auto)")
    .range(0, 8192);
REXCVAR_DEFINE_INT32(windowed_height, 0, "Game", "Windowed height in pixels (0 = auto)")
    .range(0, 8192);

void RemoveDebugKeys() {
  if (REXCVAR_GET(debug_keys)) return;
  for (const char* bind : {"bind_debug_overlay", "bind_settings", "bind_achievements",
                           "bind_console"}) {
    rex::ui::UnregisterBind(bind);
  }
}

void SetUpGameWindow(rex::ui::Window* window) {
  if (!window) return;
  window->SetTitle("FIFA 14: Recompiled");
}
