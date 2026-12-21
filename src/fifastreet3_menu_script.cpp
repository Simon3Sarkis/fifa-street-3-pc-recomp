// fifastreet3 - PC SETTINGS in the game's menus: a small editor for EA Apt movies.
//
// A movie is two blocks: the movie data (timeline, script code, arrays) and its constants (a
// table of type + value, then the strings). Script instructions are one byte, then their operands
// aligned to 4. The edit: read the main script into a list, drop its debug traces (they only
// print to EA's console; that frees the room), insert the new code, write it back over the old.
// Every size stays as it was. If anything isn't as expected the game's own data is kept.

#include "fifastreet3_menu_script.h"

#include <algorithm>
#include <cmath>
#include <cstring>
#include <functional>
#include <initializer_list>
#include <list>
#include <map>
#include <optional>
#include <string>

#include "fifastreet3_button_art.h"

namespace fs3 {

// The source line of the check that stopped the last failed patch (for the log).
int g_menu_fail_line = 0;

namespace {

bool Fail(int line) {
  if (!g_menu_fail_line) {
    g_menu_fail_line = line;
  }
  return false;
}

uint32_t BE32(const uint8_t* p) {
  return (uint32_t(p[0]) << 24) | (uint32_t(p[1]) << 16) | (uint32_t(p[2]) << 8) | p[3];
}
void PutBE32(uint8_t* p, uint32_t v) {
  p[0] = uint8_t(v >> 24), p[1] = uint8_t(v >> 16), p[2] = uint8_t(v >> 8), p[3] = uint8_t(v);
}

enum Op : uint8_t {
  kEnd = 0x00,
  kNot = 0x12,
  kPop = 0x17,
  kGetVariable = 0x1C,
  kSetVariable = 0x1D,
  kTrace = 0x26,
  kDefineLocal = 0x3C,
  kCallFunction = 0x3D,
  kNewObject = 0x40,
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
Val S(std::string_view text) { return {std::string(text), std::nullopt}; }
Val I(int32_t v) { return {{}, Constant{kInteger, uint32_t(v)}}; }
Val R(uint32_t r) { return {{}, Constant{kRegister, r}}; }
Val B(bool v) { return {{}, Constant{kBool, v ? 1u : 0u}}; }
Val Zero() { return {{}, Constant{kFloat, 0}}; }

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
  Asm& Function(std::string name, std::string end) {
    items.push_back({kDefineFunction, {S(name)}, std::move(end)});
    return *this;
  }
  // ltxt(key) with its result left on the stack.
  Asm& Ltxt(std::string_view key) {
    return Push({S(key), I(1), S("ltxt")}).Op({kCallFunction});
  }
};

struct Instruction {
  uint8_t op = 0;
  std::vector<uint8_t> operands;             // aligned ones, as they are in the file
  std::vector<uint32_t> ids;                 // kPush: constants (table indices)
  uint32_t array = 0;                        // kPush: where the ids are in the file (0 = new)
  std::list<Instruction>::iterator target;   // kJump, kIf: where to; functions: what follows
  uint32_t at = 0;                           // offset in the movie data
};
using Code = std::list<Instruction>;

class Movie {
 public:
  explicit Movie(std::vector<uint8_t> data) : file_(std::move(data)) {}

  bool Open() {
    if (file_.size() < 64 || std::memcmp(file_.data(), "BIGF", 4) || BE32(&file_[8]) < 2) {
      return Fail(__LINE__);
    }
    // The first two entries are always the movie data and its constants.
    size_t p = 16;
    for (int i = 0; i < 2; ++i) {
      const uint32_t offset = BE32(&file_[p]), size = BE32(&file_[p + 4]);
      if (offset > file_.size() || size > file_.size() - offset || size < 64) {
        return Fail(__LINE__);
      }
      (i ? constants_ : data_) = std::span(file_).subspan(offset, size);
      p += 8;
      while (p < file_.size() - 16 && file_[p]) {
        ++p;
      }
      ++p;
    }
    if (std::memcmp(data_.data(), "Apt Data", 8) ||
        std::memcmp(constants_.data(), "Apt constant file", 17)) {
      return Fail(__LINE__);
    }
    root_ = BE32(&constants_[20]);
    table_count_ = BE32(&constants_[24]);
    table_ = BE32(&constants_[28]);
    return root_ + 64 <= data_.size() && table_ + size_t(table_count_) * 8 <= constants_.size() &&
           ReadScript();
  }

  std::vector<uint8_t>& file() { return file_; }

  // Makes sub-entry `index` (0 movie data, 1 constants) `extra` bytes larger at its end; the
  // entries after it move. Offsets inside both are relative to their own start, so they stay.
  bool GrowEntry(int index, uint32_t extra) {
    extra = (extra + 127) & ~127u;
    const uint32_t count = BE32(&file_[8]);
    std::vector<uint32_t> fields;  // where each entry's offset is in the header
    size_t p = 16;
    for (uint32_t i = 0; i < count; ++i) {
      fields.push_back(uint32_t(p));
      p += 8;
      while (p < file_.size() && file_[p]) {
        ++p;
      }
      ++p;
    }
    const uint32_t offset = BE32(&file_[fields[index]]), size = BE32(&file_[fields[index] + 4]);
    const uint32_t end = offset + size;
    const uint32_t data_offset = uint32_t(data_.data() - file_.data());
    const uint32_t constants_offset = uint32_t(constants_.data() - file_.data());
    file_.insert(file_.begin() + end, extra, 0);
    PutBE32(&file_[fields[index] + 4], size + extra);
    for (uint32_t f : fields) {
      if (BE32(&file_[f]) > offset) {
        PutBE32(&file_[f], BE32(&file_[f]) + extra);
      }
    }
    const uint32_t total = uint32_t(file_.size());
    file_[4] = uint8_t(total), file_[5] = uint8_t(total >> 8), file_[6] = uint8_t(total >> 16),
    file_[7] = uint8_t(total >> 24);
    const uint32_t data_size = uint32_t(data_.size()) + (index == 0 ? extra : 0);
    const uint32_t constants_size = uint32_t(constants_.size()) + (index == 1 ? extra : 0);
    data_ = std::span(file_).subspan(data_offset, data_size);
    constants_ = std::span(file_).subspan(constants_offset + (index == 0 ? extra : 0),
                                          constants_size);
    if (index == 0) {
      free_.emplace_back(Align(size), size + extra);
    } else {
      string_room_.emplace_back(Align(size), size + extra);
    }
    return true;
  }
  Code& code() { return code_; }

  // Removes the traces with the code that makes their text (constants, variables, joins: nothing
  // that does anything else).
  void DropTraces() {
    for (auto it = code_.begin(); it != code_.end();) {
      const auto after = std::next(it);
      if (it->op != kTrace) {
        it = after;
        continue;
      }
      auto first = it;
      for (int wanted = 1; wanted > 0 && first != code_.begin();) {
        --first;
        if (first->op == kPush) {
          wanted -= int(first->ids.size());
        } else if (first->op == kAdd || first->op == kGetMember) {
          ++wanted;
        } else if (first->op != kGetVariable) {
          wanted = -1;
        }
        if (wanted < 0) {
          first = it;
          break;
        }
      }
      // (Nothing jumps into the middle of such a run; its start may be a target.)
      if (first != it) {
        for (auto i = first; i != after; ++i) {
          for (Instruction& other : code_) {
            if (other.target == i) {
              other.target = after;
            }
          }
          for (uint32_t id : i->ids) {
            if (const auto c = At(id); c.type == kPoolString && c.value < pool_.size()) {
              traced_.push_back(c.value);
            }
            free_ids_.push_back(id);
          }
          if (i->array) {
            free_.emplace_back(i->array, i->array + uint32_t(i->ids.size()) * 4);
          }
        }
        code_.erase(first, after);
      }
      it = after;
    }
  }

