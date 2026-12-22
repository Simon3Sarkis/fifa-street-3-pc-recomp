// fifastreet3 - button pictures for PlayStation and Nintendo controllers and the keyboard (see the
// header).

#include "fifastreet3_button_art.h"

#include <algorithm>
#include <array>
#include <cmath>
#include <cstring>
#include <string>

namespace fs3 {

std::vector<uint8_t> RefPackDecompress(const uint8_t* d, size_t n) {
  std::vector<uint8_t> out;
  if (n < 5 || d[1] != 0xFB) {
    return out;
  }
  const uint8_t flags = d[0];
  size_t p = 2;
  const size_t size_len = (flags & 0x80) ? 4 : 3;
  if (flags & 0x01) {
    p += size_len;
  }
  if (p + size_len > n) {
    return out;
  }
  size_t size = 0;
  for (size_t i = 0; i < size_len; ++i) {
    size = (size << 8) | d[p + i];
  }
  p += size_len;
  out.reserve(size);
  auto literal = [&](size_t count) {
    if (p + count > n) {
      return false;
    }
    out.insert(out.end(), d + p, d + p + count);
    p += count;
    return true;
  };
  while (p < n) {
    const uint8_t b0 = d[p];
    size_t lit, count, offset;
    if (b0 < 0x80) {
      if (p + 2 > n)
        return {};
      const uint8_t b1 = d[p + 1];
      p += 2;
      lit = b0 & 3;
      count = ((b0 & 0x1C) >> 2) + 3;
      offset = ((b0 & 0x60) << 3) + b1 + 1;
    } else if (b0 < 0xC0) {
      if (p + 3 > n)
        return {};
      const uint8_t b1 = d[p + 1], b2 = d[p + 2];
      p += 3;
      lit = b1 >> 6;
      count = (b0 & 0x3F) + 4;
      offset = ((b1 & 0x3F) << 8) + b2 + 1;
    } else if (b0 < 0xE0) {
      if (p + 4 > n)
        return {};
      const uint8_t b1 = d[p + 1], b2 = d[p + 2], b3 = d[p + 3];
      p += 4;
      lit = b0 & 3;
      count = ((b0 & 0x0C) << 6) + b3 + 5;
      offset = ((b0 & 0x10) << 12) + (b1 << 8) + b2 + 1;
    } else if (b0 < 0xFC) {
      ++p;
      if (!literal(((b0 & 0x1F) << 2) + 4))
        return {};
      continue;
    } else {
      ++p;
      if (!literal(b0 & 3))
        return {};
      break;
    }
    if (!literal(lit) || offset > out.size()) {
      return {};
    }
    const size_t from = out.size() - offset;
    for (size_t i = 0; i < count; ++i) {
      out.push_back(out[from + i]);
    }
  }
  if (out.size() < size) {
    return {};
  }
  out.resize(size);
  return out;
}

// Cheapest-path RefPack: the result has to fit where the original was, so every match length in
// each of the three command sizes is priced.
std::vector<uint8_t> RefPackCompress(std::span<const uint8_t> d, size_t fill_to) {
  const size_t n = d.size();
  constexpr int kHashBits = 16;
  constexpr size_t kMaxLen = 1028, kMaxOff = 131072;
  constexpr int kMaxChain = 256;
  struct Best {
    uint32_t off[3] = {};  // farthest-reaching match per command size
    uint16_t len[3] = {};
  };
  static constexpr size_t kOff[3] = {1024, 16384, 131072};
  static constexpr size_t kMinLen[3] = {3, 4, 5};
  static constexpr size_t kCap[3] = {10, 67, 1028};
  std::vector<Best> best(n);
  {
    std::vector<int32_t> head(size_t(1) << kHashBits, -1), prev(n, -1);
    auto hash = [&](size_t i) {
      return ((uint32_t(d[i]) << 16 | uint32_t(d[i + 1]) << 8 | d[i + 2]) * 2654435761u) >>
             (32 - kHashBits);
    };
    for (size_t i = 0; i + 3 <= n; ++i) {
      const uint32_t h = hash(i);
      const size_t room = std::min(kMaxLen, n - i);
      int chain = kMaxChain;
      size_t longest = 2;
      for (int32_t j = head[h]; j >= 0 && i - size_t(j) <= kMaxOff && chain-- > 0; j = prev[j]) {
        if (longest < room && d[j + longest] != d[i + longest]) {
          continue;
        }
        size_t len = 0;
        while (len < room && d[j + len] == d[i + len]) {
          ++len;
        }
        if (len <= longest) {
          continue;
        }
        longest = len;
        const size_t off = i - size_t(j);
        for (int c = 0; c < 3; ++c) {
          if (off <= kOff[c] && std::min(len, kCap[c]) > best[i].len[c]) {
            best[i].len[c] = uint16_t(std::min(len, kCap[c]));
            best[i].off[c] = uint32_t(off);
          }
        }
        if (len == room) {
          break;
        }
      }
      prev[i] = head[h];
      head[h] = int32_t(i);
    }
  }
  // cost[i][k]: cheapest bytes from i on, with k literals waiting (k = 4: a block of 4 or more is
  // open; blocks of up to 112 cost one byte, which 1/28 per 4 literals approximates).
  struct Step {
    uint16_t len = 0;  // 0 = literal
    uint8_t cls = 0;
  };
  std::vector<float> cost(n + 1, 0.0f);
  std::vector<Step> step(n + 1);
  for (size_t i = n; i-- > 0;) {
    cost[i] = cost[i + 1] + 1.05f;
    for (int c = 0; c < 3; ++c) {
      const size_t top = best[i].len[c];
      if (top < kMinLen[c]) {
        continue;
      }
      const size_t from = top > 200 ? top - 8 : kMinLen[c];
      for (size_t len = from; len <= top; ++len) {
        const float v = cost[i + len] + float(c + 2);
        if (v < cost[i]) {
          cost[i] = v;
          step[i] = {uint16_t(len), uint8_t(c)};
        }
      }
    }
  }
  std::vector<uint8_t> out;
  size_t lit = 0;    // start of the waiting literals
  size_t spare = 0;  // bytes to waste: a match can also be written as the next longer command
  size_t unpacked = 0;  // more to waste: this many matches from the start are written out in full
  auto flush_blocks = [&](size_t end) {
    while (end - lit >= 4) {
      const size_t block = std::min<size_t>(112, (end - lit) & ~size_t(3));
      out.push_back(uint8_t(0xE0 | (block / 4 - 1)));
      out.insert(out.end(), d.begin() + lit, d.begin() + lit + block);
      lit += block;
    }
  };
  auto write = [&]() {
    out.assign({0x10, 0xFB, uint8_t(n >> 16), uint8_t(n >> 8), uint8_t(n)});
    lit = 0;
    size_t i = 0, matches = 0;
    while (i < n) {
      if (!step[i].len) {
        ++i;
        continue;
      }
      if (matches++ < unpacked) {
        i += step[i].len;
        continue;
      }
      flush_blocks(i);
      const size_t k = i - lit, len = step[i].len, off = best[i].off[step[i].cls] - 1;
      int cls = step[i].cls;
      while (spare && cls < 2 && len >= kMinLen[cls + 1]) {
        ++cls;
        --spare;
      }
      if (cls == 0) {
        out.push_back(uint8_t(((off >> 3) & 0x60) | ((len - 3) << 2) | k));
        out.push_back(uint8_t(off));
      } else if (cls == 1) {
        out.push_back(uint8_t(0x80 | (len - 4)));
        out.push_back(uint8_t((k << 6) | (off >> 8)));
        out.push_back(uint8_t(off));
      } else {
        out.push_back(uint8_t(0xC0 | ((off >> 12) & 0x10) | (((len - 5) >> 6) & 0x0C) | k));
        out.push_back(uint8_t(off >> 8));
        out.push_back(uint8_t(off));
        out.push_back(uint8_t(len - 5));
      }
      out.insert(out.end(), d.begin() + lit, d.begin() + lit + k);
      i += len;
      lit = i;
    }
    flush_blocks(n);
    out.push_back(uint8_t(0xFC | (n - lit)));
    out.insert(out.end(), d.begin() + lit, d.end());
  };
  write();
  if (out.size() < fill_to) {
    spare = fill_to - out.size();
    write();
  }
  if (out.size() < fill_to && n >= fill_to) {
    // Still shorter: the most matches that can go without getting too long, then as above.
    size_t low = 0, high = n;
    while (low < high) {
      unpacked = (low + high + 1) / 2;
      spare = 0;
      write();
      (out.size() <= fill_to ? low : high) = out.size() <= fill_to ? unpacked : unpacked - 1;
    }
    for (int tries = 0; tries < 8 && out.size() != fill_to; ++tries) {
      unpacked = low - std::min<size_t>(low, size_t(tries));
      spare = 0;
      write();
      if (out.size() < fill_to) {
        spare = fill_to - out.size();
        write();
      }
    }
  }
  return out;
}

namespace {

uint32_t BE32(const uint8_t* p) {
  return (uint32_t(p[0]) << 24) | (uint32_t(p[1]) << 16) | (uint32_t(p[2]) << 8) | p[3];
}
uint32_t LE32(const uint8_t* p) {
  return (uint32_t(p[3]) << 24) | (uint32_t(p[2]) << 16) | (uint32_t(p[1]) << 8) | p[0];
}

// An image of a movie (a DDS inside the decompressed BIGF): its pixels or blocks, in place.
struct Image {
  uint8_t* data = nullptr;
  int w = 0, h = 0;
  bool dxt5 = false;
  size_t size() const { return dxt5 ? size_t(w / 4) * (h / 4) * 16 : size_t(w) * h * 4; }
};

Image FindImage(std::vector<uint8_t>& movie, std::string_view id) {
  Image image;
  if (movie.size() < 16 || std::memcmp(movie.data(), "BIGF", 4)) {
    return image;
  }
  const uint32_t count = BE32(movie.data() + 8);
  size_t p = 16;
  for (uint32_t i = 0; i < count && p + 9 < movie.size(); ++i) {
    const size_t off = BE32(movie.data() + p), size = BE32(movie.data() + p + 4);
    p += 8;
    const auto* name = reinterpret_cast<const char*>(movie.data() + p);
    const size_t len = strnlen(name, movie.size() - p);
    p += len + 1;
    if (std::string_view(name, len) != id) {
      continue;
    }
    if (off + size > movie.size() || size < 8 + 128 ||
        std::memcmp(movie.data() + off + 8, "DDS ", 4)) {
      return image;
    }
    uint8_t* dds = movie.data() + off + 8;
    image.h = int(LE32(dds + 12));
    image.w = int(LE32(dds + 16));
    image.dxt5 = !std::memcmp(dds + 84, "DXT5", 4);
    if (image.w <= 0 || image.h <= 0 || image.w > 4096 || image.h > 4096 ||
        8 + 128 + image.size() > size) {
      return Image{};
    }
    image.data = dds + 128;
    return image;
  }
  return image;
}

struct Point {
  float x, y;
};
using Stroke = std::vector<Point>;

Stroke Arc(float cx, float cy, float rx, float ry, float from, float to) {
  Stroke s;
  for (int i = 0; i <= 24; ++i) {
    const float a = (from + (to - from) * i / 24.0f) * 3.14159265f / 180.0f;
    s.push_back({cx + rx * std::cos(a), cy + ry * std::sin(a)});
  }
  return s;
}

// A letter: strokes in a box 1 high (y down) and `width` wide.
struct Letter {
  float width;
  std::vector<Stroke> strokes;
};

Letter LetterShape(char c) {
  auto join = [](std::initializer_list<Stroke> parts) {
    Stroke s;
    for (const Stroke& part : parts) {
      s.insert(s.end(), part.begin(), part.end());
    }
    return s;
  };
  switch (c) {
    case 'A':
      return {0.70f, {{{0, 1}, {0.35f, 0}, {0.70f, 1}}, {{0.13f, 0.68f}, {0.57f, 0.68f}}}};
    case 'B':
      return {0.58f,
              {join({{{0.28f, 0.47f}, {0, 0.47f}, {0, 0}, {0.28f, 0}},
                     Arc(0.28f, 0.235f, 0.24f, 0.235f, -90, 90)}),
               join({{{0, 0.47f}, {0, 1}, {0.30f, 1}},
                     Arc(0.30f, 0.735f, 0.28f, 0.265f, 90, -90)})}};
    case 'C':
      return {0.66f, {Arc(0.40f, 0.5f, 0.40f, 0.5f, -48, -312)}};
    case 'D':
      return {0.62f,
              {join({{{0.22f, 1}, {0, 1}, {0, 0}, {0.22f, 0}},
                     Arc(0.22f, 0.5f, 0.40f, 0.5f, -90, 90)})}};
    case 'E':
      return {0.52f, {{{0.52f, 0}, {0, 0}, {0, 1}, {0.52f, 1}}, {{0, 0.48f}, {0.44f, 0.48f}}}};
    case 'F':
      return {0.50f, {{{0.50f, 0}, {0, 0}, {0, 1}}, {{0, 0.48f}, {0.42f, 0.48f}}}};
    case 'G':
      return {0.74f,
              {join({Arc(0.40f, 0.5f, 0.40f, 0.5f, -48, -345),
                     {{0.76f, 0.56f}, {0.46f, 0.56f}}})}};
    case 'H':
      return {0.60f, {{{0, 0}, {0, 1}}, {{0.60f, 0}, {0.60f, 1}}, {{0, 0.48f}, {0.60f, 0.48f}}}};
    case 'I':
      return {0.40f, {{{0.20f, 0}, {0.20f, 1}}, {{0, 0}, {0.40f, 0}}, {{0, 1}, {0.40f, 1}}}};
    case 'J':
      return {0.46f, {join({{{0.46f, 0}}, Arc(0.23f, 0.74f, 0.23f, 0.26f, 0, 170)})}};
    case 'K':
      return {0.60f, {{{0, 0}, {0, 1}}, {{0.57f, 0}, {0, 0.60f}}, {{0.22f, 0.38f}, {0.60f, 1}}}};
    case 'L':
      return {0.52f, {{{0, 0}, {0, 1}, {0.52f, 1}}}};
    case 'M':
      return {0.76f, {{{0, 1}, {0, 0}, {0.38f, 0.60f}, {0.76f, 0}, {0.76f, 1}}}};
    case 'N':
      return {0.62f, {{{0, 1}, {0, 0}, {0.62f, 1}, {0.62f, 0}}}};
    case 'O':
      return {0.80f, {Arc(0.40f, 0.5f, 0.40f, 0.5f, 0, 360)}};
    case 'P':
      return {0.56f,
              {join({{{0, 1}, {0, 0}, {0.28f, 0}}, Arc(0.28f, 0.28f, 0.28f, 0.28f, -90, 90),
                     {{0, 0.56f}}})}};
    case 'Q':
      return {0.80f, {Arc(0.40f, 0.5f, 0.40f, 0.5f, 0, 360), {{0.50f, 0.70f}, {0.80f, 1.04f}}}};
    case 'R': {
      Stroke bowl = {{0, 1}, {0, 0}, {0.30f, 0}};
      const Stroke arc = Arc(0.30f, 0.27f, 0.27f, 0.27f, -90, 90);
      bowl.insert(bowl.end(), arc.begin(), arc.end());
      bowl.push_back({0, 0.54f});
      return {0.60f, {bowl, {{0.30f, 0.54f}, {0.60f, 1}}}};
    }
    case 'S':
      return {0.56f,
              {join({Arc(0.29f, 0.25f, 0.25f, 0.25f, -25, -270),
                     Arc(0.27f, 0.75f, 0.27f, 0.25f, -90, 155)})}};
    case 'T':
      return {0.60f, {{{0, 0}, {0.60f, 0}}, {{0.30f, 0}, {0.30f, 1}}}};
    case 'U':
      return {0.62f,
              {join({{{0, 0}}, Arc(0.31f, 0.69f, 0.31f, 0.31f, 180, 0), {{0.62f, 0}}})}};
    case 'V':
      return {0.68f, {{{0, 0}, {0.34f, 1}, {0.68f, 0}}}};
    case 'W':
      return {0.96f, {{{0, 0}, {0.24f, 1}, {0.48f, 0.22f}, {0.72f, 1}, {0.96f, 0}}}};
    case 'X':
      return {0.62f, {{{0, 0}, {0.62f, 1}}, {{0.62f, 0}, {0, 1}}}};
    case 'Y':
      return {0.64f, {{{0, 0}, {0.32f, 0.50f}, {0.64f, 0}}, {{0.32f, 0.50f}, {0.32f, 1}}}};
    case 'Z':
      return {0.58f, {{{0, 0}, {0.58f, 0}, {0, 1}, {0.58f, 1}}}};
    case '0':
      return {0.60f, {Arc(0.30f, 0.5f, 0.30f, 0.5f, 0, 360)}};
    case '1':
      return {0.26f, {{{0, 0.22f}, {0.26f, 0}, {0.26f, 1}}}};
    case '2': {
      Stroke s = Arc(0.28f, 0.28f, 0.28f, 0.28f, -170, 35);
      s.push_back({0, 1});
      s.push_back({0.58f, 1});
      return {0.58f, {s}};
    }
    case '3':
      return {
          0.56f,
          {Arc(0.27f, 0.25f, 0.26f, 0.25f, -160, 90), Arc(0.27f, 0.74f, 0.29f, 0.26f, -90, 160)}};
    case '4':
      return {0.64f, {{{0.46f, 1}, {0.46f, 0}, {0, 0.70f}, {0.64f, 0.70f}}}};
    case '5':
      return {0.56f,
              {join({{{0.52f, 0}, {0.08f, 0}, {0.03f, 0.44f}},
                     Arc(0.26f, 0.68f, 0.30f, 0.32f, -120, 150)})}};
    case '6':
      return {0.58f,
              {Arc(0.29f, 0.69f, 0.29f, 0.31f, 0, 360), {{0.46f, 0}, {0.16f, 0.36f}, {0.02f, 0.62f}}}};
    case '7':
      return {0.56f, {{{0, 0}, {0.56f, 0}, {0.16f, 1}}}};
    case '8':
      return {0.58f,
              {Arc(0.29f, 0.24f, 0.24f, 0.24f, 0, 360), Arc(0.29f, 0.74f, 0.29f, 0.26f, 0, 360)}};
    case '9':
      return {0.58f,
              {Arc(0.29f, 0.31f, 0.29f, 0.31f, 0, 360), {{0.12f, 1}, {0.42f, 0.64f}, {0.56f, 0.38f}}}};
    case '^':
      return {0.80f, {{{0, 0.42f}, {0.40f, 0.05f}, {0.80f, 0.42f}}, {{0.40f, 0.05f}, {0.40f, 0.95f}}}};
    case 'v':
      return {0.80f, {{{0, 0.58f}, {0.40f, 0.95f}, {0.80f, 0.58f}}, {{0.40f, 0.05f}, {0.40f, 0.95f}}}};
    case '<':
      return {0.90f, {{{0.37f, 0.10f}, {0, 0.5f}, {0.37f, 0.90f}}, {{0, 0.5f}, {0.90f, 0.5f}}}};
    case '>':
      return {0.90f, {{{0.53f, 0.10f}, {0.90f, 0.5f}, {0.53f, 0.90f}}, {{0, 0.5f}, {0.90f, 0.5f}}}};
    default:
      return {0, {}};
  }
}

enum class Role { kA, kB, kX, kY, kBack, kStart, kLB, kRB, kLT, kRT, kLS, kRS, kL3, kR3 };

// What a button shows: a word (letters above) or a symbol.
std::string Word(Role role, ButtonArt art) {
  const bool ps = art == ButtonArt::kPlayStation;
  switch (role) {
    case Role::kLB:
      return ps ? "L1" : "L";
    case Role::kRB:
      return ps ? "R1" : "R";
    case Role::kLT:
      return ps ? "L2" : "ZL";
    case Role::kRT:
      return ps ? "R2" : "ZR";
    case Role::kLS:
      return "L";
    case Role::kRS:
      return "R";
    case Role::kL3:
      return ps ? "L3" : "L";
    case Role::kR3:
      return ps ? "R3" : "R";
    default:
      return {};
  }
}

// Symbols in pixels around their centre.
std::vector<Stroke> Symbol(Role role, ButtonArt art) {
  const bool ps = art == ButtonArt::kPlayStation;
  switch (role) {
    case Role::kA:
      return {{{-4.6f, -4.6f}, {4.6f, 4.6f}}, {{4.6f, -4.6f}, {-4.6f, 4.6f}}};
    case Role::kB:
      return {Arc(0, 0, 5.4f, 5.4f, 0, 360)};
    case Role::kX:
      return {{{-4.5f, -4.5f}, {4.5f, -4.5f}, {4.5f, 4.5f}, {-4.5f, 4.5f}, {-4.5f, -4.5f}}};
    case Role::kY:
      return {{{0, -6.0f}, {5.5f, 3.5f}, {-5.5f, 3.5f}, {0, -6.0f}}};
    case Role::kBack:  // Create (three rays) / minus
      if (ps)
        return {{{0, -5.0f}, {0, 0.5f}},
                {{-5.6f, -2.2f}, {-3.4f, 2.6f}},
                {{5.6f, -2.2f}, {3.4f, 2.6f}}};
      return {{{-5.0f, 0}, {5.0f, 0}}};
    case Role::kStart:  // Options (three lines) / plus
      if (ps)
        return {{{-5.2f, -4.4f}, {5.2f, -4.4f}},
                {{-5.2f, 0}, {5.2f, 0}},
                {{-5.2f, 4.4f}, {5.2f, 4.4f}}};
      return {{{-5.0f, 0}, {5.0f, 0}}, {{0, -5.0f}, {0, 5.0f}}};
    default:
      return {};
  }
}

float Distance(const std::vector<Stroke>& strokes, float x, float y) {
  float best = 1e9f;
  for (const Stroke& s : strokes) {
    for (size_t i = 0; i + 1 < s.size(); ++i) {
      const float dx = s[i + 1].x - s[i].x, dy = s[i + 1].y - s[i].y;
      const float len2 = dx * dx + dy * dy;
      const float t =
          len2 > 0 ? std::clamp(((x - s[i].x) * dx + (y - s[i].y) * dy) / len2, 0.0f, 1.0f) : 0.0f;
      best = std::min(best, std::hypot(x - s[i].x - t * dx, y - s[i].y - t * dy));
    }
  }
  return best;
}

// An icons.big picture: where its letters are. Plain pictures are grey with light letters, lit
// ones have a light outline or are the other way round (`inverted`).
struct Icon {
  const char* id;
  int w, h;
  Role role;
  int x0, y0, x1, y1;
  bool inverted = false;
};

constexpr Icon kIcons[] = {
    {"32", 32, 32, Role::kB, 12, 9, 22, 24},     {"34", 32, 32, Role::kB, 12, 9, 22, 24},
    {"37", 32, 32, Role::kA, 10, 8, 23, 23},     {"39", 32, 32, Role::kA, 10, 8, 23, 23},
    {"42", 32, 32, Role::kY, 10, 10, 23, 24},    {"44", 32, 32, Role::kY, 10, 10, 23, 24},
    {"47", 32, 32, Role::kX, 10, 9, 23, 24},     {"49", 32, 32, Role::kX, 10, 9, 23, 24},
    {"52", 36, 32, Role::kBack, 11, 9, 24, 25},  {"54", 36, 32, Role::kBack, 11, 9, 24, 25},
    {"84", 36, 32, Role::kStart, 13, 9, 26, 25}, {"86", 36, 32, Role::kStart, 13, 9, 26, 25},
    {"62", 40, 40, Role::kLT, 15, 13, 30, 29},   {"64", 40, 40, Role::kLT, 15, 13, 30, 29, true},
    {"67", 40, 40, Role::kRT, 12, 14, 30, 29},   {"69", 40, 40, Role::kRT, 12, 14, 30, 29, true},
    {"73", 44, 32, Role::kLB, 17, 10, 35, 24},   {"75", 44, 32, Role::kLB, 17, 10, 35, 24},
    {"78", 44, 32, Role::kRB, 10, 10, 30, 24},   {"80", 44, 32, Role::kRB, 10, 10, 30, 24, true},
    {"7", 48, 36, Role::kRS, 16, 7, 35, 22},     {"9", 48, 36, Role::kRS, 16, 8, 34, 21},
    {"12", 48, 36, Role::kLS, 17, 7, 34, 22},    {"14", 48, 36, Role::kLS, 16, 8, 34, 21},
    {"95", 48, 36, Role::kL3, 17, 12, 34, 27},   {"97", 48, 36, Role::kL3, 17, 13, 32, 27},
    {"101", 48, 36, Role::kR3, 16, 12, 35, 27},  {"103", 48, 36, Role::kR3, 16, 13, 35, 27},
    {"22", 40, 60, Role::kLS, 13, 23, 31, 38},   {"24", 40, 60, Role::kLS, 13, 24, 30, 38},
    {"27", 60, 40, Role::kRS, 21, 13, 42, 28},   {"29", 60, 40, Role::kRS, 22, 14, 40, 27},
    {"57", 60, 40, Role::kLS, 23, 13, 41, 28},   {"59", 60, 40, Role::kLS, 24, 14, 40, 28},
    {"106", 40, 60, Role::kRS, 11, 23, 32, 38},  {"108", 40, 60, Role::kRS, 12, 24, 31, 37},
    {"111", 48, 40, Role::kRS, 20, 13, 40, 28},  {"113", 48, 40, Role::kRS, 21, 14, 39, 27},
    {"116", 48, 40, Role::kRS, 9, 13, 30, 28},   {"118", 48, 40, Role::kRS, 12, 14, 30, 27},
    {"121", 48, 40, Role::kLS, 22, 13, 39, 28},  {"123", 48, 40, Role::kLS, 22, 14, 37, 27},
    {"126", 48, 40, Role::kLS, 11, 13, 29, 28},  {"128", 48, 40, Role::kLS, 13, 14, 28, 27},
    {"132", 40, 48, Role::kLS, 13, 22, 31, 37},  {"134", 40, 48, Role::kLS, 14, 22, 30, 35},
    {"137", 40, 48, Role::kRS, 11, 22, 32, 37},  {"139", 40, 48, Role::kRS, 12, 22, 30, 35},
    {"142", 40, 48, Role::kLS, 13, 11, 31, 26},  {"144", 40, 48, Role::kLS, 13, 13, 29, 26},
    {"147", 40, 48, Role::kRS, 11, 11, 32, 26},  {"149", 40, 48, Role::kRS, 12, 13, 30, 26},
};

constexpr int kGrey = 102, kLight = 230;

bool DrawIcon(const Icon& icon, Image image, ButtonArt art, const KeyNames& keys = {}) {
  if (!image.data || image.dxt5 || image.w != icon.w || image.h != icon.h) {
    return false;
  }
  const bool face = icon.role <= Role::kY;
  const int base = icon.inverted ? kLight : kGrey, ink = icon.inverted ? kGrey : kLight;
  auto px = [&](int x, int y) { return image.data + (size_t(y) * image.w + x) * 4; };  // B G R A
  auto set = [&](int x, int y, int v) {
    uint8_t* p = px(x, y);
    p[0] = p[1] = p[2] = uint8_t(v);
  };

  const float cx = face ? 16.5f : (icon.x0 + icon.x1) * 0.5f;
  const float cy = face ? 16.5f : (icon.y0 + icon.y1) * 0.5f;
  const bool lit = face && px(16, 6)[0] > 166;
  const float reach = lit ? 8.4f : 9.7f;
  // Clear the letters. A face button's whole inside: its letters reach the lit ones' outline.
  for (int y = icon.y0 - 1; y <= icon.y1; ++y) {
    for (int x = icon.x0 - 1; x <= icon.x1; ++x) {
      const bool inside = !face || std::hypot(x + 0.5f - cx, y + 0.5f - cy) <= reach;
      const bool edge = x < icon.x0 || y < icon.y0 || x == icon.x1 || y == icon.y1;
      // The box's rim only holds the letters' soft edge; leave an outline that comes this close.
      if (inside && px(x, y)[3] >= 128 && (face || !edge || std::abs(px(x, y)[0] - base) < 50)) {
        set(x, y, base);
      }
    }
  }

  std::vector<Stroke> strokes;
  float half_width = 1.15f;
  const std::string word = art == ButtonArt::kKeyboard ? keys.rb : Word(icon.role, art);
  if (word.empty()) {
    strokes = Symbol(icon.role, art);
  } else {
    half_width = 1.35f;
    const float cap = std::min(10.4f, float(icon.y1 - icon.y0) - 3.0f);  // stroke centre lines
    const float gap = 4.2f;
    float width = -gap;
    for (char c : word) {
      width += LetterShape(c).width * cap + gap;
    }
    float x = cx - width * 0.5f;
    for (char c : word) {
      Letter letter = LetterShape(c);
      for (Stroke& s : letter.strokes) {
        for (Point& p : s) {
          p = {x + p.x * cap, cy + (p.y - 0.5f) * cap};
        }
        strokes.push_back(std::move(s));
      }
      x += letter.width * cap + gap;
    }
  }
  if (word.empty()) {
    for (Stroke& s : strokes) {
      for (Point& p : s) {
        p = {p.x + cx, p.y + cy};
      }
    }
  }
  for (int y = 0; y < image.h; ++y) {
    for (int x = 0; x < image.w; ++x) {
      const float cover =
          std::clamp(half_width + 0.5f - Distance(strokes, x + 0.5f, y + 0.5f), 0.0f, 1.0f);
      if (cover > 0 && px(x, y)[3] >= 128) {
        set(x, y, int(std::lround(px(x, y)[0] + (ink - px(x, y)[0]) * cover)));
      }
    }
  }
  return true;
}

uint8_t Byte(float v) {
  return uint8_t(std::lround(std::clamp(v, 0.0f, 255.0f)));
}

// A key of the keyboard in a picture: a rounded cap with its name, in pixels.
struct Key {
  std::string name;
  float x, y, w, h;
};

// Draws the whole picture anew: keys in the look of the game's buttons, `lit` with a light rim.
void DrawKeys(Image image, const std::vector<Key>& keys, bool lit) {
  auto box = [](const Key& k, float x, float y, float radius) {
    const float dx = std::abs(x - k.x - k.w * 0.5f) - k.w * 0.5f + radius;
    const float dy = std::abs(y - k.y - k.h * 0.5f) - k.h * 0.5f + radius;
    return std::hypot(std::max(dx, 0.0f), std::max(dy, 0.0f)) + std::min(std::max(dx, dy), 0.0f) -
           radius;
  };
  struct Name {
    std::vector<Stroke> strokes;
    float half_width;
  };
  std::vector<Name> names;
  for (const Key& k : keys) {
    float units = 0;
    for (char c : k.name) {
      units += LetterShape(c).width;
    }
    const float room = k.w - (lit ? 8.0f : 6.5f), gaps = float(k.name.size() - 1);
    float cap = std::min(k.h * 0.42f, 10.4f);
    const float gap = std::max(2.6f, cap * 0.36f);
    if (units > 0) {
      cap = std::min(cap, (room - gaps * gap) / units);
    }
    Name name{{}, std::clamp(cap * 0.125f, 0.7f, 1.3f)};
    float x = k.x + (k.w - units * cap - gaps * gap) * 0.5f;
    for (char c : k.name) {
      Letter letter = LetterShape(c);
      for (Stroke& s : letter.strokes) {
        for (Point& p : s) {
          p = {x + p.x * cap, k.y + k.h * 0.5f + (p.y - 0.5f) * cap};
        }
        name.strokes.push_back(std::move(s));
      }
      x += letter.width * cap + gap;
    }
    names.push_back(std::move(name));
  }
  for (int iy = 0; iy < image.h; ++iy) {
    for (int ix = 0; ix < image.w; ++ix) {
      const float x = ix + 0.5f, y = iy + 0.5f;
      float edge = 1e9f, ink = 0;
      for (size_t i = 0; i < keys.size(); ++i) {
        edge = std::min(edge, box(keys[i], x, y, std::min(4.5f, keys[i].h * 0.28f)));
        ink = std::max(ink, std::clamp(names[i].half_width + 0.5f - Distance(names[i].strokes, x, y),
                                       0.0f, 1.0f));
      }
      if (lit) {
        ink = std::max(ink, std::clamp(edge + 2.4f, 0.0f, 1.0f));
      }
      const float cover = std::clamp(0.5f - edge, 0.0f, 1.0f);
      const float shadow = 0.28f * std::clamp(1.0f - edge / 3.0f, 0.0f, 1.0f);
      const float alpha = cover + shadow * (1 - cover);
      const float grey = alpha > 0 ? cover * (kGrey + (kLight - kGrey) * ink) / alpha : 0.0f;
      uint8_t* p = image.data + (size_t(iy) * image.w + ix) * 4;
      p[3] = Byte(alpha * 255.0f);
      p[0] = p[1] = p[2] = p[3] ? Byte(grey) : uint8_t(0);
    }
  }
}

// Every button picture of icons.big: what it stands for. Directions: up 1, left 2, down 4, right 8.
struct KeyIcon {
  const char* id;
  std::string KeyNames::*key = nullptr;
  std::string (KeyNames::*keys)[4] = nullptr;
  int directions = 0;
  bool lit = false;
};

constexpr KeyIcon kKeyIcons[] = {
    {"32", &KeyNames::b},
    {"34", &KeyNames::b, nullptr, 0, true},
    {"37", &KeyNames::a},
    {"39", &KeyNames::a, nullptr, 0, true},
    {"42", &KeyNames::y},
    {"44", &KeyNames::y, nullptr, 0, true},
    {"47", &KeyNames::x},
    {"49", &KeyNames::x, nullptr, 0, true},
    {"52", &KeyNames::back},
    {"54", &KeyNames::back, nullptr, 0, true},
    {"84", &KeyNames::start},
    {"86", &KeyNames::start, nullptr, 0, true},
    {"62", &KeyNames::lt},
    {"64", &KeyNames::lt, nullptr, 0, true},
    {"67", &KeyNames::rt},
    {"69", &KeyNames::rt, nullptr, 0, true},
    {"73", &KeyNames::lb},
    {"75", &KeyNames::lb, nullptr, 0, true},
    {"78", &KeyNames::rb},
    {"80", &KeyNames::rb, nullptr, 0, true},
    {"95", &KeyNames::l3},
    {"97", &KeyNames::l3, nullptr, 0, true},
    {"101", &KeyNames::r3},
    {"103", &KeyNames::r3, nullptr, 0, true},
    {"2", nullptr, &KeyNames::dpad, 15},
    {"4", nullptr, &KeyNames::dpad, 15, true},
    {"17", nullptr, &KeyNames::dpad, 5},
    {"19", nullptr, &KeyNames::dpad, 5, true},
    {"89", nullptr, &KeyNames::dpad, 15},
    {"91", nullptr, &KeyNames::dpad, 15, true},
    {"12", nullptr, &KeyNames::left_stick, 15},
    {"14", nullptr, &KeyNames::left_stick, 15, true},
    {"22", nullptr, &KeyNames::left_stick, 5},
    {"24", nullptr, &KeyNames::left_stick, 5, true},
    {"57", nullptr, &KeyNames::left_stick, 10},
    {"59", nullptr, &KeyNames::left_stick, 10, true},
    {"132", nullptr, &KeyNames::left_stick, 1},
    {"134", nullptr, &KeyNames::left_stick, 1, true},
    {"121", nullptr, &KeyNames::left_stick, 2},
    {"123", nullptr, &KeyNames::left_stick, 2, true},
    {"142", nullptr, &KeyNames::left_stick, 4},
    {"144", nullptr, &KeyNames::left_stick, 4, true},
    {"126", nullptr, &KeyNames::left_stick, 8},
    {"128", nullptr, &KeyNames::left_stick, 8, true},
    {"7", nullptr, &KeyNames::right_stick, 15},
    {"9", nullptr, &KeyNames::right_stick, 15, true},
    {"106", nullptr, &KeyNames::right_stick, 5},
    {"108", nullptr, &KeyNames::right_stick, 5, true},
    {"27", nullptr, &KeyNames::right_stick, 10},
    {"29", nullptr, &KeyNames::right_stick, 10, true},
    {"137", nullptr, &KeyNames::right_stick, 1},
    {"139", nullptr, &KeyNames::right_stick, 1, true},
    {"111", nullptr, &KeyNames::right_stick, 2},
    {"113", nullptr, &KeyNames::right_stick, 2, true},
    {"147", nullptr, &KeyNames::right_stick, 4},
    {"149", nullptr, &KeyNames::right_stick, 4, true},
    {"116", nullptr, &KeyNames::right_stick, 8},
    {"118", nullptr, &KeyNames::right_stick, 8, true},
};

bool PatchKeyIcons(std::vector<uint8_t>& movie, const KeyNames& names) {
  bool any = false;
  for (const KeyIcon& icon : kKeyIcons) {
    const Image image = FindImage(movie, icon.id);
    if (!image.data || image.dxt5) {
      continue;
    }
    const float w = float(image.w), h = float(image.h);
    std::vector<Key> keys;
    // A key in the middle, wider for a longer name.
    auto middle = [&](const std::string& name) {
      const float height = std::min(h - 6.0f, 25.0f);
      const float width = std::min(w - 4.0f, height + 6.0f * float(name.size() - 1));
      keys.push_back({name, (w - width) * 0.5f, (h - height) * 0.5f, width, height});
    };
    if (icon.key) {
      const std::string& name = names.*icon.key;
      if (!name.empty()) {
        middle(name);
      }
    } else {
      const auto& group = names.*icon.keys;
      std::vector<const std::string*> used;
      for (int k = 0; k < 4; ++k) {
        if (icon.directions >> k & 1) {
          used.push_back(&group[k]);
        }
      }
      if (used.size() == 1) {
        middle(*used[0]);
      } else if (used.size() == 2) {
        const bool tall = icon.directions == 5;
        const float side = std::min((tall ? h : w) * 0.5f - 3.0f, (tall ? w : h) - 6.0f);
        for (int k = 0; k < 2; ++k) {
          const float along = (tall ? h : w) * 0.5f + (k ? 1.0f : -1.0f - side);
          const float across = ((tall ? w : h) - side) * 0.5f;
          keys.push_back({*used[k], tall ? across : along, tall ? along : across, side, side});
        }
      } else {  // like the keys lie on the keyboard: one above three
        const float side = std::min((w - 5.0f) / 3.0f, (h - 4.0f) / 2.0f);
        const float x = (w - side * 3 - 1) * 0.5f, y = (h - side * 2 - 0.5f) * 0.5f;
        keys.push_back({*used[0], x + side + 0.5f, y, side, side});
        for (int k = 1; k < 4; ++k) {
          keys.push_back({*used[k], x + (side + 0.5f) * float(k - 1), y + side + 0.5f, side, side});
        }
      }
    }
    if (!keys.empty()) {
      DrawKeys(image, keys, icon.lit);
      any = true;
    }
  }
  return any;
}

// Team select's controller becomes a small keyboard, in the same two colours.
bool PatchKeyboardPicture(std::vector<uint8_t>& movie) {
  const Image pad = FindImage(movie, "18");
  if (!pad.data || pad.dxt5 || pad.w != 92 || pad.h != 72) {
    return false;
  }
  auto box = [](float x, float y, float x0, float y0, float x1, float y1, float radius) {
    const float dx = std::abs(x - (x0 + x1) * 0.5f) - (x1 - x0) * 0.5f + radius;
    const float dy = std::abs(y - (y0 + y1) * 0.5f) - (y1 - y0) * 0.5f + radius;
    return std::hypot(std::max(dx, 0.0f), std::max(dy, 0.0f)) + std::min(std::max(dx, dy), 0.0f) -
           radius;
  };
  for (int iy = 0; iy < pad.h; ++iy) {
    for (int ix = 0; ix < pad.w; ++ix) {
      const float x = ix + 0.5f, y = iy + 0.5f;
      const float body = box(x, y, 12, 21, 80, 53, 5);
      float line = std::abs(body + 1.2f) - 1.2f;
      for (int row = 0; row < 3; ++row) {
        for (int k = 0; k < 8; ++k) {
          const float kx = 18.0f + k * 7.1f, ky = 26.0f + row * 6.2f;
          line = std::min(line, box(x, y, kx, ky, kx + 5.2f, ky + 4.4f, 1.0f));
        }
      }
      line = std::min(line, box(x, y, 32, 44.8f, 60, 48.6f, 1.0f));
      const float cover = std::clamp(0.5f - body, 0.0f, 1.0f);
      const float ink = std::clamp(0.5f - line, 0.0f, 1.0f) * 0.85f;
      const float close = std::clamp(1.0f - body / 9.0f, 0.0f, 1.0f);
      const float shadow = 0.45f * close * close;
      const float alpha = cover + shadow * (1 - cover);
      const float paper[3] = {196, 222, 230}, dark[3] = {90, 90, 90};  // B G R
      uint8_t* p = pad.data + (size_t(iy) * pad.w + ix) * 4;
      for (int c = 0; c < 3; ++c) {
        const float v = alpha > 0 ? cover * (paper[c] + (dark[c] - paper[c]) * ink) / alpha : 0.0f;
        p[c] = alpha > 0.02f ? Byte(v) : uint8_t(0);
      }
      p[3] = Byte(alpha * 255.0f);
    }
  }
  return true;
}

bool SwapImages(std::vector<uint8_t>& movie, const char* a, const char* b) {
  Image ia = FindImage(movie, a), ib = FindImage(movie, b);
  if (!ia.data || !ib.data || ia.w != ib.w || ia.h != ib.h || ia.dxt5 != ib.dxt5) {
    return false;
  }
  std::swap_ranges(ia.data, ia.data + ia.size(), ib.data);
  return true;
}

bool PatchIcons(std::vector<uint8_t>& movie, ButtonArt art) {
  bool any = false;
  if (art == ButtonArt::kNintendoPosition) {
    // The same letters, at the other button of the pair.
    for (const auto& [a, b] : {std::pair{"37", "32"}, {"39", "34"}, {"47", "42"}, {"49", "44"}}) {
      any |= SwapImages(movie, a, b);
    }
  }
  for (const Icon& icon : kIcons) {
    if (icon.role <= Role::kY && art != ButtonArt::kPlayStation) {
      continue;
    }
    any |= DrawIcon(icon, FindImage(movie, icon.id), art);
  }
  return any;
}

// Redraws a DXT5 picture: only the blocks it changes are packed again (two greys; the alpha and
// the other blocks stay).
bool DrawIconDxt5(const Icon& icon, Image image, ButtonArt art, const KeyNames& keys) {
  if (!image.data || !image.dxt5 || image.w != icon.w || image.h != icon.h) {
    return false;
  }
  std::vector<uint8_t> pixels(size_t(image.w) * image.h * 4);
  auto colours = [](const uint8_t* block, int out[4]) {  // green, 0-255
    for (int k = 0; k < 2; ++k) {
      const int c = block[8 + k * 2] | (block[9 + k * 2] << 8);
      out[k] = ((c >> 5) & 63) * 255 / 63;
    }
    out[2] = (out[0] * 2 + out[1]) / 3;
    out[3] = (out[0] + out[1] * 2) / 3;
  };
  for (int by = 0; by < image.h / 4; ++by) {
    for (int bx = 0; bx < image.w / 4; ++bx) {
      const uint8_t* block = image.data + (size_t(by) * (image.w / 4) + bx) * 16;
      int c[4];
      colours(block, c);
      for (int k = 0; k < 16; ++k) {
        uint8_t* p = &pixels[(size_t(by * 4 + k / 4) * image.w + bx * 4 + k % 4) * 4];
        p[0] = p[1] = p[2] = uint8_t(c[(block[12 + k / 4] >> (k % 4 * 2)) & 3]);
        p[3] = 255;
      }
    }
  }
  const std::vector<uint8_t> before = pixels;
  if (!DrawIcon(icon, Image{pixels.data(), image.w, image.h, false}, art, keys)) {
    return false;
  }
  for (int by = 0; by < image.h / 4; ++by) {
    for (int bx = 0; bx < image.w / 4; ++bx) {
      uint8_t* block = image.data + (size_t(by) * (image.w / 4) + bx) * 16;
      int v[16], low = 255, high = 0;
      bool changed = false;
      for (int k = 0; k < 16; ++k) {
        const size_t at = (size_t(by * 4 + k / 4) * image.w + bx * 4 + k % 4) * 4;
        v[k] = pixels[at];
        changed |= pixels[at] != before[at];
        low = std::min(low, v[k]);
        high = std::max(high, v[k]);
      }
      if (!changed) {
        continue;
      }
      const int ends[2] = {high, low};
      for (int k = 0; k < 2; ++k) {
        const int c = ((ends[k] * 31 + 127) / 255) << 11 | ((ends[k] * 63 + 127) / 255) << 5 |
                      ((ends[k] * 31 + 127) / 255);
        block[8 + k * 2] = uint8_t(c);
        block[9 + k * 2] = uint8_t(c >> 8);
      }
      int c[4];
      colours(block, c);
      for (int row = 0; row < 4; ++row) {
        int bits = 0;
        for (int k = 0; k < 4; ++k) {
          int pick = 0;
          for (int o = 1; o < 4; ++o) {
            if (std::abs(c[o] - v[row * 4 + k]) < std::abs(c[pick] - v[row * 4 + k])) {
              pick = o;
            }
          }
          bits |= pick << (k * 2);
        }
        block[12 + row] = uint8_t(bits);
      }
    }
  }
  return true;
}

// The HUD's gamebreaker prompt (RB 54, its glow 51). The movie also has EA's own PlayStation R1
// (60, glow 57); Nintendo's R and the keyboard's key are drawn.
bool PatchOverlay(std::vector<uint8_t>& movie, ButtonArt art, const KeyNames& keys) {
  if (art != ButtonArt::kPlayStation) {
    return DrawIconDxt5({"54", 48, 36, Role::kRB, 12, 12, 32, 26}, FindImage(movie, "54"), art,
                        keys);
  }
  const bool button = SwapImages(movie, "54", "60");
  return SwapImages(movie, "51", "57") || button;
}

// The controller on team select / choose sides: the movie has a PlayStation pad (fill 5, lines 4)
// next to the Xbox one in use (18); fit it into that picture.
bool PatchController(std::vector<uint8_t>& movie, ButtonArt art) {
  if (art != ButtonArt::kPlayStation) {
    return false;
  }
  const Image lines = FindImage(movie, "4"), fill = FindImage(movie, "5");
  Image pad = FindImage(movie, "18");
  if (!lines.data || !fill.data || !pad.data || lines.dxt5 || fill.dxt5 || pad.dxt5 ||
      lines.w != fill.w || lines.h != fill.h) {
    return false;
  }
  const float scale = std::max(float(fill.w) / pad.w, float(fill.h) / pad.h);
  auto sample = [&](const Image& im, float x, float y, float out[4]) {  // premultiplied
    const int x0 = int(std::floor(x)), y0 = int(std::floor(y));
    const float fx = x - x0, fy = y - y0;
    std::fill(out, out + 4, 0.0f);
    for (int k = 0; k < 4; ++k) {
      const int xx = x0 + (k & 1), yy = y0 + (k >> 1);
      if (xx < 0 || yy < 0 || xx >= im.w || yy >= im.h) {
        continue;
      }
      const float weight = ((k & 1) ? fx : 1 - fx) * ((k >> 1) ? fy : 1 - fy);
      const uint8_t* p = im.data + (size_t(yy) * im.w + xx) * 4;
      const float a = p[3] / 255.0f * weight;
      for (int c = 0; c < 3; ++c) {
        out[c] += p[c] * a;
      }
      out[3] += a;
    }
  };
  for (int y = 0; y < pad.h; ++y) {
    for (int x = 0; x < pad.w; ++x) {
      const float sx = (x + 0.5f - pad.w * 0.5f) * scale + fill.w * 0.5f - 0.5f;
      const float sy = (y + 0.5f - pad.h * 0.5f) * scale + fill.h * 0.5f - 0.5f;
      float under[4], over[4];
      sample(fill, sx, sy, under);
      sample(lines, sx, sy, over);
      uint8_t* p = pad.data + (size_t(y) * pad.w + x) * 4;
      const float a = over[3] + under[3] * (1 - over[3]);
      for (int c = 0; c < 3; ++c) {
        const float v = a > 0 ? (over[c] + under[c] * (1 - over[3])) / a : 0.0f;
        p[c] = uint8_t(std::clamp(v, 0.0f, 255.0f) + 0.5f);
      }
      p[3] = uint8_t(std::clamp(a * 255.0f, 0.0f, 255.0f) + 0.5f);
    }
  }
  return true;
}

}  // namespace

int g_art_over = 0;

std::vector<uint8_t> PatchButtonMovie(std::string_view name, std::span<const uint8_t> packed,
                                      ButtonArt art, const KeyNames& keys) {
  if (art == ButtonArt::kXbox) {
    return {};
  }
  std::vector<uint8_t> movie = RefPackDecompress(packed.data(), packed.size());
  if (movie.empty()) {
    return {};
  }
  bool changed = false;
  if (name == kButtonArtMovies[0]) {
    changed = art == ButtonArt::kKeyboard ? PatchKeyIcons(movie, keys) : PatchIcons(movie, art);
  } else if (name == kButtonArtMovies[1]) {
    changed = PatchOverlay(movie, art, keys);
  } else if (name == kButtonArtMovies[2]) {
    changed =
        art == ButtonArt::kKeyboard ? PatchKeyboardPicture(movie) : PatchController(movie, art);
  }
  if (!changed) {
    return {};
  }
  std::vector<uint8_t> result = RefPackCompress(movie, packed.size());
  if (result.size() != packed.size()) {
    g_art_over = int(result.size()) - int(packed.size());
    return {};
  }
  return result;
}

}  // namespace fs3
