// fifastreet3 - see fifastreet3_mouse.h.

#include "fifastreet3_mouse.h"

#include <algorithm>
#include <atomic>
#include <chrono>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <deque>
#include <mutex>
#include <vector>

#include <rex/cvar.h>
#include <rex/input/input.h>
#include <rex/input/input_system.h>
#include <rex/logging.h>
#include <rex/ui/ui_event.h>
#include <rex/ui/window.h>
#include <rex/ui/window_listener.h>
#include <rex/ui/windowed_app_context.h>

REXCVAR_DEFINE_BOOL(menu_mouse, true, "FIFA Street 3",
                    "The mouse in the game's menus: a pointer, the option under it highlights, "
                    "click to choose, right click to go back, wheel to move");

namespace fs3 {
namespace {

using rex::input::X_INPUT_GAMEPAD;

int64_t NowMs() {
  using namespace std::chrono;
  return duration_cast<milliseconds>(steady_clock::now().time_since_epoch()).count();
}

struct Button {
  std::string_view name;
  uint16_t mask;
  bool left_trigger = false, right_trigger = false;
};
// The buttons a click can stand for: what the script answers, and the help bar's picture names.
constexpr Button kButtons[] = {
    {"A", rex::input::X_INPUT_GAMEPAD_A},
    {"ADVANCE", rex::input::X_INPUT_GAMEPAD_A},
    {"B", rex::input::X_INPUT_GAMEPAD_B},
    {"X", rex::input::X_INPUT_GAMEPAD_X},
    {"OPTION_LEFT", rex::input::X_INPUT_GAMEPAD_X},
    {"Y", rex::input::X_INPUT_GAMEPAD_Y},
    {"OPTION_TOP", rex::input::X_INPUT_GAMEPAD_Y},
    {"BACK", rex::input::X_INPUT_GAMEPAD_B},
    {"START", rex::input::X_INPUT_GAMEPAD_START},
    {"UP", rex::input::X_INPUT_GAMEPAD_DPAD_UP},
    {"DOWN", rex::input::X_INPUT_GAMEPAD_DPAD_DOWN},
    {"LEFT", rex::input::X_INPUT_GAMEPAD_DPAD_LEFT},
    {"RIGHT", rex::input::X_INPUT_GAMEPAD_DPAD_RIGHT},
    {"L1", rex::input::X_INPUT_GAMEPAD_LEFT_SHOULDER},
    {"R1", rex::input::X_INPUT_GAMEPAD_RIGHT_SHOULDER},
    {"R3", rex::input::X_INPUT_GAMEPAD_RIGHT_THUMB},
    {"L2", 0, true, false},
    {"LT", 0, true, false},
    {"R2", 0, false, true},
    {"RT", 0, false, true},
};

std::atomic<bool> g_quiet{false};

// The pointer, drawn here in the look of the menus: a red brush stroke of an arrow with a white
// edge. `size`: its height in pixels.
struct CursorPicture {
  int size = 0, hot_x = 0, hot_y = 0;
  std::vector<uint8_t> rgba;
};
CursorPicture DrawCursor(int size) {
  CursorPicture out;
  out.size = size;
  struct P {
    float x, y;
  };
  // In a box 1 high; the tip is the hot spot.
  static constexpr P kArrow[] = {{0.10f, 0.06f}, {0.14f, 0.80f}, {0.32f, 0.64f}, {0.45f, 0.93f},
                                 {0.60f, 0.86f}, {0.47f, 0.58f}, {0.70f, 0.55f}};
  constexpr int kCount = int(std::size(kArrow));
  out.hot_x = int(0.088f * size), out.hot_y = int(0.035f * size);  // of its white edge
  auto hash = [](int x, int y) {
    uint32_t h = uint32_t(x) * 374761393u + uint32_t(y) * 668265263u;
    h = (h ^ (h >> 13)) * 1274126177u;
    return float((h ^ (h >> 16)) & 0xFFFF) / 65535.0f;
  };
  auto noise = [&](float x, float y) {
    const int ix = int(std::floor(x)), iy = int(std::floor(y));
    float fx = x - ix, fy = y - iy;
    fx = fx * fx * (3 - 2 * fx), fy = fy * fy * (3 - 2 * fy);
    const float top = hash(ix, iy) + (hash(ix + 1, iy) - hash(ix, iy)) * fx;
    const float low = hash(ix, iy + 1) + (hash(ix + 1, iy + 1) - hash(ix, iy + 1)) * fx;
    return top + (low - top) * fy;
  };
  auto distance = [&](float x, float y) {  // to the arrow's edge, negative inside
    float best = 1e9f;
    bool inside = false;
    for (int i = 0, j = kCount - 1; i < kCount; j = i++) {
      const P a = kArrow[j], b = kArrow[i];
      const float dx = b.x - a.x, dy = b.y - a.y;
      const float t =
          std::clamp(((x - a.x) * dx + (y - a.y) * dy) / (dx * dx + dy * dy), 0.0f, 1.0f);
      best = std::min(best, std::hypot(x - a.x - t * dx, y - a.y - t * dy));
      if ((a.y > y) != (b.y > y) && x < (b.x - a.x) * (y - a.y) / (b.y - a.y) + a.x) {
        inside = !inside;
      }
    }
    return inside ? -best : best;
  };
  out.rgba.resize(size_t(size) * size * 4);
  constexpr int kSub = 4;
  for (int py = 0; py < size; ++py) {
    for (int px = 0; px < size; ++px) {
      float sum[4] = {};
      for (int s = 0; s < kSub * kSub; ++s) {
        const float x = (px + (s % kSub + 0.5f) / kSub) / size;
        const float y = (py + (s / kSub + 0.5f) / kSub) / size;
        const float d = distance(x, y) + (noise(x * 22, y * 22) - 0.5f) * 0.022f;
        // Bristles run along the arrow, from the tip down.
        const float along = x * 0.45f + y * 0.89f, across = x * 0.89f - y * 0.45f;
        const float streak = noise(across * 34 + 7, along * 3.5f);
        float r = 0, g = 0, b = 0, a = 0;
        if (d < -0.030f) {
          const float shade = 0.80f + 0.34f * streak;
          r = 176 * shade, g = 16 * shade, b = 20 * shade, a = 1;
        } else if (d < 0.018f) {
          r = 250, g = 246, b = 236, a = 1;
        } else if (d < 0.048f) {
          r = 38, g = 30, b = 24, a = 0.92f;
        } else {
          const float close = std::clamp(1.0f - (d - 0.048f) / 0.05f, 0.0f, 1.0f);
          a = 0.30f * close * close;
        }
        sum[0] += r * a, sum[1] += g * a, sum[2] += b * a, sum[3] += a;
      }
      uint8_t* p = &out.rgba[(size_t(py) * size + px) * 4];
      for (int c = 0; c < 3; ++c) {
        p[c] = uint8_t(std::clamp(sum[3] > 0 ? sum[c] / sum[3] : 0.0f, 0.0f, 255.0f));
      }
      p[3] = uint8_t(std::lround(sum[3] / (kSub * kSub) * 255.0f));
    }
  }
  return out;
}

constexpr int64_t kPressMs = 70, kGapMs = 50;  // a press the game surely sees, and between two

class Mouse final : public rex::ui::WindowInputListener {
 public:
  Mouse(rex::ui::Window* window, rex::input::InputSystem* input,
        std::function<PictureRect()> picture)
      : window_(window), input_(input), picture_(std::move(picture)) {
    window_->AddInputListener(this, 0);
    input_->SetGuestPadHook([this](X_INPUT_GAMEPAD& pad, const auto& info) {
      return OnGuestPad(pad, info);
    });
  }
  ~Mouse() override {
    input_->SetGuestPadHook({});
    window_->RemoveInputListener(this);
  }