  // The pool string `text` for new code; if the movie doesn't have it, it takes the place of a
  // dropped trace's text.
  std::optional<Constant> Text(std::string_view text) {
    for (uint32_t i = 0; i < pool_.size(); ++i) {
      if (PoolText(i) == text) {
        return Constant{kPoolString, i};
      }
    }
    for (auto it = traced_.begin(); it != traced_.end(); ++it) {
      const uint32_t index = *it;
      const size_t room = PoolText(index).size();
      if (room < text.size() || Used(index)) {
        continue;
      }
      uint8_t* at = &constants_[At(pool_[index]).value];
      std::memset(at, 0, room);
      std::memcpy(at, text.data(), text.size());
      traced_.erase(it);
      return Constant{kPoolString, index};
    }
    // A new string in the room GrowEntry(1) made, and a new pool entry for it.
    for (auto& room : string_room_) {
      if (room.first + text.size() + 1 > room.second || free_ids_.empty()) {
        continue;
      }
      const uint32_t at = room.first;
      std::memcpy(&constants_[at], text.data(), text.size());
      constants_[at + text.size()] = 0;
      room.first += uint32_t(text.size()) + 1;
      const uint32_t id = free_ids_.back();
      free_ids_.pop_back();
      Set(id, {kString, at});
      pool_.push_back(id);
      pool_changed_ = true;
      return Constant{kPoolString, uint32_t(pool_.size() - 1)};
    }
    return std::nullopt;
  }

  // Each constant once: the script's pushes share one table entry per value, which frees the
  // others for new code. (Only entries of this script's pushes; other code keeps its own.)
  void ShareConstants() {
    std::map<Constant, uint32_t> first;
    for (Instruction& i : code_) {
      for (uint32_t& id : i.ids) {
        const auto [it, added] = first.emplace(At(id), id);
        if (!added && it->second != id) {
          free_ids_.push_back(id);
          id = it->second;
        }
      }
    }
    shared_ = std::move(first);
  }
  // The table entry for `c`: a shared one, else a free one.
  std::optional<uint32_t> Id(Constant c) {
    if (const auto it = shared_.find(c); it != shared_.end()) {
      return it->second;
    }
    if (free_ids_.empty()) {
      return std::nullopt;
    }
    const uint32_t id = free_ids_.back();
    free_ids_.pop_back();
    Set(id, c);
    shared_[c] = id;
    return id;
  }

  // Puts `code` before `where`; returns its first instruction (`where` if it has none), or
  // nothing if a string or constant didn't fit.
  // `labels` may name places in the existing code.
  std::optional<Code::iterator> Emit(Code::iterator where, const Asm& code,
                                     std::map<std::string, Code::iterator> labels = {}) {
    std::vector<std::pair<Code::iterator, std::string>> jumps;
    std::vector<std::string> pending;  // labels waiting for the next instruction
    std::optional<Code::iterator> first;
    for (const Asm::Item& item : code.items) {
      if (item.op == kLabel) {
        pending.push_back(item.label);
        continue;
      }
      Instruction i;
      i.op = item.op;
      i.target = code_.end();
      if (item.op == kPush) {
        i.operands.resize(8);
        for (const Val& v : item.push) {
          std::optional<Constant> c = v.constant;
          if (!c) {
            c = Text(v.text);
          }
          const auto id = c ? Id(*c) : std::nullopt;
          if (!id) {
            return Fail(__LINE__), std::nullopt;
          }
          i.ids.push_back(*id);
        }
      } else if (item.op == kJump || item.op == kIf) {
        i.operands.resize(4);
      } else if (item.op == kDefineFunction) {
        // A copy of one of the script's own definitions, with a new name and no parameters.
        const auto model = std::find_if(code_.begin(), code_.end(), [](const Instruction& d) {
          return d.op == kDefineFunction;
        });
        const std::string& name = item.push[0].text;
        const uint32_t text = Allocate(uint32_t(name.size()) + 1);
        if (model == code_.end() || !text) {
          return Fail(__LINE__), std::nullopt;
        }
        std::memcpy(&data_[text], name.c_str(), name.size() + 1);
        i.operands = model->operands;
        PutBE32(&i.operands[0], text);
        PutBE32(&i.operands[4], 0);
      }
      const auto it = code_.insert(where, std::move(i));
      if (!first) {
        first = it;
      }
      for (auto& name : pending) {
        labels[name] = it;
      }
      pending.clear();
      if (item.op == kJump || item.op == kIf || item.op == kDefineFunction) {
        jumps.emplace_back(it, item.label);
      }
    }
    for (auto& name : pending) {
      labels[name] = where;
    }
    for (auto& [it, name] : jumps) {
      const auto found = labels.find(name);
      if (found == labels.end()) {
        return std::nullopt;
      }
      it->target = found->second;
    }
    return first.value_or(where);
  }

  // Puts `code` in place of [first, last); jumps into the old code go to the new.
  bool Replace(Code::iterator first, Code::iterator last, const Asm& code) {
    const auto begin = Emit(last, code);  // a label at its end means what follows
    if (!begin) {
      return Fail(__LINE__);
    }
    last = *begin;  // the old code ends where the new starts
    for (auto i = first; i != last; ++i) {
      for (Instruction& other : code_) {
        if (other.target == i) {
          other.target = *begin;
        }
      }
      if (i->array) {
        Free(i->array, uint32_t(i->ids.size()) * 4);
      }
    }
    code_.erase(first, last);
    return true;
  }

  // Whether the Push has the pool string `text`; where.
  std::optional<size_t> Has(const Instruction& push, std::string_view text) const {
    for (size_t i = 0; push.op == kPush && i < push.ids.size(); ++i) {
      const Constant c = At(push.ids[i]);
      if (c.type == kPoolString && c.value < pool_.size() && PoolText(c.value) == text) {
        return i;
      }
    }
    return std::nullopt;
  }
  Constant At(uint32_t id) const {
    const uint8_t* p = &constants_[table_ + size_t(id) * 8];
    return {BE32(p), BE32(p + 4)};
  }
  void Set(uint32_t id, Constant c) {
    PutBE32(&constants_[table_ + size_t(id) * 8], c.type);
    PutBE32(&constants_[table_ + size_t(id) * 8 + 4], c.value);
  }

  // The body of the function `name`: its first instruction and the one after it.
  std::optional<std::pair<Code::iterator, Code::iterator>> Function(std::string_view name) {
    for (auto it = code_.begin(); it != code_.end(); ++it) {
      if ((it->op == kDefineFunction2 || it->op == kDefineFunction) &&
          DataText(BE32(it->operands.data())) == name) {
        return std::pair{std::next(it), it->target};
      }
    }
    return Fail(__LINE__), std::nullopt;
  }

