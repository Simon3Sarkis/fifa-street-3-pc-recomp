// Button pictures and menu changes, outside the game: patches the entries of the player's
// fe.big and writes the results (decompressed) for a look. button_art_test <fe.big> <out folder>
#include <chrono>
#include <cstdio>
#include <cstring>
#include <fstream>
#include <iterator>
#include <string>

#include "../src/fifastreet3_button_art.h"
#include "../src/fifastreet3_menu_script.h"

static uint32_t BE(const uint8_t* p) {
  return p[0] << 24 | p[1] << 16 | p[2] << 8 | p[3];
}

int main(int argc, char** argv) {
  if (argc < 3)
    return 2;
  std::ifstream f(argv[1], std::ios::binary);
  std::vector<uint8_t> big((std::istreambuf_iterator<char>(f)), {});
  int bad = 0;
  size_t p = 16;
  for (uint32_t i = 0, n = BE(big.data() + 8); i < n; ++i) {
    const uint32_t off = BE(&big[p]), size = BE(&big[p + 4]);
    const std::string name = reinterpret_cast<const char*>(&big[p + 8]);
    p += 8 + name.size() + 1;
    for (auto movie : fs3::kMenuMovies) {
      if (name != movie)
        continue;
      const auto plain = fs3::RefPackDecompress(&big[off], size);
      fs3::g_menu_fail_line = 0;
      const auto out = fs3::PatchMenuMovie(name, {&big[off], size});
      const auto data = fs3::RefPackDecompress(out.data(), out.size());
      // (The unpacked size may grow: the game sizes it from the RefPack header.)
      const bool ok = out.size() == size && data.size() >= plain.size();
      std::printf("%s: menu entry %s (%zu of %u)", name.c_str(), ok ? "added" : "NOT added",
                  fs3::RefPackCompress(data).size(), size);
      if (!ok) {
        std::printf(", stopped at fifastreet3_menu_script.cpp line %d", fs3::g_menu_fail_line);
      }
      std::printf("\n");
      bad += !ok;
      std::ofstream o(std::string(argv[2]) + "/" + name.substr(8) + ".menu", std::ios::binary);
      o.write(reinterpret_cast<const char*>(data.data()), data.size());
    }
    for (auto movie : fs3::kButtonArtMovies) {
      if (name != movie)
        continue;
      const std::span<const uint8_t> packed(&big[off], size);
      const auto plain = fs3::RefPackDecompress(packed.data(), size);
      const auto again = fs3::RefPackCompress(plain);
      const bool round = fs3::RefPackDecompress(again.data(), again.size()) == plain;
      std::printf("%s: packed %u, repacked %zu, round trip %s\n", name.c_str(), size, again.size(),
                  round ? "ok" : "BAD");
      bad += !round;
      for (int art = 1; art <= 4; ++art) {
        const auto t0 = std::chrono::steady_clock::now();
        const auto out = fs3::PatchButtonMovie(name, packed, fs3::ButtonArt(art));
        const auto ms =
            std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - t0)
                .count();
        std::printf("  art %d: %s, %.0f ms, %d over\n", art, out.empty() ? "not changed" : "patched", ms, fs3::g_art_over);
        if (out.empty())
          continue;
        const auto data = fs3::RefPackDecompress(out.data(), out.size());
        bad += data.size() != plain.size() || out.size() != size;
        std::ofstream o(std::string(argv[2]) + "/" + name.substr(8) + "." + std::to_string(art),
                        std::ios::binary);
        o.write(reinterpret_cast<const char*>(data.data()), data.size());
      }
    }
  }
  return bad;
}
