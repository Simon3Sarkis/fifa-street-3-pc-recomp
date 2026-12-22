// fifastreet3 - PC SETTINGS and EXIT GAME in the game's own menus: entries in the main and pause
// menus; PC SETTINGS opens the game's GAME SETTINGS screen with the port's settings
// (fifastreet3_pc_settings.h), EXIT GAME asks with the game's popup and closes the program.
//
// The menus are scripted movies (EA's "Apt") in the game's menu archive. This edits the player's
// own data while the game reads it, as the button pictures do: the files on disk stay as they
// are and no game data is in this project.

#pragma once

#include <atomic>
#include <cstdint>
#include <span>
#include <string>
#include <string_view>
#include <vector>

namespace rex::filesystem {
class VirtualFileSystem;
}

namespace fs3 {

// The fe.big entries changed: main menu, pause menu, GAME SETTINGS (from each), background.
inline constexpr std::string_view kMenuMovies[] = {
    "data/fe/MainMenu.big", "data/fe/67_pauseMenu.big", "data/fe/30_gameSettings.big",
    "data/fe/69_gameSettings.big", "data/fe/backgroundManager.big", "data/fe/main.big"};
// The picture behind the menus, on wide screens only (cvar wide_menu_art).
inline constexpr std::string_view kBackgroundMovie = kMenuMovies[4];
// The movie the others run in: the mouse (cvar menu_mouse, fifastreet3_mouse_script.h).
inline constexpr std::string_view kMainMovie = kMenuMovies[5];
// How far the screen reaches past the 1280 x 720 stage on each side, in its units (0: 16:9 or
// narrower, or not wanted). In fifastreet3_hooks.cpp.
float WideSide();
// The background now reaches the screen's sides itself (else the hooks continue it by reflection).
extern std::atomic<bool> g_background_extended;

// Text keys the new entries use; the game looks them up like its own (its LocalizeString), and
// the port answers. Looking up kPcSettingsModeKey is how the menus say "the entry was chosen":
// the GAME SETTINGS screen opened next is the PC one.
inline constexpr std::string_view kPcSettingsKey = "PC_SETTINGS";
inline constexpr std::string_view kPcSettingsHelpKey = "PC_SETTINGS_HELP";
inline constexpr std::string_view kPcSettingsModeKey = "PC_SETTINGS_MODE";
// EXIT GAME (main menu and pause menu): its name and help, the game's own Yes / No popup asks
// (from the pause menu: a match in progress is lost), and Yes looks up kExitGameNowKey.
inline constexpr std::string_view kExitGameKey = "EXIT_GAME";
inline constexpr std::string_view kExitGameHelpKey = "EXIT_GAME_HELP";
inline constexpr std::string_view kExitGameConfirmKey = "EXIT_GAME_CONFIRM";
inline constexpr std::string_view kExitGameConfirmMatchKey = "EXIT_GAME_CONFIRM_MATCH";
inline constexpr std::string_view kExitGameNowKey = "EXIT_GAME_NOW";

// One entry's data (RefPack) with the new menu entry, repacked into exactly `packed.size()`
// bytes. Empty if the data isn't the expected one or it doesn't fit (the game's own stays).
std::vector<uint8_t> PatchMenuMovie(std::string_view name, std::span<const uint8_t> packed);

// The fifastreet3_menu_script.cpp line of the check that stopped the last failed PatchMenuMovie
// (0: none), for the log.
extern int g_menu_fail_line;
// A mistake in the mouse script, if that was it.
extern std::string g_menu_fail_text;

// In fifastreet3_menu_data.cpp:
// Sets the game up to read its menu archive with the button pictures of the player's controller
// (cvar button_pictures) and the PC SETTINGS entries (cvar pc_settings_entry). Call before the
// game runs (OnPreLaunchModule).
void InstallMenuChanges(rex::filesystem::VirtualFileSystem* vfs);

}  // namespace fs3