  // Writes the script back. What is left of its old room goes to Allocate.
  bool WriteScript() {
    const auto layout = [&](uint32_t start) {
      uint32_t at = start;
      for (Instruction& i : code_) {
        i.at = at;
        at += 1;
        if (!i.operands.empty()) {
          at = Align(at) + uint32_t(i.operands.size());
        }
      }
      return at;
    };
    uint32_t at = layout(code_begin_);
    if (at > code_end_) {
      // Longer than before: the script moves to a free piece (GrowEntry(0)), its old room is free.
      const uint32_t size = at - code_begin_ + 4;
      std::memset(&data_[code_begin_], 0, code_end_ - code_begin_);
      free_.emplace_back(code_begin_, code_end_);
      const uint32_t moved = Allocate(size);
      if (!moved || !action_item_) {
        return Fail(__LINE__);
      }
      code_begin_ = moved;
      code_end_ = moved + size;
      PutBE32(&data_[action_item_ + 4], moved);
      at = layout(code_begin_);
    }
    free_.emplace_back(Align(at), code_end_);
    if (pool_changed_) {
      const auto pool = std::find_if(code_.begin(), code_.end(),
                                     [](const Instruction& i) { return i.op == kConstantPool; });
      const uint32_t list = Allocate(uint32_t(pool_.size()) * 4);
      if (pool == code_.end() || !list) {
        return Fail(__LINE__);
      }
      Free(BE32(&pool->operands[4]), BE32(&pool->operands[0]) * 4);
      for (size_t k = 0; k < pool_.size(); ++k) {
        PutBE32(&data_[list + k * 4], pool_[k]);
      }
      PutBE32(&pool->operands[0], uint32_t(pool_.size()));
      PutBE32(&pool->operands[4], list);
    }
    for (Instruction& i : code_) {
      if (i.op == kPush) {
        if (!i.array && !(i.array = Allocate(uint32_t(i.ids.size()) * 4))) {
          return Fail(__LINE__);
        }
        PutBE32(&i.operands[0], uint32_t(i.ids.size()));
        PutBE32(&i.operands[4], i.array);
      }
    }
    std::memset(&data_[code_begin_], 0, code_end_ - code_begin_);
    for (Instruction& i : code_) {
      data_[i.at] = i.op;
      const uint32_t operands = Align(i.at + 1), end = operands + uint32_t(i.operands.size());
      if (i.op == kJump || i.op == kIf) {
        PutBE32(&i.operands[0], i.target->at - end);
      } else if (i.op == kDefineFunction2) {
        PutBE32(&i.operands[16], i.target->at - end);
      } else if (i.op == kDefineFunction) {
        PutBE32(&i.operands[12], i.target->at - end);
      } else if (i.op == kPush) {
        for (size_t k = 0; k < i.ids.size(); ++k) {
          PutBE32(&data_[i.array + k * 4], i.ids[k]);
        }
      }
      if (!i.operands.empty()) {
        std::memcpy(&data_[operands], i.operands.data(), i.operands.size());
      }
    }
    return true;
  }
  void Free(uint32_t begin, uint32_t size) { free_.emplace_back(begin, begin + size); }
  // The smallest free piece that `size` fits in; 0 if there is none.
  uint32_t Allocate(uint32_t size) {
    std::pair<uint32_t, uint32_t>* best = nullptr;
    for (auto& piece : free_) {
      if (piece.first + size <= piece.second &&
          (!best || piece.second - piece.first < best->second - best->first)) {
        best = &piece;
      }
    }
    if (!best) {
      return 0;
    }
    const uint32_t at = best->first;
    best->first = std::min(Align(at + size), best->second);
    return at;
  }

  // Gives every constant slot of the movie's code (Push and ConstantPool lists) its own table
  // entry, numbered 0, 1, 2... in the order the game walks the code. The game relies on that:
  // loading a movie replaces each slot's id with the value itself, and unloading writes the ids
  // back by counting along the same walk. Shared or reordered ids would come back pointing at
  // other constants the next time the menu opens. The last step of every change.
  bool Renumber() {
    std::vector<uint32_t> slots;  // where each slot is, in walk order
    if (!WalkCode([&](uint32_t list, uint32_t count) {
          for (uint32_t i = 0; i < count; ++i) {
            slots.push_back(list + i * 4);
          }
        })) {
      return Fail(__LINE__);
    }
    std::vector<Constant> table;
    table.reserve(slots.size());
    for (uint32_t slot : slots) {
      const uint32_t id = BE32(&data_[slot]);
      if (id >= table_count_) {
        return Fail(__LINE__);
      }
      table.push_back(At(id));
    }
    if (table.size() > table_count_) {
      // A longer table goes to new room at the end of the constants; the old one is cleared
      // (the packed size is fixed, zeros cost next to nothing).
      const uint32_t at = (uint32_t(constants_.size()) + 7) & ~7u;
      if (!GrowEntry(1, uint32_t(table.size()) * 8 + 8)) {
        return Fail(__LINE__);
      }
      std::memset(&constants_[table_], 0, size_t(table_count_) * 8);
      table_ = at;
    }
    table_count_ = uint32_t(table.size());
    for (uint32_t i = 0; i < table_count_; ++i) {
      PutBE32(&data_[slots[i]], i);
      Set(i, table[i]);
    }
    PutBE32(&constants_[24], table_count_);
    PutBE32(&constants_[28], table_);
    for (const auto& [begin, end] : free_) {  // nothing uses these bytes any more
      if (begin < end && end <= data_.size()) {
        std::memset(&data_[begin], 0, end - begin);
      }
    }
    return true;
  }

  std::span<uint8_t> data() { return data_; }
  uint32_t root() const { return root_; }
  std::string_view DataText(uint32_t at) const {
    return at && at < data_.size()
               ? std::string_view(reinterpret_cast<const char*>(&data_[at]),
                                  strnlen(reinterpret_cast<const char*>(&data_[at]),
                                          data_.size() - at))
               : std::string_view();
  }

