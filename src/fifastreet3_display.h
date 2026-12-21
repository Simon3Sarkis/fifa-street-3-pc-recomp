// fifastreet3 - the display the game opens on, and the resolution that fits it.

#pragma once

#include <map>
#include <string>

namespace fs3 {

// The size of the display the `monitor` setting names (real pixels, its current mode). False if it
// can't be read. Works before any window exists on Windows.
bool DisplaySize(int& width, int& height);

// The settings that draw the game at the size of a display: resolution (the game's 720p or 1080p
// mode) and draw_resolution_scale_x / _y; the smallest size that covers it (1440p: 720p x 2, 4K:
// 720p x 3, 1280 x 800: 720p x 1). Empty if the display can't be read.
std::map<std::string, std::string> NativeResolution();

// First start (and until the player picks a resolution): applies NativeResolution. Scripted runs,
// a value on the command line and one in the player's settings file are left alone. Call once the
// GPU settings exist (OnFinalizePaths), before PlanRenderSize.
void MatchDisplayResolution();

}  // namespace fs3
