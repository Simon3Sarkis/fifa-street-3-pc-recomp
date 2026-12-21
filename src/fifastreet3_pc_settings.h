// fifastreet3 - PC SETTINGS, the game's own GAME SETTINGS screen with the port's settings.
//
// The menus ask through calls they already make (fifastreet3_menu_script.cpp): text with
// ltxt(key) (LocalizeString), values with FS3_Profile.GetSetting / SetSetting for setting ids
// from kFirstPcSetting. The answers come from the SDK's settings model, as the launcher's do.

#pragma once

#include <cstdint>
#include <functional>
#include <optional>
#include <string>
#include <string_view>

namespace rex::ui {
class SettingsModel;
}

namespace fs3 {

inline constexpr int32_t kFirstPcSetting = 1000;

// The settings the screen shows and changes, and how to run a task on the UI thread (the model
// is used there only). Set once the game's window is up.
void SetPcSettingsModel(rex::ui::SettingsModel* model,
                        std::function<void(std::function<void()>)> run_in_ui);

// What EXIT GAME's Yes does: close the program as closing its window does.
void SetExitGame(std::function<void()> exit_game);

// ltxt(key): the text for the port's keys (PC_SETTINGS..., PCS_..., EXIT_GAME...), nothing for
// the game's.
std::optional<std::string> PcSettingsText(std::string_view key);

// GetSetting / SetSetting for the PC screen's setting ids.
std::string PcSettingsGet(int32_t id);
// `text` is a choice of the open PC screen that this PC can't use.
bool PcSettingsUnavailable(std::string_view text);
void PcSettingsSet(int32_t id, std::string_view value);

}  // namespace fs3
