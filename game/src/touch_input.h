#pragma once

namespace rex {
class Runtime;
}
namespace rex::ui {
class Window;
}

// Registers the Android on-screen virtual gamepad driver with ReXGlue's InputSystem.
void RegisterTouchInputDriver(rex::Runtime* runtime, rex::ui::Window* window);