  // The window's events, on the UI thread.
  void OnMouseMove(rex::ui::MouseEvent& e) override { Move(float(e.x()), float(e.y())); }
  void OnMouseDown(rex::ui::MouseEvent& e) override {
    if (!Move(float(e.x()), float(e.y()))) {
      return;
    }
    std::lock_guard lock(mutex_);
    if (e.button() == rex::ui::MouseEvent::Button::kLeft) {
      click_ = true;
    } else if (e.button() == rex::ui::MouseEvent::Button::kRight && InMenus()) {
      Press("B");
    }
  }
  void OnMouseWheel(rex::ui::MouseEvent& e) override {
    std::lock_guard lock(mutex_);
    if (active_ && REXCVAR_GET(menu_mouse) && InMenus() && e.scroll_y() && presses_.size() < 4) {
      Press(e.scroll_y() > 0 ? "UP" : "DOWN");
    }
  }

  // Test runs: "x,y" in the menus' 1280 x 720 units, "@x,y" in window pixels, "click", "right",
  // "up", "down".
  void Debug(std::string_view what) {
    if (what.starts_with('@')) {
      float x = 0, y = 0;
      if (std::sscanf(std::string(what).c_str(), "@%f,%f", &x, &y) == 2) {
        Move(x, y);
      }
      return;
    }
    std::lock_guard lock(mutex_);
    float x = 0, y = 0;
    if (std::sscanf(std::string(what).c_str(), "%f,%f", &x, &y) == 2) {
      stage_x_ = x, stage_y_ = y;
      moved_ = true;
      Show(true);
    } else if (what == "click") {
      click_ = true;
    } else {
      Press(what == "right" ? "B" : what == "up" ? "UP" : "DOWN");
    }
  }

