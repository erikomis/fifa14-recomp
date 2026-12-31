#include "data_folder.h"

#include <cstdlib>
#include <rex/filesystem.h>

std::filesystem::path UserFolder() {
#ifdef __ANDROID__
  if (const char* app_dir = std::getenv("REX_APP_DIR"); app_dir && *app_dir) {
    return std::filesystem::path(app_dir);
  }
#endif
  std::filesystem::path documents = rex::filesystem::GetUserFolder();
  return documents / "FIFA 14 Recompiled";
}

std::filesystem::path SavesFolder() {
#ifdef __ANDROID__
  if (const char* app_dir = std::getenv("REX_APP_DIR"); app_dir && *app_dir) {
    std::filesystem::path saves = std::filesystem::path(app_dir) / "saves";
    std::error_code ec;
    std::filesystem::create_directories(saves, ec);
    return saves;
  }
#endif
  std::filesystem::path exe_folder = rex::filesystem::GetExecutableFolder();
  std::error_code ec;
  if (std::filesystem::exists(exe_folder / "portable.txt", ec)) return exe_folder / "saves";
  return UserFolder();
}

std::filesystem::path DataFolder() {
#ifdef __ANDROID__
  if (const char* app_dir = std::getenv("REX_APP_DIR"); app_dir && *app_dir) {
    std::filesystem::path folder(app_dir);
    std::error_code ec;
    std::filesystem::create_directories(folder, ec);
    return folder;
  }
#endif
  std::filesystem::path exe_folder = rex::filesystem::GetExecutableFolder();
  std::error_code ec;
  if (std::filesystem::exists(exe_folder / "portable.txt", ec) ||
      std::filesystem::exists(exe_folder / "fifa14.toml", ec)) {
    return exe_folder;
  }
  std::filesystem::path folder = UserFolder();
  std::filesystem::create_directories(folder, ec);
  return folder;
}
