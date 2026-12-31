#pragma once

#include <filesystem>

constexpr int kNoGameExitCode = 42;
void OpenLauncherIfNoGame(const std::filesystem::path& game_data_root);