 private:
  // Calls `list(where, count)` for each constant list (Push, ConstantPool) of the movie, in the
  // game's order: the root timeline's frames, then each sprite's, each frame's actions in their
  // order, each action's code from start to end (functions are inline).
  bool WalkCode(const std::function<void(uint32_t, uint32_t)>& list) const {
    const auto code = [&](auto&& self, uint32_t p, uint32_t end) -> bool {
      while (end ? p < end : true) {
        if (p >= data_.size()) {
          return false;
        }
        const uint8_t op = data_[p++];
        if (op < 0x80) {
          if (op == 0 && !end) {
            return true;
          }
          continue;
        }
        switch (op) {
          case 0x88:  // ConstantPool
          case 0x96:  // Push
            p = Align(p);
            if (p + 8 > data_.size()) {
              return false;
            }
            list(BE32(&data_[p + 4]), BE32(&data_[p]));
            p += 8;
            break;
          case 0x8E:  // DefineFunction2: its body follows
          case 0x9B: {  // DefineFunction
            p = Align(p);
            const uint32_t size = op == 0x8E ? 28 : 24, body = p + size;
            if (body > data_.size()) {
              return false;
            }
            const uint32_t length = BE32(&data_[p + (op == 0x8E ? 16 : 12)]);
            if (!self(self, body, body + length)) {
              return false;
            }
            p = body + length;
            break;
          }
          case 0x81: case 0x87: case 0x8B: case 0x8C: case 0x99: case 0x9D: case 0x9F:
          case 0xA1: case 0xA4: case 0xA5: case 0xA6: case 0xA7: case 0xB4:
            p = Align(p) + 4;
            break;
          case 0x83:
            p = Align(p) + 8;
            break;
          case 0xA2: case 0xAE: case 0xAF: case 0xB0: case 0xB1: case 0xB2: case 0xB3:
          case 0xB5: case 0xB9:
            p += 1;
            break;
          case 0xA3: case 0xB6:
            p += 2;
            break;
          default:
            return false;  // not in these movies
        }
      }
      return p == end;
    };
    const auto frames = [&](uint32_t count, uint32_t at) -> bool {
      for (uint32_t i = 0; i < count; ++i) {
        if (at + i * 8 + 8 > data_.size()) {
          return false;
        }
        const uint32_t items = BE32(&data_[at + i * 8]), item_list = BE32(&data_[at + i * 8 + 4]);
        for (uint32_t j = 0; j < items; ++j) {
          if (item_list + j * 4 + 4 > data_.size()) {
            return false;
          }
          const uint32_t item = BE32(&data_[item_list + j * 4]);
          if (item + 12 > data_.size()) {
            return false;
          }
          const uint32_t type = BE32(&data_[item]);
          if ((type == 1 || type == 8) &&  // Action, InitAction
              !code(code, BE32(&data_[item + (type == 1 ? 4 : 8)]), 0)) {
            return false;
          }
        }
      }
      return true;
    };
    if (root_ + 64 > data_.size() || !frames(BE32(&data_[root_ + 16]), BE32(&data_[root_ + 20]))) {
      return false;
    }
    const uint32_t characters = BE32(&data_[root_ + 28]), table = BE32(&data_[root_ + 32]);
    for (uint32_t i = 0; i < characters; ++i) {
      if (table + i * 4 + 4 > data_.size()) {
        return false;
      }
      const uint32_t c = BE32(&data_[table + i * 4]);
      if (!c || c == root_) {
        continue;
      }
      if (c + 24 > data_.size()) {
        return false;
      }
      if (BE32(&data_[c]) == 5 && !frames(BE32(&data_[c + 16]), BE32(&data_[c + 20]))) {
        return false;  // a sprite
      }
    }
    return true;
  }

  static uint32_t Align(uint32_t v) { return (v + 3) & ~3u; }

  std::string_view PoolText(uint32_t index) const {
    const Constant c = At(pool_[index]);
    if (c.type != kString || c.value >= constants_.size()) {
      return {};
    }
    const char* text = reinterpret_cast<const char*>(&constants_[c.value]);
    return {text, strnlen(text, constants_.size() - c.value)};
  }
  bool Used(uint32_t index) const {
    for (const Instruction& i : code_) {
      for (uint32_t id : i.ids) {
        if (At(id) == Constant{kPoolString, index}) {
          return true;
        }
      }
    }
    return false;
  }

  // The script of the first frame (all the functions are in it).
  bool ReadScript() {
    const uint32_t frames = BE32(&data_[root_ + 20]);
    if (BE32(&data_[root_]) != 9 || BE32(&data_[root_ + 4]) != 0x09876543 ||
        frames + 8 > data_.size()) {
      return Fail(__LINE__);
    }
    const uint32_t count = BE32(&data_[frames]), items = BE32(&data_[frames + 4]);
    if (items + size_t(count) * 4 > data_.size()) {
      return Fail(__LINE__);
    }
    for (uint32_t i = 0; i < count && !code_begin_; ++i) {
      const uint32_t item = BE32(&data_[items + i * 4]);
      if (item + 8 <= data_.size() && BE32(&data_[item]) == 1) {
        code_begin_ = BE32(&data_[item + 4]);
        action_item_ = item;
      }
    }
    if (!code_begin_) {
      return Fail(__LINE__);
    }
    std::map<uint32_t, Code::iterator> at;
    std::vector<std::pair<Code::iterator, uint32_t>> targets;
    uint32_t p = code_begin_;
    for (bool end = false; !end;) {
      if (p + 40 > data_.size()) {
        return Fail(__LINE__);
      }
      Instruction i;
      i.at = p;
      i.op = data_[p++];
      uint32_t size = 0;
      switch (i.op) {
        case kGotoFrame:
        case kSetRegister:
        case kJump:
        case kIf:
          size = 4;
          break;
        case kConstantPool:
        case kPush:
          size = 8;
          break;
        case kDefineFunction:
          size = 24;
          break;
        case kDefineFunction2:
          size = 28;
          break;
        default:
          if (i.op >= 0x77) {
            return false;  // not in these movies
          }
      }
      if (size) {
        p = Align(p);
        i.operands.assign(&data_[p], &data_[p] + size);
        p += size;
      }
      // The script ends at the first End that no function or jump goes past.
      const uint8_t* o = i.operands.data();
      uint32_t target = 0;
      if (i.op == kJump || i.op == kIf) {
        target = p + BE32(o);
      } else if (i.op == kDefineFunction2) {
        target = p + BE32(o + 16);
      } else if (i.op == kDefineFunction) {
        target = p + BE32(o + 12);
      } else if (i.op == kPush || i.op == kConstantPool) {
        const uint32_t n = BE32(o), ids = BE32(o + 4);
        if (ids > data_.size() || n > (data_.size() - ids) / 4) {
          return Fail(__LINE__);
        }
        std::vector<uint32_t> list(n);
        for (uint32_t k = 0; k < n; ++k) {
          list[k] = BE32(&data_[ids + k * 4]);
          if (list[k] >= table_count_) {
            return Fail(__LINE__);
          }
        }
        if (i.op == kConstantPool) {
          if (!pool_.empty()) {
            return false;  // one pool for the whole script
          }
          pool_ = std::move(list);
        } else {
          i.array = ids;
          i.ids = std::move(list);
        }
      }
      i.target = code_.end();
      furthest_ = std::max(furthest_, target);
      end = i.op == kEnd && i.at >= furthest_;
      const auto it = code_.insert(code_.end(), std::move(i));
      at[it->at] = it;
      if (target) {
        targets.emplace_back(it, target);
      }
    }
    code_end_ = p;
    for (auto& [it, target] : targets) {
      const auto found = at.find(target);
      if (found == at.end()) {
        return Fail(__LINE__);
      }
      it->target = found->second;
    }
    return !pool_.empty();
  }

