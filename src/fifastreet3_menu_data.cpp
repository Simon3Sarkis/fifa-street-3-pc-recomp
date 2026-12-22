// fifastreet3 - hands the game its menu archive with the button pictures of the player's
// controller (fifastreet3_button_art.cpp) and the PC SETTINGS entries in the main and pause menus
// (fifastreet3_menu_script.cpp). Nothing is written to disk.

#include <algorithm>
#include <array>
#include <cctype>
#include <cstring>
#include <utility>
#include <functional>
#include <map>
#include <memory>
#include <mutex>
#include <string>
#include <thread>

#include <rex/cvar.h>
#include <rex/filesystem/entry.h>
#include <rex/filesystem/file.h>
#include <rex/filesystem/vfs.h>
#include <rex/input/sdl/sdl_input_driver.h>
#include <rex/logging.h>

#include "fifastreet3_button_art.h"
#include "fifastreet3_menu_script.h"

REXCVAR_DEFINE_STRING(button_pictures, "auto", "FIFA Street 3",
                      "Button pictures in the game: auto (the first connected controller's; the "
                      "keyboard's keys with none), xbox (original), playstation, nintendo, "
                      "keyboard")
    .lifecycle(rex::cvar::Lifecycle::kRequiresRestart);

REXCVAR_DEFINE_BOOL(pc_settings_entry, true, "FIFA Street 3",
                    "PC SETTINGS in the game's main menu and pause menu (false: the console's "
                    "menus; the settings are then only in the launcher and the settings file)")
    .lifecycle(rex::cvar::Lifecycle::kRequiresRestart);

REXCVAR_DECLARE(bool, menu_mouse);

namespace fs3 {

namespace {

constexpr uint32_t kGenericRead = 0x80000000;
constexpr const char* kArchive = "game:\\data\\fe\\fe.big";

uint32_t ReadBE32(const uint8_t* p) {
  return (uint32_t(p[0]) << 24) | (uint32_t(p[1]) << 16) | (uint32_t(p[2]) << 8) | p[3];
}

ButtonArt WantedArt() {
  std::string kind = REXCVAR_GET(button_pictures);
  if (kind == "auto") {
    kind = rex::input::sdl::FirstPadFamily();
    if (kind.empty() && rex::cvar::Query<bool>("mnk_mode")) {
      kind = "keyboard";
    }
  }
  if (kind == "keyboard") {
    return ButtonArt::kKeyboard;
  }
  if (kind == "playstation") {
    return ButtonArt::kPlayStation;
  }
  if (kind == "nintendo") {
    return rex::cvar::Query<bool>("hid_nintendo_button_labels") ? ButtonArt::kNintendoLabel
                                                                : ButtonArt::kNintendoPosition;
  }
  return ButtonArt::kXbox;
}

// A key bind's first key, as a picture shows it.
std::string KeyName(const char* bind) {
  std::string key = rex::cvar::Query<std::string>(bind);
  key = key.substr(0, key.find(','));
  if (const size_t plus = key.rfind('+'); plus != std::string::npos && plus + 1 < key.size()) {
    key = key.substr(plus + 1);
  }
  std::erase(key, ' ');
  static constexpr std::pair<std::string_view, std::string_view> kShort[] = {
      {"Up", "^"},         {"Down", "v"},      {"Left", "<"},      {"Right", ">"},
      {"Escape", "ESC"},   {"Return", "ENT"},  {"Space", "SPC"},   {"Backspace", "BSP"},
      {"Control", "CTRL"}, {"Shift", "SHFT"},  {"PageUp", "PGUP"}, {"PageDown", "PGDN"},
  };
  for (const auto& [name, text] : kShort) {
    if (key == name) {
      return std::string(text);
    }
  }
  if (key.starts_with("Numpad")) {
    key = "N" + key.substr(6);
  }
  key.resize(std::min<size_t>(key.size(), 3));
  for (char& c : key) {
    c = char(std::toupper(uint8_t(c)));
  }
  return key;
}

KeyNames KeyNamesFromBinds() {
  KeyNames n;
  n.a = KeyName("keybind_a"), n.b = KeyName("keybind_b");
  n.x = KeyName("keybind_x"), n.y = KeyName("keybind_y");
  n.back = KeyName("keybind_back"), n.start = KeyName("keybind_start");
  n.lb = KeyName("keybind_left_shoulder"), n.rb = KeyName("keybind_right_shoulder");
  n.lt = KeyName("keybind_left_trigger"), n.rt = KeyName("keybind_right_trigger");
  n.l3 = KeyName("keybind_lstick_press"), n.r3 = KeyName("keybind_rstick_press");
  static constexpr const char* kDirections[] = {"up", "left", "down", "right"};
  for (int i = 0; i < 4; ++i) {
    const std::string direction = kDirections[i];
    n.left_stick[i] = KeyName(("keybind_lstick_" + direction).c_str());
    n.right_stick[i] = KeyName(("keybind_rstick_" + direction).c_str());
    n.dpad[i] = KeyName(("keybind_dpad_" + direction).c_str());
  }
  return n;
}

// One entry of the archive that is changed.
struct Movie {
  std::string name;
  size_t offset = 0;
  bool menu = false;            // gets a PC SETTINGS entry; else it has button pictures
  std::vector<uint8_t> packed;  // the game's own
  std::mutex mutex;
  std::map<ButtonArt, std::vector<uint8_t>> patched;  // empty = use the game's own
  // (A menu has one version, under kPlayStation.)
  // What this pass over the entry gets; chosen when its start is read, so that one load never
  // mixes two versions.
  ButtonArt serving = ButtonArt::kXbox;

