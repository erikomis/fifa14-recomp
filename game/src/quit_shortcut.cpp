#include "quit_shortcut.h"

#include <algorithm>
#include <cfloat>
#include <chrono>
#include <optional>
#include <string>

#include <imgui.h>

#include <rex/cvar.h>
#include <rex/input/input.h>
#include <rex/input/input_system.h>
#include <rex/runtime.h>
#include <rex/ui/imgui_dialog.h>
#include <rex/ui/window.h>
#include <rex/ui/windowed_app_context.h>

REXCVAR_DEFINE_STRING(quit_buttons, "xbox", "Game", "Button icons of the quit shortcut");
REXCVAR_DEFINE_STRING(quit_hold, "Hold", "Game", "Quit shortcut hold text");
REXCVAR_DEFINE_STRING(quit_to_quit, "to quit", "Game", "Quit shortcut suffix text");
REXCVAR_DEFINE_STRING(quit_quitting, "Quitting", "Game", "Quit shortcut progress text");
REXCVAR_DEFINE_STRING(quit_create, "Create", "Game", "PlayStation Create button label");

namespace {

using Clock = std::chrono::steady_clock;
constexpr double kHoldSeconds = 2.0;
constexpr ImU32 kCream = IM_COL32(244, 239, 200, 255);
constexpr uint16_t kQuitButtons = rex::input::X_INPUT_GAMEPAD_BACK |
                                  rex::input::X_INPUT_GAMEPAD_START;

class QuitShortcut : public rex::ui::ImGuiDialog {
 public:
  QuitShortcut(rex::ui::ImGuiDrawer* drawer, ImFont* font, std::function<rex::Runtime*()> runtime,
               rex::ui::Window* window)
      : ImGuiDialog(drawer), font_(font), runtime_(std::move(runtime)), window_(window) {}
  bool WantsContinuousPaint() const override { return false; }

 protected:
  void OnDraw(ImGuiIO& io) override {
    if (!input_) {
      rex::Runtime* runtime = runtime_();
      input_ = runtime ? dynamic_cast<rex::input::InputSystem*>(runtime->input_system()) : nullptr;
      if (!input_) return;
    }
    uint16_t buttons = 0;
    for (uint32_t user = 0; user < 4; ++user) {
      buttons |= input_->GetLastGuestButtons(user);
    }
    if ((buttons & kQuitButtons) != kQuitButtons) {
      hold_start_.reset();
      return;
    }
    auto now = Clock::now();
    if (!hold_start_) hold_start_ = now;
    double held = std::chrono::duration<double>(now - *hold_start_).count();
    float progress = float(std::min(held / kHoldSeconds, 1.0));
    float size = std::max(16.0f, io.DisplaySize.y * 18.0f / 720.0f);
    float width = size * 12.0f;
    ImVec2 pos(io.DisplaySize.x * 0.5f - width * 0.5f, io.DisplaySize.y * 0.5f - size * 2.0f);
    ImDrawList* draw = ImGui::GetForegroundDrawList();
    ImFont* font = font_ ? font_ : ImGui::GetFont();
    draw->AddRectFilled(ImVec2(pos.x - 16, pos.y - 12),
                        ImVec2(pos.x + width + 16, pos.y + size * 3.0f),
                        IM_COL32(0, 0, 0, 180), 8.0f);
    draw->AddText(font, size * 1.2f, pos, kCream, REXCVAR_GET(quit_quitting).c_str());
    ImVec2 bar_min(pos.x, pos.y + size * 1.9f);
    ImVec2 bar_max(pos.x + width, bar_min.y + size * 0.45f);
    draw->AddRectFilled(bar_min, bar_max, IM_COL32(60, 60, 60, 200));
    draw->AddRectFilled(bar_min, ImVec2(bar_min.x + width * progress, bar_max.y), kCream);
    if (progress >= 1.0f && !quit_requested_) {
      quit_requested_ = true;
      rex::ui::Window* window = window_;
      window->app_context().CallInUIThreadDeferred([window] { window->RequestClose(); });
    }
  }

 private:
  ImFont* font_;
  std::function<rex::Runtime*()> runtime_;
  rex::input::InputSystem* input_ = nullptr;
  rex::ui::Window* window_;
  std::optional<Clock::time_point> hold_start_;
  bool quit_requested_ = false;
};

}  // namespace

std::unique_ptr<rex::ui::ImGuiDialog> CreateQuitShortcut(
    rex::ui::ImGuiDrawer* drawer, ImFont* font, std::function<rex::Runtime*()> runtime,
    rex::ui::Window* window, rex::ui::ImmediateDrawer*, const std::filesystem::path&) {
  if (!window) return nullptr;
  return std::make_unique<QuitShortcut>(drawer, font, std::move(runtime), window);
}