  std::vector<uint8_t> file_;
  std::span<uint8_t> data_, constants_;
  uint32_t root_ = 0, table_ = 0, table_count_ = 0;
  uint32_t code_begin_ = 0, code_end_ = 0, furthest_ = 0, action_item_ = 0;
  bool pool_changed_ = false;
  std::map<Constant, uint32_t> shared_;  // ShareConstants: the table entry of each value
  Code code_;
  std::vector<uint32_t> pool_, traced_, free_ids_;
  std::vector<std::pair<uint32_t, uint32_t>> free_;  // unused bytes of the movie data
  std::vector<std::pair<uint32_t, uint32_t>> string_room_;  // unused bytes of the constants
};

// Whether `i` is a Push of exactly these values.
bool IsPush(const Movie& m, const Instruction& i, std::initializer_list<Val> values) {
  if (i.op != kPush || i.ids.size() != values.size()) {
    return false;
  }
  size_t k = 0;
  for (const Val& v : values) {
    const Constant c = m.At(i.ids[k]);
    if (v.constant ? c != *v.constant : !m.Has(i, v.text) || *m.Has(i, v.text) != k) {
      return false;
    }
    ++k;
  }
  return true;
}

// The first instruction in [from, to) that starts the sequence `ops` (kPush entries match any
// push; use IsPush to check its values).
Code::iterator Seek(Code::iterator from, Code::iterator to, std::initializer_list<uint8_t> ops) {
  for (auto it = from; it != to; ++it) {
    auto j = it;
    bool match = true;
    for (uint8_t op : ops) {
      if (j == to || j->op != op) {
        match = false;
        break;
      }
      ++j;
    }
    if (match) {
      return it;
    }
  }
  return to;
}

// EXIT GAME's two functions: exitGameAsk shows the game's Yes / No popup (as the pause menu's
// QUIT does: _global.gStdPopup.showByObj), its Yes calls exitGameYes, which asks the port to close
// the program (ltxt(kExitGameNowKey)). `confirm` is the popup's text key.
Asm ExitGameFunctions(std::string_view confirm) {
  Asm a;
  a.Function("exitGameYes", "yes_end").Ltxt(kExitGameNowKey).Op({kPop}).Label("yes_end");
  a.Function("exitGameAsk", "ask_end");
  a.Push({S("message"), S(confirm), S("nButtons"), I(2), S("defaultBtn"), I(1)});
  a.Push({S("btnLabel0"), S("Yes"), S("btnLabel1"), S("No"), S("callbackFunction0"),
          S("exitGameYes")});
  a.Op({kGetVariable}).Push({I(6)}).Op({kInitObject});
  a.Push({I(1), S("_global")}).Op({kGetVariable}).Push({S("gStdPopup")}).Op({kGetMember});
  a.Push({S("showByObj")}).Op({kCallMethod, kPop}).Label("ask_end");
  return a;
}

// Main menu: one more row after MY FIFA STREET. A row is an object in mainMenuData.arrData; the
// menu calls row.callback(row.param) when it is chosen, then opens row.screenID. PC SETTINGS
// opens the GAME SETTINGS screen, after ltxt(kPcSettingsModeKey) asked for its PC version. Then
// EXIT GAME: no screen, its callback shows the popup (as the ladder row's retire question does).
bool PatchMainMenu(Movie& m) {
  auto row = m.code().begin();
  while (row != m.code().end() && !m.Has(*row, "SetupEASportsExtras")) {
    ++row;
  }
  while (row != m.code().end() && row->op != kInitObject) {
    ++row;
  }
  if (row == m.code().end() || (++row)->op != kSetMember) {
    return Fail(__LINE__);
  }
  ++row;
  Asm a;
  a.Push({S("mainMenuData")}).Op({kGetVariable}).Push({S("arrData")}).Op({kGetMember});
  a.Push({I(7), S("name"), S(kPcSettingsKey), S("screenID"), S("_global")}).Op({kGetVariable});
  a.Push({S("SCREEN")}).Op({kGetMember}).Push({S("EXTRAS")}).Op({kGetMember});
  a.Push({S("GAME_SETTINGS")}).Op({kGetMember});
  a.Push({S("helpText")}).Ltxt(kPcSettingsHelpKey);
  a.Push({S("callback"), S("ltxt")}).Op({kGetVariable});
  a.Push({S("param"), S(kPcSettingsModeKey), I(5)}).Op({kInitObject, kSetMember});
  // The functions first: this runs once, as the menu's data is set up.
  Asm exit = ExitGameFunctions(kExitGameConfirmKey);
  exit.Push({S("mainMenuData")}).Op({kGetVariable}).Push({S("arrData")}).Op({kGetMember});
  exit.Push({I(8), S("name"), S(kExitGameKey), S("helpText")}).Ltxt(kExitGameHelpKey);
  exit.Push({S("callback"), S("exitGameAsk")}).Op({kGetVariable});
  exit.Push({I(3)}).Op({kInitObject, kSetMember});
  return m.Emit(row, a).has_value() && m.Emit(row, exit).has_value() && m.WriteScript();
}

// Pause menu: button.setOnInput(key, function, parameter, sound). Seven placed buttons, btn0
// (RESUME MATCH) to btn6 (QUIT). QUIT becomes btn7 and stays where it is, PC SETTINGS is the new
// btn6, the others move up one line, and EXIT GAME is a new btn8 one line below QUIT. PC SETTINGS
// calls a new function: ask for the PC version of GAME SETTINGS, then open it as the GAME
// SETTINGS button does. EXIT GAME asks as QUIT does (ExitGameFunctions).
bool PatchPauseMenu(Movie& m) {
  const auto body = m.Function("initButtons");
  if (!body || m.code().back().op != kEnd) {
    return Fail(__LINE__);
  }
  const auto seven = m.Id(Constant{kInteger, 7});
  const auto nine = m.Id(Constant{kInteger, 9});
  const auto last = m.Text("btn7");
  const auto last_id = last ? m.Id(*last) : std::nullopt;
  if (!seven || !nine || !last_id) {
    return Fail(__LINE__);
  }
  int counts = 0, renamed = 0;
  auto quit = m.code().end();
  for (auto it = body->first; it != body->second; ++it) {
    if (it->op != kPush) {
      continue;
    }
    if (it->ids.size() == 2 && m.At(it->ids[0]).type == kRegister && it->ids[1] == *seven) {
      it->ids[1] = *nine;  // the loop over the buttons
      ++counts;
    }
    if (m.Has(*it, "Quit")) {
      quit = it;
    }
    if (const auto i = m.Has(*it, "btn6")) {
      it->ids[*i] = *last_id;
      ++renamed;
    }
  }
  if (counts != 1 || renamed != 2 || quit == m.code().end()) {
    return Fail(__LINE__);
  }
  // changeSettings with the request first. The screen change has to be the last thing the
  // button's function does (it unloads this movie): no call of changeSettings from a wrapper.
  Asm open;
  open.Function("openPcSettings", "end").Ltxt(kPcSettingsModeKey).Op({kPop});
  open.Push({S("FESFX_SELECT"), I(1), S("_global")}).Op({kGetVariable});
  open.Push({S("FS3_Audio")}).Op({kGetMember}).Push({S("PlaySound")}).Op({kCallMethod, kPop});
  open.Push({B(true), S("_global")}).Op({kGetVariable}).Push({S("SCREEN")}).Op({kGetMember});
  open.Push({S("PLAYNOW")}).Op({kGetMember}).Push({S("GAME_SETTINGS")}).Op({kGetMember});
  open.Push({I(2), S("_global")}).Op({kGetVariable}).Push({S("gSM")}).Op({kGetMember});
  open.Push({S("changeMainScreen")}).Op({kCallMethod, kPop}).Label("end");
  Asm button;
  button.Push({B(true), S(kPcSettingsKey), I(2), R(1), S("btn6")}).Op({kGetMember});
  button.Push({S("setText")}).Op({kCallMethod, kPop});
  button.Push({S("openPcSettings")}).Op({kGetVariable});
  button.Push({S("INPUTCODE")}).Op({kGetVariable}).Push({S("NEXT")}).Op({kGetMember});
  button.Push({I(2), R(1), S("btn6")}).Op({kGetMember});
  button.Push({S("setOnInput")}).Op({kCallMethod, kPop});
  button.Push({B(true), S(kExitGameKey), I(2), R(1), S("btn8")}).Op({kGetMember});
  button.Push({S("setText")}).Op({kCallMethod, kPop});
  button.Push({S("exitGameAsk")}).Op({kGetVariable});
  button.Push({S("INPUTCODE")}).Op({kGetVariable}).Push({S("NEXT")}).Op({kGetMember});
  button.Push({I(2), R(1), S("btn8")}).Op({kGetMember});
  button.Push({S("setOnInput")}).Op({kCallMethod, kPop});
  // One piece: a function's end label at the end of the script would take in code emitted there
  // later.
  const Asm exit = ExitGameFunctions(kExitGameConfirmMatchKey);
  open.items.insert(open.items.end(), exit.items.begin(), exit.items.end());
  if (!m.Emit(std::prev(m.code().end()), open) || !m.Emit(quit, button) || !m.WriteScript()) {
    return Fail(__LINE__);
  }

  // The timeline: move the buttons, add the eighth (QUIT's old place) and the ninth below it.
  auto data = m.data();
  const uint32_t frame = BE32(&data[m.root() + 20]);
  const uint32_t count = BE32(&data[frame]), items = BE32(&data[frame + 4]);
  constexpr uint32_t kPlaceSize = 64, kName = 52, kY = 36, kDepth = 8, kFreeDepth = 42;
  constexpr uint32_t kFreeDepth2 = 43;
  const auto y = [&](uint32_t item) {
    const uint32_t bits = BE32(&data[item + kY]);
    float v;
    std::memcpy(&v, &bits, 4);
    return v;
  };
  uint32_t buttons[7] = {};
  for (uint32_t i = 0; i < count; ++i) {
    const uint32_t item = BE32(&data[items + i * 4]);
    if (item + kPlaceSize > data.size() || BE32(&data[item]) != 3) {
      continue;
    }
    const std::string_view text = m.DataText(BE32(&data[item + kName]));
    if (text.size() == 4 && text.starts_with("btn") && text[3] >= '0' && text[3] <= '6') {
      buttons[text[3] - '0'] = item;
    }
    if (BE32(&data[item + kDepth]) == kFreeDepth || BE32(&data[item + kDepth]) == kFreeDepth2) {
      return Fail(__LINE__);
    }
  }
  const uint32_t list = m.Allocate((count + 2) * 4);
  if (!list || !buttons[0] || !buttons[1] || !buttons[6]) {
    return Fail(__LINE__);
  }
  std::memcpy(&data[list], &data[items], size_t(count) * 4);
  m.Free(items, count * 4);  // the old list: room for the new button
  const uint32_t eighth = m.Allocate(kPlaceSize), text = m.Allocate(5);
  const uint32_t ninth = m.Allocate(kPlaceSize), text2 = m.Allocate(5);
  if (!eighth || !text || !ninth || !text2) {
    return Fail(__LINE__);
  }
  const float line = y(buttons[1]) - y(buttons[0]);
  if (line < 20.0f || line > 40.0f) {
    return Fail(__LINE__);
  }
  std::memcpy(&data[eighth], &data[buttons[6]], kPlaceSize);
  std::memcpy(&data[text], "btn7", 5);
  PutBE32(&data[eighth + kName], text);
  PutBE32(&data[eighth + kDepth], kFreeDepth);
  std::memcpy(&data[ninth], &data[buttons[6]], kPlaceSize);
  std::memcpy(&data[text2], "btn8", 5);
  PutBE32(&data[ninth + kName], text2);
  PutBE32(&data[ninth + kDepth], kFreeDepth2);
  {
    const float v = y(buttons[6]) + line;
    uint32_t bits;
    std::memcpy(&bits, &v, 4);
    PutBE32(&data[ninth + kY], bits);
  }
  for (uint32_t item : buttons) {
    if (!item) {
      return Fail(__LINE__);
    }
    const float v = y(item) - line;
    uint32_t bits;
    std::memcpy(&bits, &v, 4);
    PutBE32(&data[item + kY], bits);
  }
  PutBE32(&data[list + count * 4], eighth);
  PutBE32(&data[list + (count + 1) * 4], ninth);
  PutBE32(&data[frame], count + 2);
  PutBE32(&data[frame + 4], list);
  return true;
}

// GAME SETTINGS (30_ from the main menu, 69_ from the pause menu) with a PC version. The screen
// is data: rows of LABELS / HELPTEXT with choices TOGGLE_STRINGS / TOGGLE_VALUES, read and written
// with FS3_Profile.GetSetting / SetSetting(SETTING_ENUMS[row]), pages switched with LT / RT
// (PAGETOGGLE_LABELS), rows 0-3 choice lists (page "Gameplay") and 4-8 sliders (page "Audio").
// When ltxt(PCS_OPEN) says the PC version was asked for, that data comes from the port instead:
// any number of pages and rows, all choice lists, setting ids from 1000 (the port answers those
// in GetSetting / SetSetting), its own title, Y restores the defaults, leaving saves.
bool PatchGameSettings(Movie& m) {
  auto& code = m.code();
  if (code.back().op != kEnd) {
    return Fail(__LINE__);
  }
  // Root: after the screen's own data, the page starts and switches it now reads (as they are
  // for the game's own screen), then the PC data.
  auto start = code.begin();
  while (start != code.end() &&
         !(IsPush(m, *start, {Zero(), S("initScreen")}) && std::next(start)->op == kCallFunction)) {
    ++start;
  }
  if (start == code.end()) {
    return Fail(__LINE__);
  }
  Asm root;
  root.Push({S("PAGE_START"), S("SETTING_ENUMS")}).Op({kGetVariable});
  root.Push({S("length")}).Op({kGetMember}).Push({S("SECOND_PAGE_START")}).Op({kGetVariable});
  root.Push({Zero(), I(3)}).Op({kInitArray, kDefineLocal});
  root.Push({S("TITLE_KEY"), S("GameSettings")}).Op({kDefineLocal});
  root.Push({S("GAMEPLAY_PAGE"), Zero()}).Op({kDefineLocal});
  root.Push({S("SLIDER_PAGE"), I(1)}).Op({kDefineLocal});
  root.Push({S("PC_MODE")}).Ltxt("PCS_OPEN").Push({S("")}).Op({kEquals, kNot, kDefineLocal});
  root.Push({S("PC_MODE")}).Op({kGetVariable, kNot}).If("done");
  root.Push({S("TITLE_KEY"), S(kPcSettingsKey)}).Op({kDefineLocal});
  root.Push({S("GAMEPLAY_PAGE"), I(99)}).Op({kDefineLocal});
  root.Push({S("SLIDER_PAGE"), I(99)}).Op({kDefineLocal});
  root.Push({S("SECOND_PAGE_START"), I(9999)}).Op({kDefineLocal});
  root.Push({S("PAGETOGGLE_LABELS"), S("|"), I(1)}).Ltxt("PCS_PAGES");
  root.Push({S("split")}).Op({kCallMethod, kDefineLocal});
  root.Push({S("MAX_NUM_PAGES"), S("PAGETOGGLE_LABELS")}).Op({kGetVariable});
  root.Push({S("length")}).Op({kGetMember, kDefineLocal});
  root.Push({S("PAGE_START"), S("|"), I(1)}).Ltxt("PCS_PAGE_START");
  root.Push({S("split")}).Op({kCallMethod, kDefineLocal});
  root.Push({S("LABELS"), S("|"), I(1)}).Ltxt("PCS_LABELS");
  root.Push({S("split")}).Op({kCallMethod, kDefineLocal});
  root.Push({S("HELPTEXT"), S("|"), I(1)}).Ltxt("PCS_HELPS");
  root.Push({S("split")}).Op({kCallMethod, kDefineLocal});
  for (const char* list : {"SETTING_ENUMS", "TOGGLE_STRINGS", "TOGGLE_VALUES"}) {
    root.Push({S(list), Zero(), S("Array")}).Op({kNewObject, kDefineLocal});
  }
  root.Push({S("PCS_N")}).Ltxt("PCS_COUNT").Op({kToNumber, kDefineLocal});
  root.Push({S("PCS_I"), Zero()}).Op({kDefineLocal});
  root.Label("loop");
  root.Push({S("PCS_I")}).Op({kGetVariable}).Push({S("PCS_N")}).Op({kGetVariable, kLess, kNot});
  root.If("done");
  // SETTING_ENUMS[i] = 1000 + i
  root.Push({S("SETTING_ENUMS")}).Op({kGetVariable}).Push({S("PCS_I")}).Op({kGetVariable});
  root.Push({I(1000), S("PCS_I")}).Op({kGetVariable, kAdd, kSetMember});
  // TOGGLE_STRINGS[i] = ltxt("PCS_CHOICES" + i).split("|"); TOGGLE_VALUES[i] = the same
  root.Push({S("TOGGLE_STRINGS")}).Op({kGetVariable}).Push({S("PCS_I")}).Op({kGetVariable});
  root.Push({S("|"), I(1), S("PCS_CHOICES"), S("PCS_I")}).Op({kGetVariable, kAdd});
  root.Push({I(1), S("ltxt")}).Op({kCallFunction}).Push({S("split")});
  root.Op({kCallMethod, kSetMember});
  root.Push({S("TOGGLE_VALUES")}).Op({kGetVariable}).Push({S("PCS_I")}).Op({kGetVariable});
  root.Push({S("TOGGLE_STRINGS")}).Op({kGetVariable}).Push({S("PCS_I")});
  root.Op({kGetVariable, kGetMember, kSetMember});
  root.Push({S("PCS_I"), S("PCS_I")}).Op({kGetVariable, kIncrement, kDefineLocal});
  root.Jump("loop");
  root.Label("done");
  if (!m.Emit(start, root)) {
    return Fail(__LINE__);
  }

  // changePage: the rows of a page are PAGE_START[page] to PAGE_START[page + 1].
  const auto page = m.Function("changePage");
  if (!page) {
    return Fail(__LINE__);
  }
  // The in-game panel is shorter: six rows a page there too (m_bInGameVersion is set once the
  // screen starts).
  Asm spacing;
  spacing.Push({S("PC_MODE")}).Op({kGetVariable, kNot}).If("spaced");
  spacing.Push({S("m_bInGameVersion")}).Op({kGetVariable, kNot}).If("spaced");
  spacing.Push({S("CONTROLS_SPACING"), I(64)}).Op({kSetVariable}).Label("spaced");
  if (!m.Emit(page->first, spacing)) {
    return Fail(__LINE__);
  }
  auto first = Seek(page->first, page->second, {kPush, kGetVariable, kPush, 0x0C /* Multiply */});
  if (first == page->second || !IsPush(m, *first, {S("SECOND_PAGE_START")}) ||
      !IsPush(m, *std::next(first, 2), {R(7)})) {
    return Fail(__LINE__);
  }
  Asm from;
  from.Push({S("PAGE_START")}).Op({kGetVariable}).Push({R(7)}).Op({kGetMember, kToNumber});
  if (!m.Replace(first, std::next(first, 4), from)) {
    return Fail(__LINE__);
  }
  first = Seek(page->first, page->second, {kPush, kEquals, kIf});
  auto end = first;
  while (end != page->second && !(end->op == kSetRegister && end->operands[3] == 15)) {
    ++end;
  }
  if (first == page->second || end == page->second || !IsPush(m, *first, {R(7), Zero()})) {
    return Fail(__LINE__);
  }
  Asm to;
  to.Push({S("PAGE_START")}).Op({kGetVariable}).Push({R(7), I(1)});
  to.Op({kAdd, kGetMember, kToNumber});
  if (!m.Replace(first, end, to)) {
    return Fail(__LINE__);
  }
  // The game's Gameplay page (online, challenge and practice rules) only on its own screen.
  first = Seek(page->first, page->second, {kPush, kEquals, kNot, kIf});
  if (first == page->second || !IsPush(m, *first, {R(7), Zero()})) {
    return Fail(__LINE__);
  }
  Asm gameplay;
  gameplay.Push({R(7), S("GAMEPLAY_PAGE")}).Op({kGetVariable});
  if (!m.Replace(first, std::next(first), gameplay)) {
    return Fail(__LINE__);
  }
  // Other pages: the focus starts on their first row.
  first = Seek(page->first, page->second, {kPush, kGetVariable, kAdd, kGetMember});
  if (first == page->second || !IsPush(m, *first, {R(1), S("row"), S("SECOND_PAGE_START")})) {
    return Fail(__LINE__);
  }
  Asm focus;
  focus.Push({R(1), S("row"), R(14)});
  if (!m.Replace(first, std::next(first, 2), focus)) {
    return Fail(__LINE__);
  }

  // _onRowUpdate: sliders on the SLIDER_PAGE (the game's Audio page), lists elsewhere.
  const auto update = m.Function("_onRowUpdate");
  first = update ? Seek(update->first, update->second, {kPush, kEquals, kNot, kIf})
                 : code.end();
  if (!update || first == update->second || !IsPush(m, *first, {Zero()})) {
    return Fail(__LINE__);
  }
  Asm slider;
  slider.Push({S("SLIDER_PAGE")}).Op({kGetVariable, kEquals});
  if (!m.Replace(first, std::next(first, 3), slider)) {
    return Fail(__LINE__);
  }

  // initLocalizedText: the title.
  const auto title = m.Function("initLocalizedText");
  first = title ? title->first : code.end();
  if (!title || !IsPush(m, *first, {S("GameSettings"), I(1), S("ltxt")})) {
    return Fail(__LINE__);
  }
  Asm key;
  key.Push({S("TITLE_KEY")}).Op({kGetVariable}).Push({I(1), S("ltxt")});
  if (!m.Replace(first, std::next(first), key)) {
    return Fail(__LINE__);
  }

  // initHelpItems: "Y Restore defaults" next to "B Done".
  const auto help = m.Function("initHelpItems");
  first = help ? Seek(help->first, help->second, {kPush, kCallFunction, kPush, kInitObject,
                                                  kPush, kInitArray})
               : code.end();
  if (!help || first == help->second ||
      !IsPush(m, *std::next(first, 4), {I(1)})) {
    return Fail(__LINE__);
  }
  Asm extra;
  extra.Push({S("PC_MODE")}).Op({kGetVariable, kNot}).If("plain");
  extra.Push({S("helpText")}).Ltxt("PCS_DEFAULTS_HELP").Push({S("icon"), S("Y"), I(2)});
  extra.Op({kInitObject}).Label("plain");
  Asm count;
  count.Push({S("PC_MODE")}).Op({kGetVariable}).If("two").Push({I(1)}).Jump("done");
  count.Label("two").Push({I(2)}).Label("done");
  const auto items = std::next(first, 4);
  if (!m.Emit(first, extra) || !m.Replace(items, std::next(items), count)) {
    return Fail(__LINE__);
  }

  // localEventHandler: Y in the PC version restores the defaults (a first press asks).
  const auto input = m.Function("localEventHandler");
  if (!input) {
    return Fail(__LINE__);
  }
  Asm y;
  y.Push({S("PC_MODE")}).Op({kGetVariable, kNot}).If("game");
  y.Push({R(2), S("INPUTCODE")}).Op({kGetVariable}).Push({S("MISC2")});
  y.Op({kGetMember, kEquals, kNot}).If("game");
  y.Ltxt("PCS_DEFAULTS").Op({kDup}).Push({S("")}).Op({kEquals}).If("restored");
  y.Push({I(1), R(1), S("gTicker")}).Op({kGetMember}).Push({S("showHelpMessage")});
  y.Op({kCallMethod, kPop}).Jump("out");
  y.Label("restored").Op({kPop}).Push({Zero(), S("changePage")}).Op({kCallFunction, kPop});
  y.Jump("out");
  y.Label("game");
  if (!m.Emit(input->first, y, {{"out", input->second}})) {
    return Fail(__LINE__);
  }

  // onScreenExit: the port saves (and ends the PC version).
  const auto exit = m.Function("onScreenExit");
  Asm close;
  close.Ltxt("PCS_CLOSE").Op({kPop});
  return exit && m.Emit(exit->first, close) && m.WriteScript();
}

// The menus' background on wide screens. backgroundManager shows three strips of tiles (paper 24 x
// 160, skyline 12 x 320, ribbons 3 x 1280), each a loop of 3840 units that slides on when the
// screen changes, and one page of props (player, ball, goal). It fills the 1280 of the stage from
// its left edge. Here it puts out the whole loop, from one stage width left of the stage: what is
// at the sides is the game's own next piece of the picture, and it slides as it always did.
bool PatchBackground(Movie& m, float side) {
  auto& code = m.code();
  auto swap = [&](Code::iterator at, const Asm& with) {
    return m.Replace(at, std::next(at), with);
  };
  // SetUpPage: the x each strip starts at (register 2).
  const auto page = m.Function("SetUpPage");
  if (!page) {
    return Fail(__LINE__);
  }
  int starts = 0;
  for (auto it = page->first; it != page->second;) {
    const auto next = std::next(it);
    if (IsPush(m, *it, {Zero()}) && next != page->second && next->op == kSetRegister &&
        next->operands[3] == 2) {
      if (!swap(it, Asm().Push({I(-1280)}))) {
        return Fail(__LINE__);
      }
      ++starts;
    }
    it = next;
  }
  if (starts != 3) {
    return Fail(__LINE__);
  }
  // DoSplat: a splash lands anywhere on the screen, not on the strips' whole length.
  const auto splat = m.Function("DoSplat");
  bool placed = false;
  for (auto it = splat ? splat->first : code.end(); splat && it != splat->second; ++it) {
    if (IsPush(m, *it, {S("STAGE_WIDTH")})) {
      Asm x;
      x.Push({I(1280 + 2 * int32_t(side))}).Op({0x0C /* Multiply */}).Push({I(-int32_t(side))});
      x.Op({kAdd});
      placed = m.Replace(it, std::next(it, 3), x);
      break;
    }
  }
  if (!placed) {
    return Fail(__LINE__);
  }
  // Init: the darkened corners as wide as the screen.
  const auto init = m.Function("Init");
  auto corners = init ? init->first : code.end();
  while (init && corners != init->second && !IsPush(m, *corners, {S("cVignette.swf"), I(1), S("mTarget")})) {
    ++corners;
  }
  if (!init || corners == init->second) {
    return Fail(__LINE__);
  }
  Asm stretch;
  stretch.Push({S("mTarget")}).Op({kGetVariable}).Push({S("cVignette")}).Op({kGetMember});
  stretch.Push({S("_x"), I(-int32_t(std::ceil(side)))}).Op({kSetMember});
  stretch.Push({S("mTarget")}).Op({kGetVariable}).Push({S("cVignette")}).Op({kGetMember});
  stretch.Push({S("_xscale"), I(int32_t(std::ceil((1280.0f + 2.0f * std::ceil(side)) / 12.8f)))});
  stretch.Op({kSetMember});
  if (!m.Emit(corners, stretch)) {
    return Fail(__LINE__);
  }
  // The numbers. Free depths: one for every tile and one for the tile that slides in. The props'
  // pages stand further apart, so that the last one is off the wide screen when the next is in.
  const int32_t page_width = 1280 + int32_t(std::ceil(side)) + 64;
  const auto depths = [](std::string_view name, int32_t count) {
    Asm list;
    Asm::Item item;
    item.op = kPush;
    item.push.push_back(S(name));
    for (int32_t i = count - 1; i > 0; --i) {
      item.push.push_back(I(i));
    }
    item.push.push_back(Zero());
    item.push.push_back(I(count));
    list.items.push_back(std::move(item));
    return list;
  };
  struct Number {
    std::string_view name;
    int32_t from, to;
  };
  int numbers = 0, lists = 0;
  for (auto it = code.begin(); it != code.end();) {
    const auto next = std::next(it);
    for (const Number& n : {Number{"nextLevel0Element", 23, 15}, {"nextLevel1Element", 11, 7},
                            {"nextLevel2Element", 2, 1}, {"STAGE_WIDTH", 1280, 3840},
                            {"LEVEL3_MOVE", 1280, page_width},
                            {"LEVEL3_ELEMENT_WIDTH", 1280, page_width}}) {
      if (IsPush(m, *it, {S(n.name), I(n.from)})) {
        if (!swap(it, Asm().Push({S(n.name), I(n.to)}))) {
          return Fail(__LINE__);
        }
        ++numbers;
        break;
      }
    }
    if (next != code.end() && next->op == kInitArray) {
      for (const auto& [name, count] : {std::pair{"mLevel0Depths", 25}, {"mLevel1Depths", 13},
                                        {"mLevel2Depths", 4}}) {
        if (m.Has(*it, name) == 0u) {
          if (!swap(it, depths(name, count))) {
            return Fail(__LINE__);
          }
          ++lists;
          break;
        }
      }
    }
    it = next;
  }
  if (numbers != 6 || lists != 3) {
    return Fail(__LINE__);
  }
  return m.WriteScript();
}

}  // namespace

std::atomic<bool> g_background_extended{false};

std::vector<uint8_t> PatchMenuMovie(std::string_view name, std::span<const uint8_t> packed) {
  Movie movie(RefPackDecompress(packed.data(), packed.size()));
  if (!movie.Open()) {
    return {};
  }
  movie.DropTraces();
  movie.ShareConstants();
  // Room for the new code and strings: the unpacked data may grow (the game sizes it from the
  // RefPack header); the packed size can't. A script that grows moves whole into this room.
  const bool settings = name == kMenuMovies[2] || name == kMenuMovies[3];
  const bool pause = name == kMenuMovies[1];
  const bool background = name == kBackgroundMovie;
  if (!movie.GrowEntry(0, settings ? 12288 : pause ? 16384 : 1024) || !movie.GrowEntry(1, 1024)) {
    return {};
  }
  if (!(background                 ? PatchBackground(movie, WideSide())
        : settings                  ? PatchGameSettings(movie)
        : name == kMenuMovies[0] ? PatchMainMenu(movie)
                                 : PatchPauseMenu(movie)) ||
      !movie.Renumber()) {
    return {};
  }
  std::vector<uint8_t> out = RefPackCompress(movie.file(), packed.size());
  if (out.size() != packed.size()) {
    return {};
  }
  return out;
}

}  // namespace fs3
