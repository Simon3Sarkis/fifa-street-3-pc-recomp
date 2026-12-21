// fifastreet3 - the display the game opens on. See fifastreet3_display.h.

#include "fifastreet3_display.h"

#include <algorithm>
#include <string>
#include <vector>

#include <rex/cvar.h>
#include <rex/logging.h>
#include <rex/ui/overlay/launcher_overlay.h>
#include <rex/ui/window.h>

#include "fifastreet3_launcher.h"

#if defined(_WIN32)
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>
#endif

REXCVAR_DEFINE_BOOL(match_display_resolution, true, "FIFA Street 3",
                    "Until a resolution is picked in PC SETTINGS: draw at the display's own size. "
                    "Off = the resolution in fifastreet3.toml")
    .lifecycle(rex::cvar::Lifecycle::kRequiresRestart);

namespace fs3 {

bool DisplaySize(int& width, int& height) {
  const int wanted = std::max(rex::cvar::Query<int32_t>("monitor"), 1);
#if defined(_WIN32)
  // The order of the `monitor` setting (SDL's): the primary display first, then the others.
  std::vector<std::wstring> devices;
  EnumDisplayMonitors(
      nullptr, nullptr,
      [](HMONITOR m, HDC, LPRECT, LPARAM data) -> BOOL {
        auto& list = *reinterpret_cast<std::vector<std::wstring>*>(data);
        MONITORINFOEXW info{};
        info.cbSize = sizeof(info);
        if (GetMonitorInfoW(m, &info)) {
          const bool primary = (info.dwFlags & MONITORINFOF_PRIMARY) != 0;
          list.insert(primary ? list.begin() : list.end(), info.szDevice);
        }
        return TRUE;
      },
      reinterpret_cast<LPARAM>(&devices));
  if (devices.empty()) {
    return false;
  }
  const auto& device = devices[size_t(wanted) <= devices.size() ? size_t(wanted - 1) : 0];
  DEVMODEW mode{};
  mode.dmSize = sizeof(mode);
  if (!EnumDisplaySettingsW(device.c_str(), ENUM_CURRENT_SETTINGS, &mode)) {
    return false;
  }
  width = int(mode.dmPelsWidth);
  height = int(mode.dmPelsHeight);
#else
  const auto displays = rex::ui::EnumerateDisplays();
  if (displays.empty()) {
    return false;
  }
  const auto& d = displays[size_t(wanted) <= displays.size() ? size_t(wanted - 1) : 0];
  width = d.width;
  height = d.height;
#endif
  return width > 0 && height > 0;
}

std::map<std::string, std::string> NativeResolution() {
  int width = 0, height = 0;
  if (!DisplaySize(width, height)) {
    return {};
  }
  const auto fit = rex::ui::SettingsModel::ResolutionForDisplay(width, height);
  return {{"resolution", fit.resolution},
          {"render_height", "0"},
          {"draw_resolution_scale_x", std::to_string(fit.scale)},
          {"draw_resolution_scale_y", std::to_string(fit.scale)}};
}

void MatchDisplayResolution() {
  if (!REXCVAR_GET(match_display_resolution) || IsScriptedRun()) {
    return;
  }
  for (const char* name : {"resolution", "render_height", "draw_resolution_scale_x"}) {
    const auto* flag = rex::cvar::GetFlagInfo(name);
    if (flag && (flag->source == rex::cvar::Source::kCommandLine ||
                 flag->source == rex::cvar::Source::kEnvironment)) {
      return;
    }
  }
  if (UserSettingsHave("draw_resolution_scale_x")) {
    return;  // picked in PC SETTINGS
  }
  const auto values = NativeResolution();
  for (const auto& [name, value] : values) {
    rex::cvar::SetFlagByName(name, value);
  }
  if (!values.empty()) {
    REXLOG_INFO("fs3: first start at the display's size: {} x {}", values.at("resolution"),
                values.at("draw_resolution_scale_x"));
  }
}

}  // namespace fs3
