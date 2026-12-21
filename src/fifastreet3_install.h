// fifastreet3 - setup: the first start's small install window. See fifastreet3_install.cpp.

#pragma once

#include <filesystem>

namespace fs3 {

// Called first at start (OnConfigurePaths). Without a playable game a player's start shows the setup
// window; an installed copy (or RecompLauncher's) whose graphics card, driver or port version changed
// since its shaders were built shows a small "Compiling shaders" window first. True when this process
// goes on into the game (*game_path may be updated), false when it should end (setup closed, or the
// installed copy was started in its place). cache_root: the shader cache folder.
bool RunSetup(const std::filesystem::path& exe_dir, bool scripted,
              std::filesystem::path* game_path, const std::filesystem::path& cache_root);

// The game's own icon (made from the player's files) on the game window, title bar and taskbar.
void ApplyGameIcon(void* native_window, const std::filesystem::path& game);

}  // namespace fs3
