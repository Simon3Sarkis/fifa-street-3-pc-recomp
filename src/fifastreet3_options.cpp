// fifastreet3 - the game's own settings for the launcher and PC SETTINGS, and its language.

#include "fifastreet3_options.h"

#include <algorithm>
#include <cctype>
#include <cstdlib>
#include <string>
#include <string_view>

#include <rex/cvar.h>
#include <rex/logging.h>

#if defined(_WIN32)
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>
#endif

REXCVAR_DECLARE(uint32_t, user_language);

REXCVAR_DEFINE_STRING(language, "auto", "FIFA Street 3",
                      "Game language: auto (the system's), en, fr, de, es or it")
    .allowed({"auto", "en", "fr", "de", "es", "it"})
    .lifecycle(rex::cvar::Lifecycle::kRequiresRestart);

namespace fs3 {

namespace {

// The languages on the disc, with the console's numbers for them (XLanguage).
struct Language {
  const char* code;
  uint32_t id;
};
constexpr Language kLanguages[] = {{"en", 1}, {"de", 3}, {"fr", 4}, {"es", 5}, {"it", 6}};

// The system's language as two letters ("de"), empty if unknown.
std::string SystemLanguage() {
#if defined(_WIN32)
  wchar_t name[LOCALE_NAME_MAX_LENGTH] = {};
  // The language Windows itself is shown in (not the regional formats).
  if (LCIDToLocaleName(MAKELCID(GetUserDefaultUILanguage(), SORT_DEFAULT), name,
                       LOCALE_NAME_MAX_LENGTH, 0) > 2) {
    return {char(name[0]), char(name[1])};
  }
  return {};
#else
  for (const char* variable : {"LC_ALL", "LC_MESSAGES", "LANG"}) {
    const char* value = std::getenv(variable);
    if (value && std::string_view(value).size() >= 2) {
      return std::string(value, 2);
    }
  }
  return {};
#endif
}

}  // namespace

void ResolveLanguage() {
  const std::string setting = REXCVAR_GET(language);
  if (const auto* flag = rex::cvar::GetFlagInfo("user_language");
      setting == "auto" && flag && flag->source != rex::cvar::Source::kDefault) {
    REXLOG_INFO("fs3: language {} (user_language)", REXCVAR_GET(user_language));
    return;
  }
  const std::string code = setting == "auto" ? SystemLanguage() : setting;
  uint32_t id = 1;
  for (const Language& l : kLanguages) {
    if (code == l.code) {
      id = l.id;
    }
  }
  REXCVAR_SET(user_language, id);
  REXLOG_INFO("fs3: language {} (setting {}, system {})", id, setting, SystemLanguage());
}

std::vector<rex::ui::SettingsModel::GameOption> GameOptions() {
  using Option = rex::ui::SettingsModel::GameOption;
  std::vector<Option> options;
  options.push_back(
      {"language", "language", "Display", "Language",
       "The language of the game. Automatic: the language of your system.", true,
       {{"Automatic", "auto", "The language of your system, English if the game doesn't have it.", {}},
        {"English", "en", "", {}},
        {"Deutsch", "de", "", {}},
        {"Fran\xC3\xA7" "ais", "fr", "", {}},
        {"Espa\xC3\xB1ol", "es", "", {}},
        {"Italiano", "it", "", {}}}});
  options.push_back(
      {"quality", "", "Graphics", "Graphics quality",
       "Original: the console's picture. Fast and Fastest are for weak PCs; a smaller resolution "
       "helps further.",
       true,
       {{"Original", "", "The console's picture: 4x anti-aliasing, all shadows and effects.",
         {{"scene_msaa", "4"},
          {"player_shadows", "2"},
          {"effect_bloom", "true"},
          {"effect_depth_of_field", "true"},
          {"effect_vignette", "true"}}},
        {"Fast", "", "No anti-aliasing, everything else as on the console: by far the biggest gain.",
         {{"scene_msaa", "0"},
          {"player_shadows", "2"},
          {"effect_bloom", "true"},
          {"effect_depth_of_field", "true"},
          {"effect_vignette", "true"}}},
        {"Fastest", "", "Also simple shadows and no picture effects.",
         {{"scene_msaa", "0"},
          {"player_shadows", "1"},
          {"effect_bloom", "false"},
          {"effect_depth_of_field", "false"},
          {"effect_vignette", "false"}}}}});
  options.push_back(
      {"anti_aliasing", "scene_msaa", "Graphics", "Anti-aliasing",
       "Smooth edges on players and the court. 4x as on the console; Off is much faster on weak "
       "PCs.",
       true,
       {{"4x MSAA", "4", "As on the console.", {}},
        {"2x MSAA", "2", "A little faster.", {}},
        {"Off", "0", "Much faster on weak PCs: the court is drawn once per frame instead of in "
                     "parts. Edge smoothing below hides most of the difference.", {}}}});
  options.push_back(
      {"player_shadows", "player_shadows", "Effects", "Player shadows",
       "Full: as on the console. Simple: only the soft shadow under the feet.", false,
       {{"Full", "2", "", {}}, {"Simple", "1", "", {}}, {"Off", "0", "", {}}}});
  auto toggle = [&](const char* cvar, const char* label, const char* help) {
    options.push_back({cvar, cvar, "Effects", label, help, false,
                       {{"On", "true", "", {}}, {"Off", "false", "", {}}}});
  };
  toggle("effect_bloom", "Bloom", "A glow around bright parts of the picture.");
  toggle("effect_depth_of_field", "Depth of field",
         "Blurs what the camera isn't focused on, in replays and close-ups.");
  toggle("effect_vignette", "Dark corners", "Darkens the corners of the picture (vignette).");
  return options;
}

}  // namespace fs3
