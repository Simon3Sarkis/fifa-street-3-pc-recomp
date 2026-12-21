// fifastreet3 - the game's own settings for the launcher and PC SETTINGS, and its language.

#pragma once

#include <vector>

#include <rex/ui/overlay/launcher_overlay.h>

namespace fs3 {

// Language, quality and picture effects (their cvars live in fifastreet3_hooks.cpp and here).
std::vector<rex::ui::SettingsModel::GameOption> GameOptions();

// The running game was started with MSAA: an upscaler can only begin after a restart.
bool MsaaRunning();

// Turns the `language` setting into the console language the game reads (user_language). Before
// the game starts. A user_language set by hand wins.
void ResolveLanguage();

}  // namespace fs3
