#pragma once

#include <filesystem>
#include <functional>
#include <memory>

struct ImFont;

namespace rex {
class Runtime;
}
namespace rex::ui {
class ImGuiDialog;
class ImGuiDrawer;
class ImmediateDrawer;
class Window;
}

std::unique_ptr<rex::ui::ImGuiDialog> CreateQuitShortcut(
    rex::ui::ImGuiDrawer* drawer, ImFont* font, std::function<rex::Runtime*()> runtime,
    rex::ui::Window* window, rex::ui::ImmediateDrawer* immediate_drawer,
    const std::filesystem::path& folder);