  // The menu script, on the game's thread.
  std::string Text(std::string_view key) {
    std::lock_guard lock(mutex_);
    if (key.starts_with("@M")) {
      menus_ms_ = NowMs();
      menus_ready_ = key != "@M0";
      wants_start_ = key == "@M2";
      g_quiet = false;
      if (!shown_ || !menus_ready_ || !(moved_ || click_)) {
        return {};
      }
      char text[64];
      std::snprintf(text, sizeof(text), "%.1f,%.1f,%d", stage_x_, stage_y_, click_ ? 1 : 0);
      moved_ = click_ = false;
      return text;
    }
    if (key.starts_with("@K")) {
      Press(key.substr(2));
    } else if (key.starts_with("@Q")) {
      g_quiet = key == "@Q1";
    }
    return {};
  }

 private:
  bool InMenus() const { return menus_ready_ && NowMs() - menus_ms_ < 300; }

  bool Move(float x, float y) {
    const PictureRect r = picture_();
    std::lock_guard lock(mutex_);
    if (!active_ || !REXCVAR_GET(menu_mouse) || r.width <= 0 || r.height <= 0) {
      return false;
    }
    const StageView view = CurrentStageView();
    const float sx = (x - r.x) / r.width * (1280.0f + 2 * view.side_x) - view.side_x;
    const float sy = (y - r.y) / r.height * (720.0f + 2 * view.side_y) - view.side_y;
    // A pointer that only trembles (a knocked table) doesn't take over from a controller.
    if (!shown_ && std::abs(sx - stage_x_) + std::abs(sy - stage_y_) < 6.0f) {
      return false;
    }
    stage_x_ = sx, stage_y_ = sy;
    moved_ = true;
    last_move_ms_ = NowMs();
    if (const int size = std::clamp(int(std::lround(r.height / 18.0f)), 28, 128);
        size != cursor_size_) {
      cursor_size_ = size;
      const CursorPicture c = DrawCursor(size);
      window_->SetCursorImage(c.rgba.data(), size, size, c.hot_x, c.hot_y);
    }
    Show(true);
    return true;
  }

  void Press(std::string_view name) {
    for (const Button& b : kButtons) {
      if (b.name == name) {
        presses_.push_back(&b);
        return;
      }
    }
    if (!name.empty()) {
      REXLOG_DEBUG("mouse: no button \"{}\"", name);
    }
  }

  // The pointer over the window (mutex held).
  void Show(bool show) {
    if (show == shown_) {
      return;
    }
    shown_ = show;
    REXLOG_DEBUG("mouse: pointer {}", show ? "shown" : "hidden");
    window_->app_context().CallInUIThreadDeferred([window = window_, show]() {
      window->SetCursorVisibility(show ? rex::ui::Window::CursorVisibility::kVisible
                                       : rex::ui::Window::CursorVisibility::kHidden);
    });
  }

  // The keyboard in the menus: Esc goes back, Enter starts at the title, the arrow keys (the right
  // stick in a match) move. What a key does is settled when it goes down: the Esc that pauses a
  // match must not leave the pause menu too.
  void Keyboard(X_INPUT_GAMEPAD& pad) {
    using namespace rex::input;
    const uint16_t buttons = uint16_t(pad.buttons);
    uint16_t result = buttons;
    const bool menus = InMenus();
    if (!(buttons & X_INPUT_GAMEPAD_START)) {
      start_is_back_ = menus && !wants_start_;
    } else if (start_is_back_) {
      result = uint16_t((result & ~X_INPUT_GAMEPAD_START) | X_INPUT_GAMEPAD_B);
    }
    if (menus && wants_start_ && (buttons & X_INPUT_GAMEPAD_A)) {
      result |= X_INPUT_GAMEPAD_START;
    }
    if (menus) {
      const int x = int16_t(pad.thumb_rx), y = int16_t(pad.thumb_ry);
      result |= y > 16000    ? X_INPUT_GAMEPAD_DPAD_UP
                : y < -16000 ? X_INPUT_GAMEPAD_DPAD_DOWN
                : x < -16000 ? X_INPUT_GAMEPAD_DPAD_LEFT
                : x > 16000  ? X_INPUT_GAMEPAD_DPAD_RIGHT
                             : 0;
      pad.thumb_rx = int16_t(0);
      pad.thumb_ry = int16_t(0);
    }
    pad.buttons = result;
  }

