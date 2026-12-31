// fifa14 - ReXGlue Recompiled Project

#pragma once

#include <filesystem>
#include <memory>

#include <rex/cvar.h>
#include <rex/filesystem.h>
#include <rex/perf/counter.h>
#include <rex/rex_app.h>
#include <rex/runtime.h>
#include <rex/ui/imgui_dialog.h>
#include <rex/ui/overlay/debug_overlay.h>

#include "data_folder.h"
#include "fps_counter.h"
#include "game_window.h"
#include "launcher_redirect.h"
#include "quit_shortcut.h"
#include "thread_stats.h"
#include "touch_input.h"

REXCVAR_DECLARE(std::string, perf_log_csv);

class Fifa14App : public rex::ReXApp {
 public:
  using rex::ReXApp::ReXApp;

  static std::unique_ptr<rex::ui::WindowedApp> Create(
      rex::ui::WindowedAppContext& ctx) {
    return std::unique_ptr<Fifa14App>(new Fifa14App(ctx, "fifa14",
        PPCImageConfig));
  }

  void OnPostSetup() override {
    if (auto csv = REXCVAR_GET(perf_log_csv); !csv.empty()) {
      rex::perf::SetCsvLogPath(csv);
    }
    StartThreadCpuLog();
    SetUpGameWindow(window());
    RegisterTouchInputDriver(runtime(), window());
    SetGuestFrameStats([smoothed_ms = 0.0, frames = uint64_t{0}]() mutable {
      rex::ui::FrameStats stats;
      double ms = rex::perf::GetSnapshotCounter(rex::perf::CounterId::kFrameTimeUs) / 1000.0;
      if (ms <= 0.0) return stats;
      smoothed_ms = frames++ == 0 ? ms : smoothed_ms * 0.95 + ms * 0.05;
      stats.frame_time_ms = smoothed_ms;
      stats.fps = 1000.0 / smoothed_ms;
      stats.frame_count = frames;
      return stats;
    });
  }

  void OnConfigureFonts(ImFontAtlas* atlas) override {
    fps_font_ = AddFpsFont(atlas, DataFolder());
  }

  void OnCreateDialogs(rex::ui::ImGuiDrawer* drawer) override {
    RemoveDebugKeys();
    fps_counter_ = CreateFpsCounter(drawer, fps_font_);
    quit_shortcut_ = CreateQuitShortcut(drawer, fps_font_, [this] { return runtime(); }, window(),
                                        immediate_drawer(), DataFolder());
  }

  void OnShutdown() override {
    quit_shortcut_.reset();
    fps_counter_.reset();
  }

  void OnConfigurePaths(rex::PathConfig& paths) override {
    std::filesystem::path data = DataFolder();
    std::error_code ec;
    paths.config_path = data / "fifa14.toml";
    std::filesystem::current_path(data, ec);
    if (paths.game_data_root.empty() && std::filesystem::exists(paths.config_path, ec)) {
      rex::cvar::LoadConfig(paths.config_path);
      paths.game_data_root = rex::to_path(REXCVAR_GET(game_data_root));
    }
    if (REXCVAR_GET(user_data_root).empty()) {
      std::filesystem::path folder = SavesFolder();
      paths.user_data_root = folder;
      if (REXCVAR_GET(cache_root).empty()) paths.cache_root = folder / "cache";
    }
    OpenLauncherIfNoGame(paths.game_data_root);
  }

 private:
  ImFont* fps_font_ = nullptr;
  std::unique_ptr<rex::ui::ImGuiDialog> fps_counter_;
  std::unique_ptr<rex::ui::ImGuiDialog> quit_shortcut_;
};