  const std::vector<uint8_t>& Patched(ButtonArt art) {  // under the mutex
    auto it = patched.find(art);
    if (it == patched.end()) {
      it = patched.emplace(art, menu ? PatchMenuMovie(name, packed)
                                     : PatchButtonMovie(name, packed, art,
                                                        art == ButtonArt::kKeyboard
                                                            ? KeyNamesFromBinds()
                                                            : KeyNames{})).first;
    }
    return it->second;
  }
  ButtonArt Wanted() const { return menu ? ButtonArt::kPlayStation : WantedArt(); }
};

struct Archive {
  std::array<Movie, std::size(kButtonArtMovies) + std::size(kMenuMovies)> movies;

  void Filter(size_t offset, std::span<uint8_t> data) {
    for (Movie& movie : movies) {
      const size_t from = std::max(offset, movie.offset);
      const size_t to = std::min(offset + data.size(), movie.offset + movie.packed.size());
      if (from >= to) {
        continue;
      }
      std::lock_guard lock(movie.mutex);
      if (from == movie.offset) {
        const ButtonArt art = movie.Wanted();
        if (art != movie.serving && !movie.Patched(art).empty()) {
          REXLOG_INFO("menu data: {} read {} {}", movie.name,
                      movie.menu ? "with PC SETTINGS, version" : "with button set", int(art));
        }
        movie.serving = art;
      }
      if (movie.serving == ButtonArt::kXbox) {
        continue;
      }
      const auto& patched = movie.Patched(movie.serving);
      if (!patched.empty()) {
        std::memcpy(data.data() + (from - offset), patched.data() + (from - movie.offset),
                    to - from);
      }
    }
  }
};

}  // namespace

void InstallMenuChanges(rex::filesystem::VirtualFileSystem* vfs) {
  const bool pictures = REXCVAR_GET(button_pictures) != "xbox";
  const bool entry_wanted = REXCVAR_GET(pc_settings_entry);
  const bool background_wanted = WideSide() > 0.0f;
  const bool mouse_wanted = REXCVAR_GET(menu_mouse);
  if (!vfs || (!pictures && !entry_wanted && !background_wanted && !mouse_wanted)) {
    return;
  }
  rex::filesystem::Entry* entry = vfs->ResolvePath(kArchive);
  rex::filesystem::File* file = nullptr;
  if (!entry || XFAILED(entry->Open(kGenericRead, &file)) || !file) {
    return;
  }
  auto read = [&](size_t offset, size_t size) {
    std::vector<uint8_t> data(size);
    size_t got = 0;
    if (offset + size > entry->size() ||
        XFAILED(file->ReadSync(std::span<uint8_t>(data), offset, &got)) || got != size) {
      data.clear();
    }
    return data;
  };
  auto archive = std::make_shared<Archive>();
  size_t found = 0;
  const std::vector<uint8_t> start = read(0, 16);
  if (!start.empty() && !std::memcmp(start.data(), "BIG4", 4)) {
    const uint32_t count = ReadBE32(start.data() + 8);
    const std::vector<uint8_t> header =
        read(0, std::min<size_t>(ReadBE32(start.data() + 12), 1 << 20));
    size_t p = 16;
    for (uint32_t i = 0; i < count && p + 9 < header.size(); ++i) {
      const size_t offset = ReadBE32(header.data() + p), size = ReadBE32(header.data() + p + 4);
      p += 8;
      const auto* name = reinterpret_cast<const char*>(header.data() + p);
      const size_t length = strnlen(name, header.size() - p);
      p += length + 1;
      for (size_t m = 0; m < archive->movies.size(); ++m) {
        Movie& movie = archive->movies[m];
        movie.menu = m >= std::size(kButtonArtMovies);
        const std::string_view wanted =
            movie.menu ? kMenuMovies[m - std::size(kButtonArtMovies)] : kButtonArtMovies[m];
        const bool active = !movie.menu                ? pictures
                            : wanted == kBackgroundMovie ? background_wanted
                            : wanted == kMainMovie       ? mouse_wanted
                                                         : entry_wanted;
        if (active && std::string_view(name, length) == wanted &&
            movie.packed.empty() && size < (4u << 20)) {
          movie.name = std::string(wanted);
          movie.offset = offset;
          movie.packed = read(offset, size);
          found += !movie.packed.empty();
        }
      }
    }
  }
  file->Destroy();
  if (!found) {
    REXLOG_WARN("menu data: data/fe/fe.big is not as expected, the game's own stay");
    return;
  }
  entry->SetReadFilter(
      [archive](size_t offset, std::span<uint8_t> data) { archive->Filter(offset, data); });
  // Make the changes now (this controller's pictures), so that the game doesn't wait later.
  std::thread([archive]() {
    for (Movie& movie : archive->movies) {
      const ButtonArt art = movie.Wanted();
      if (!movie.packed.empty() && art != ButtonArt::kXbox) {
        std::lock_guard lock(movie.mutex);
        g_menu_fail_line = 0;
        const bool ok = !movie.Patched(art).empty();
        if (movie.name == kBackgroundMovie) {
          g_background_extended = ok;
        }
        if (ok || !movie.menu) {
          REXLOG_INFO("menu data: {} version {}: {}", movie.name, int(art),
                      ok ? "ready" : "unchanged");
        } else {
          REXLOG_WARN("menu data: {}: unchanged (fifastreet3_menu_script.cpp line {}) {}",
                      movie.name, g_menu_fail_line, g_menu_fail_text);
        }
      }
    }
  }).detach();
}

}  // namespace fs3
