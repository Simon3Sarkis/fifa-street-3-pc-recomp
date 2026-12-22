// fifastreet3 - the mouse in the game's menus: a pointer in the game's look, the option under it
// highlights by itself, a click chooses it. The menus' side is a small script added to their main
// movie (fifastreet3_mouse_script.h); a click arrives in the game as the button it stands for.
// The pointer shows when the mouse moves and hides when a controller is used.

#pragma once

#include <functional>
#include <optional>
#include <string>
#include <string_view>

namespace rex::input {
class InputSystem;
}
namespace rex::ui {
class Window;
}

namespace fs3 {

// Where the game's picture is in the window, in physical pixels.
struct PictureRect {
  float x = 0, y = 0, width = 0, height = 0;
};

// The menus' 1280 x 720 stage on the screen: what a wide or tall screen adds on each side, in its
// units, and whether a match is being played. In fifastreet3_hooks.cpp.
struct StageView {
  float side_x = 0, side_y = 0;
  bool in_match = false;
};
StageView CurrentStageView();

// On the UI thread. `picture` is called from there too.
void StartMouse(rex::ui::Window* window, rex::input::InputSystem* input,
                std::function<PictureRect()> picture);
void StopMouse();

// The menu script's side: its texts start with '@' (the game's keys never do).
std::optional<std::string> MouseText(std::string_view key);
bool MenuSoundsQuiet();

}  // namespace fs3
