// fifastreet3 - button pictures for PlayStation and Nintendo controllers and for the keyboard.
//
// The game's button pictures are small images in its menu archive (data/fe/fe.big). This redraws
// the letters on them (A -> cross, LB -> L1, ...) in the player's own data while the game reads
// it: the game files on disk stay as they are, and no game art is in this project (the symbols
// are drawn here, as strokes).

#pragma once

#include <cstdint>
#include <span>
#include <string>
#include <string_view>
#include <vector>

namespace fs3 {

enum class ButtonArt {
  kXbox,              // the game's own
  kPlayStation,       // cross, circle, square, triangle, L1 / R1 / L2 / R2, Create, Options
  kNintendoPosition,  // Switch letters of the buttons at the Xbox positions (A is the B button)
  kNintendoLabel,     // Switch letters as the game names them (Nintendo buttons by label)
  kKeyboard,          // the keys that stand for the buttons (KeyNames)
};

// The key of each button, as its picture shows it: up to four letters or digits, or an arrow
// ("^", "v", "<", ">"). Directions: up, left, down, right.
struct KeyNames {
  std::string a = "K", b = "L", x = "J", y = "I", back = "R", start = "ESC";
  std::string lb = "U", rb = "O", lt = "Q", rt = "E", l3 = "F", r3 = "V";
  std::string left_stick[4] = {"W", "A", "S", "D"};
  std::string right_stick[4] = {"^", "<", "v", ">"};
  std::string dpad[4] = {"1", "2", "3", "4"};
};

// The fe.big entries with button pictures.
inline constexpr std::string_view kButtonArtMovies[] = {
    "data/fe/icons.big", "data/fe/overlay_1.big", "data/fe/stdController.big"};

// One entry's data (RefPack) with the pictures of `art`, repacked into at most `packed.size()`
// bytes, exactly. Empty if nothing changes, the data isn't the expected one or
// it doesn't fit (the game's own pictures stay).
std::vector<uint8_t> PatchButtonMovie(std::string_view name, std::span<const uint8_t> packed,
                                      ButtonArt art, const KeyNames& keys = {});

// By how many bytes the last changed entry didn't fit, for the test.
extern int g_art_over;

// EA RefPack (0x10FB). Empty on bad data.
std::vector<uint8_t> RefPackDecompress(const uint8_t* data, size_t size);
// `fill_to`: make the result exactly this long if it would be shorter (the game stops at the end
// of the data and expects nothing behind it). Check the result's size.
std::vector<uint8_t> RefPackCompress(std::span<const uint8_t> data, size_t fill_to = 0);

}  // namespace fs3
