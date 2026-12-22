// fifastreet3 - ReXGlue Recompiled Project
//
// Customize your app by overriding virtual hooks from rex::ReXApp.

#pragma once

#include <cstdlib>
#include <memory>

#include <rex/cvar.h>
#include <rex/filesystem.h>
#include <rex/logging.h>
#include <rex/input/input_system.h>
#include <rex/rex_app.h>
#include <rex/runtime.h>
#include <rex/ui/presenter.h>
#include <rex/system/interfaces/graphics.h>
#include <rex/ui/window.h>
#include <rex/ui/windowed_app_context.h>

#include "fifastreet3_display.h"
#include "fifastreet3_install.h"
#include "fifastreet3_launcher.h"
#include "fifastreet3_options.h"
#include "fifastreet3_menu_script.h"
#include "fifastreet3_mouse.h"
#include "fifastreet3_pc_settings.h"
#include "fifastreet3_shader_prep.h"
#include "fifastreet3_update.h"

REXCVAR_DECLARE(bool, launcher);

namespace fs3 {
void PlanRenderSize();  // fifastreet3_hooks.cpp
}

class FifaStreet3App : public rex::ReXApp {
 public:
  using rex::ReXApp::ReXApp;

  static std::unique_ptr<rex::ui::WindowedApp> Create(
      rex::ui::WindowedAppContext& ctx) {
    return std::unique_ptr<FifaStreet3App>(new FifaStreet3App(ctx, "fifastreet3",
        fifastreet3_PPCImageConfig));
  }

  // Portable layout: the game location and a relative game_data_root resolve next to the exe
  // instead of the working directory, and a portable.txt beside the exe keeps saves and caches in
  // the exe folder too.
  void OnConfigurePaths(rex::PathConfig& paths) override {
    // After an update's restart: wait for the old process, remove the files it replaced.
    fs3::UpdaterStartup();
    // Restart now (Updates tab) ends the program the normal way, settings saved.
    fs3::SetUpdaterQuit([this]() {
      app_context().CallInUIThreadDeferred([this]() {
        if (launcher_) {
          launcher_.reset();
          app_context().QuitFromUIThread();
        } else if (window()) {
          window()->RequestClose();
        }
      });
    });
    const auto exe_dir = rex::filesystem::GetExecutableFolder();
    // The player's settings (fifastreet3.user.toml) sit on top of the shipped fifastreet3.toml; the
    // SDK saves there too. Scripted runs (tests, benchmarks) leave them out so they stay
    // reproducible. The SDK would load this file only after this hook, but the game location is
    // decided here, so load it now (command-line values still win).
    if (!fs3::IsScriptedRun()) {
      paths.config_path = fs3::UserSettingsPath();
      rex::cvar::LoadConfig(paths.config_path);
    }
    paths.game_data_root = fs3::FindGame(exe_dir);
    // portable.txt sets the default only: an explicit user_data_root / cache_root (test runs pass
    // per-run folders) wins. Before 2026-11-23 it overrode them, so Deck test runs ignored -Save.
    if (std::filesystem::exists(exe_dir / "portable.txt")) {
      if (!rex::cvar::HasNonDefaultValue("user_data_root")) {
        paths.user_data_root = exe_dir / "userdata";
      }
      if (!rex::cvar::HasNonDefaultValue("cache_root")) {
        paths.cache_root = paths.user_data_root / "cache";
      }
    }
    // Started by RecompLauncher: its data folder ({install}/recompdata, RECOMPLAUNCHER_DATA) holds the
    // saves, and the shader cache in its cache folder, which the launcher leaves out of save backups.
    // Only when the launcher sets it, and an explicit user_data_root / cache_root still wins.
    if (const char* data = std::getenv("RECOMPLAUNCHER_DATA"); data && *data) {
      const std::filesystem::path data_dir = std::filesystem::u8path(data);
      if (!rex::cvar::HasNonDefaultValue("user_data_root")) {
        paths.user_data_root = data_dir;
      }
      if (!rex::cvar::HasNonDefaultValue("cache_root")) {
        paths.cache_root = data_dir / "cache";
      }
    }
    // First start (Windows): the setup window. The game itself has no window before it.
    if (!fs3::RunSetup(exe_dir, fs3::IsScriptedRun(), &paths.game_data_root, paths.cache_root)) {
      std::exit(0);
    }
    game_path_ = paths.game_data_root;
  }

  // Just the game's name: no version or build numbers.
  std::string GetWindowTitle() const override { return "FIFA Street 3"; }

  // The shaders are built for the render size the game will use.
  void OnBuildShaders() override {
    fs3::MatchDisplayResolution();
    fs3::PlanRenderSize();
  }

