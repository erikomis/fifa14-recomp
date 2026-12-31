#pragma once

#include <filesystem>
#include <memory>

struct ImFont;
struct ImFontAtlas;

namespace rex::ui {
class ImGuiDialog;
class ImGuiDrawer;
}

ImFont* AddFpsFont(ImFontAtlas* atlas, const std::filesystem::path& folder);
std::unique_ptr<rex::ui::ImGuiDialog> CreateFpsCounter(rex::ui::ImGuiDrawer* drawer, ImFont* font);