  uint32_t OnGuestPad(X_INPUT_GAMEPAD& pad, const rex::input::InputSystem::GuestPadInfo& info) {
    std::lock_guard lock(mutex_);
    const bool active = info.active;
    if (active != active_) {
      // The host's menus have the system's pointer.
      active_ = active;
      shown_ = false;
      cursor_size_ = 0;
      window_->app_context().CallInUIThreadDeferred(
          [window = window_]() { window->SetCursorImage(nullptr, 0, 0, 0, 0); });
    }
    const int64_t now = NowMs();
    if (!info.controller_used) {
      Keyboard(pad);
    }
    if (info.controller_used) {
      Show(false);
      presses_.clear();
    }
    // In a match the pointer goes when it rests.
    if (shown_ && active && !InMenus() && now - last_move_ms_ > 1500) {
      Show(false);
    }
    if (!pressed_ && !presses_.empty() && now >= next_ms_) {
      pressed_ = presses_.front();
      presses_.pop_front();
      next_ms_ = now + kPressMs;
      ++changes_;
    } else if (pressed_ && now >= next_ms_) {
      pressed_ = nullptr;
      next_ms_ = now + kGapMs;
      ++changes_;
    }
    if (pressed_ && active) {
      pad.buttons = uint16_t(uint16_t(pad.buttons) | pressed_->mask);
      pad.left_trigger = pressed_->left_trigger ? uint8_t(255) : uint8_t(pad.left_trigger);
      pad.right_trigger = pressed_->right_trigger ? uint8_t(255) : uint8_t(pad.right_trigger);
    }
    return changes_;
  }

  rex::ui::Window* window_;
  rex::input::InputSystem* input_;
  std::function<PictureRect()> picture_;

  std::mutex mutex_;
  float stage_x_ = 0, stage_y_ = 0;
  bool shown_ = false, moved_ = false, click_ = false;
  bool active_ = true;        // no host menu is open
  bool menus_ready_ = false;  // the game's menus take input
  bool wants_start_ = false;  // (the title screen: they wait for START)
  bool start_is_back_ = false;
  std::atomic<int> cursor_size_{0};  // of the picture the window has; 0 = the system's
  int64_t menus_ms_ = 0;      // when their script last asked
  int64_t last_move_ms_ = 0;
  std::deque<const Button*> presses_;
  const Button* pressed_ = nullptr;
  int64_t next_ms_ = 0;
  uint32_t changes_ = 0;
};

std::mutex g_mouse_mutex;
std::unique_ptr<Mouse> g_mouse;

}  // namespace

void StartMouse(rex::ui::Window* window, rex::input::InputSystem* input,
                std::function<PictureRect()> picture) {
  if (!window || !input) {
    return;
  }
  auto mouse = std::make_unique<Mouse>(window, input, std::move(picture));
  std::lock_guard lock(g_mouse_mutex);
  g_mouse = std::move(mouse);
}

void StopMouse() {
  std::unique_ptr<Mouse> mouse;
  std::lock_guard lock(g_mouse_mutex);
  mouse = std::move(g_mouse);
}

std::optional<std::string> MouseText(std::string_view key) {
  std::lock_guard lock(g_mouse_mutex);
  return g_mouse ? g_mouse->Text(key) : std::string();
}

bool MenuSoundsQuiet() {
  return g_quiet.load(std::memory_order_relaxed);
}

}  // namespace fs3

REXCVAR_DEFINE_COMMAND_ARGS(fs3_debug_mouse, [](std::string_view args) {
  std::lock_guard lock(fs3::g_mouse_mutex);
  if (fs3::g_mouse) {
    fs3::g_mouse->Debug(args);
  }
}, "FIFA Street 3/Debug", "Test runs: x,y (menu units), click, right, up or down");