  // The settings window before the game: only when turned on (launcher), or without a valid game where
  // there is no setup window (Linux), so the player can pick their disc image.
  std::optional<rex::PathConfig> OnFinalizePaths(
      const rex::PathConfig& defaults, std::function<void(rex::PathConfig)> resume) override {
    fs3::MatchDisplayResolution();
    const bool game_ok = fs3::CheckGame(defaults.game_data_root).ok;
    if (fs3::IsScriptedRun() || (game_ok && !REXCVAR_GET(launcher)) || !imgui_drawer()) {
      fs3::ResolveLanguage();
      fs3::PlanRenderSize();
      return defaults;
    }
    rex::ui::LauncherDialog::Options options;
    options.title = "FIFA Street 3";
    options.subtitle = "PC port  |  1.0.1";
    options.game_path = defaults.game_data_root;
    options.settings_path = fs3::UserSettingsPath();
    options.display_font_path = rex::filesystem::GetExecutableFolder() / "fonts" / "Anton-Regular.ttf";
    options.defaults_path = rex::filesystem::GetExecutableFolder() / "fifastreet3.toml";
    options.picker_hint =
        "Select your FIFA Street 3 disc image (.iso), read as it is, or an extracted game folder.";
    // The Updates tab: the check at start runs on its own thread, never blocking; nothing is
    // downloaded until the player presses Update.
    options.game_options = fs3::GameOptions();
    options.update_notice = fs3::Updater();
    if (fs3::UpdateCheckOffered()) {
      options.update_check_cvar = "update_check";
    }
    fs3::StartUpdateCheck();
    // "Build shaders now": this program again, without a window, on the same folders.
    options.build_shaders_args = [defaults](const std::filesystem::path& game) {
      return std::vector<std::string>{
          "--build_shaders=true", "--launcher=false",
          "--game_data_root=" + rex::path_to_utf8(game),
          "--user_data_root=" + rex::path_to_utf8(defaults.user_data_root),
          "--cache_root=" + rex::path_to_utf8(defaults.cache_root)};
    };
    auto play = [this, defaults, resume](const std::filesystem::path& game) {
      rex::PathConfig paths = defaults;
      paths.game_data_root = game;
      game_path_ = game;
      // After the launcher's last frame: the runtime starts outside the UI drawer.
      app_context().CallInUIThreadDeferred([this, paths, resume]() {
        launcher_.reset();
        fs3::ResolveLanguage();
        fs3::PlanRenderSize();
        resume(paths);
      });
    };
    auto quit = [this]() {
      app_context().CallInUIThreadDeferred([this]() {
        launcher_.reset();
        app_context().QuitFromUIThread();
      });
    };
    launcher_shown_ = true;
    launcher_ = std::make_unique<rex::ui::LauncherDialog>(imgui_drawer(), window(),
                                                          std::move(options), fs3::CheckGame,
                                                          std::move(play), std::move(quit));
    return std::nullopt;
  }

  // Before the shader cache loads: add the game's shaders from its files (no first-use stutter).
  void OnPreLaunchModule() override {
    fs3::PrepareShaders(runtime()->file_system(), runtime()->cache_root());
    fs3::InstallMenuChanges(runtime()->file_system());
  }

  void OnPostSetup() override {
    if (!window()) {
      return;  // build_shaders
    }
    fs3::ApplyGameIcon(window()->GetNativeWindowHandle(), game_path_);
    // The pointer shows once the mouse moves (fifastreet3_mouse.h).
    SetPointerVisible(false);
    fs3::StartMouse(window(), static_cast<rex::input::InputSystem*>(runtime()->input_system()),
                    [this]() {
                      fs3::PictureRect picture;
                      auto* graphics = runtime() ? runtime()->graphics_system() : nullptr;
                      if (auto* presenter = graphics ? graphics->presenter() : nullptr) {
                        const auto r = presenter->GetLastGuestOutputPaintRect();
                        picture = {float(r.x), float(r.y), float(r.width), float(r.height)};
                      }
                      return picture;
                    });
    // PC SETTINGS, in the game's own menus: the settings the launcher has, used on the UI thread.
    rex::ui::SettingsModel::Config config;
    config.settings_path = fs3::UserSettingsPath();
    config.defaults_path = rex::filesystem::GetExecutableFolder() / "fifastreet3.toml";
    if (fs3::UpdateCheckOffered()) {
      config.update_check_cvar = "update_check";
    }
    if (!launcher_shown_) {
      fs3::StartUpdateCheck();  // PC SETTINGS > GENERAL shows what it finds
    }
    config.in_game = true;
    config.game_options = fs3::GameOptions();
    config.default_values = fs3::NativeResolution;
    settings_ = std::make_unique<rex::ui::SettingsModel>(window(), std::move(config));
    fs3::SetPcSettingsModel(settings_.get(), [this](std::function<void()> task) {
      app_context().CallInUIThreadDeferred(std::move(task));
    });
    // EXIT GAME (main and pause menus): as closing the window.
    fs3::SetExitGame([this]() {
      app_context().CallInUIThreadDeferred([this]() {
        if (auto* w = window()) {
          w->RequestClose();
        }
      });
    });
  }

 private:
  // The mouse pointer over the game window.
  void SetPointerVisible(bool visible) {
    if (auto* w = window()) {
      w->SetCursorVisibility(visible ? rex::ui::Window::CursorVisibility::kVisible
                                     : rex::ui::Window::CursorVisibility::kHidden);
    }
  }

  std::filesystem::path game_path_;
  bool launcher_shown_ = false;
  std::unique_ptr<rex::ui::LauncherDialog> launcher_;
  std::unique_ptr<rex::ui::SettingsModel> settings_;

 public:
  ~FifaStreet3App() override {
    fs3::StopMouse();
    fs3::SetExitGame({});
    fs3::SetPcSettingsModel(nullptr, {});
  }
};
