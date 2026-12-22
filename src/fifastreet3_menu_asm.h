// fifastreet3 - script code for the game's Apt movies: instructions with names for places and
// values, and a small compiler for ActionScript-like source (fifastreet3_menu_compiler.cpp).
// fifastreet3_menu_script.cpp puts the result into a movie.

#pragma once

#include <cstdint>
#include <initializer_list>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

namespace fs3 {

enum Op : uint8_t {
  kEnd = 0x00,
  kSubtract = 0x0B,
  kMultiply = 0x0C,
  kDivide = 0x0D,
  kNot = 0x12,
  kPop = 0x17,
  kGetVariable = 0x1C,
  kSetVariable = 0x1D,
  kTrace = 0x26,
  kDefineLocal = 0x3C,
  kCallFunction = 0x3D,
  kReturn = 0x3E,
  kModulo = 0x3F,
  kNewObject = 0x40,
  kTypeOf = 0x44,
  kInitArray = 0x42,
  kInitObject = 0x43,
  kAdd = 0x47,
  kLess = 0x48,
  kEquals = 0x49,
  kToNumber = 0x4A,
  kDup = 0x4C,
  kGetMember = 0x4E,
  kSetMember = 0x4F,
  kIncrement = 0x50,
  kCallMethod = 0x52,
  kGreater = 0x67,
  kGotoFrame = 0x81,
  kSetRegister = 0x87,
  kConstantPool = 0x88,
  kDefineFunction2 = 0x8E,
  kPush = 0x96,
  kJump = 0x99,
  kDefineFunction = 0x9B,
  kIf = 0x9D,
  kLabel = 0xFF,  // Asm only: a place jumps go to
};

// Constant types in the table.
enum : uint32_t {
  kString = 1,
  kUndefined = 3,
  kRegister = 4,
  kBool = 5,
  kFloat = 6,
  kInteger = 7,
  kPoolString = 8
};

struct Constant {
  uint32_t type, value;
  bool operator==(const Constant&) const = default;
  bool operator<(const Constant& o) const {
    return type != o.type ? type < o.type : value < o.value;
  }
};

// A pushed value in new code: a string (from the movie's pool, added if new) or a constant.
struct Val {
  std::string text;
  std::optional<Constant> constant;
};
inline Val S(std::string_view text) { return {std::string(text), std::nullopt}; }
inline Val I(int32_t v) { return {{}, Constant{kInteger, uint32_t(v)}}; }
inline Val R(uint32_t r) { return {{}, Constant{kRegister, r}}; }
inline Val B(bool v) { return {{}, Constant{kBool, v ? 1u : 0u}}; }
inline Val Zero() { return {{}, Constant{kFloat, 0}}; }

// New script code: pushes, plain ops, jumps to labels, function definitions.
struct Asm {
  struct Item {
    uint8_t op = 0;
    std::vector<Val> push;  // kPush
    std::string label;      // kLabel: its name; kJump / kIf / kDefineFunction: where to / end
  };
  std::vector<Item> items;
  Asm& Push(std::initializer_list<Val> v) {
    items.push_back({kPush, v, {}});
    return *this;
  }
  Asm& Op(std::initializer_list<uint8_t> ops) {
    for (uint8_t o : ops) {
      items.push_back({o, {}, {}});
    }
    return *this;
  }
  Asm& If(std::string label) {
    items.push_back({kIf, {}, std::move(label)});
    return *this;
  }
  Asm& Jump(std::string label) {
    items.push_back({kJump, {}, std::move(label)});
    return *this;
  }
  Asm& Label(std::string label) {
    items.push_back({kLabel, {}, std::move(label)});
    return *this;
  }
  // `function name() {` ... Label(end): the body is what comes between.
  Asm& Function(std::string name, std::string end, const std::vector<std::string>& parameters = {}) {
    Item item{kDefineFunction, {S(name)}, std::move(end)};
    for (const std::string& p : parameters) {
      item.push.push_back(S(p));
    }
    items.push_back(std::move(item));
    return *this;
  }
  // ltxt(key) with its result left on the stack.
  Asm& Ltxt(std::string_view key) {
    return Push({S(key), I(1), S("ltxt")}).Op({kCallFunction});
  }
};

// Compiles `source`: function declarations, var, assignments, if / else, while, return, calls,
// new, literals (numbers, 'text', true, false, undefined, this, [..], {..}, function expressions)
// and the operators || && == != < > <= >= + - * / % ! -. No types, no `for`, no `++`.
// Nothing if it has a mistake; `error` then says where.
std::optional<Asm> CompileScript(std::string_view source, std::string* error);

}  // namespace fs3
