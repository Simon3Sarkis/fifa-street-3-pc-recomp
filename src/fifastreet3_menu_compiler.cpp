// fifastreet3 - compiles ActionScript-like source to the script code of the game's Apt movies
// (see fifastreet3_menu_asm.h). One pass: a recursive descent parser that puts out code.

#include "fifastreet3_menu_asm.h"

#include <algorithm>
#include <bit>
#include <cctype>
#include <cstdlib>
#include <stdexcept>

namespace fs3 {

namespace {

struct Token {
  enum Kind { kEndOfSource, kName, kNumber, kText, kSign } kind = kEndOfSource;
  std::string text;
  size_t at = 0;
};

std::vector<Token> Scan(std::string_view s) {
  std::vector<Token> tokens;
  size_t i = 0;
  while (i < s.size()) {
    const char c = s[i];
    if (std::isspace(uint8_t(c))) {
      ++i;
    } else if (c == '/' && i + 1 < s.size() && s[i + 1] == '/') {
      while (i < s.size() && s[i] != '\n') {
        ++i;
      }
    } else if (std::isalpha(uint8_t(c)) || c == '_') {
      const size_t from = i;
      while (i < s.size() && (std::isalnum(uint8_t(s[i])) || s[i] == '_')) {
        ++i;
      }
      tokens.push_back({Token::kName, std::string(s.substr(from, i - from)), from});
    } else if (std::isdigit(uint8_t(c))) {
      const size_t from = i;
      while (i < s.size() && (std::isdigit(uint8_t(s[i])) || s[i] == '.')) {
        ++i;
      }
      tokens.push_back({Token::kNumber, std::string(s.substr(from, i - from)), from});
    } else if (c == '\'') {
      const size_t from = ++i;
      while (i < s.size() && s[i] != '\'') {
        ++i;
      }
      tokens.push_back({Token::kText, std::string(s.substr(from, i - from)), from});
      ++i;
    } else {
      std::string sign(1, c);
      if (i + 1 < s.size()) {
        const std::string two(s.substr(i, 2));
        if (two == "==" || two == "!=" || two == "<=" || two == ">=" || two == "&&" ||
            two == "||") {
          sign = two;
        }
      }
      tokens.push_back({Token::kSign, sign, i});
      i += sign.size();
    }
  }
  tokens.push_back({Token::kEndOfSource, {}, s.size()});
  return tokens;
}

class Compiler {
 public:
  explicit Compiler(std::string_view source) : tokens_(Scan(source)) {}

  Asm Run() {
    while (Peek().kind != Token::kEndOfSource) {
      Statement();
    }
    return std::move(out_);
  }
  size_t at() const { return tokens_[next_].at; }

 private:
  const Token& Peek(size_t ahead = 0) const {
    return tokens_[std::min(next_ + ahead, tokens_.size() - 1)];
  }
  Token Take() { return tokens_[next_ + 1 < tokens_.size() ? next_++ : next_]; }
  bool Is(std::string_view text) const {
    return (Peek().kind == Token::kSign || Peek().kind == Token::kName) && Peek().text == text;
  }
  bool Accept(std::string_view text) { return Is(text) && (Take(), true); }
  void Expect(std::string_view text) {
    if (!Accept(text)) {
      throw std::runtime_error("expected " + std::string(text));
    }
  }
  std::string Name() {
    if (Peek().kind != Token::kName) {
      throw std::runtime_error("expected a name");
    }
    return Take().text;
  }
  std::string NewLabel() { return "c" + std::to_string(labels_++); }

  void Block() {
    Expect("{");
    while (!Accept("}")) {
      if (Peek().kind == Token::kEndOfSource) {
        throw std::runtime_error("expected }");
      }
      Statement();
    }
  }
  void Body() {
    if (Is("{")) {
      Block();
    } else {
      Statement();
    }
  }

  // After `function`: name (or none), parameters, body.
  void Function() {
    const std::string name = Is("(") ? std::string() : Name();
    std::vector<std::string> parameters;
    Expect("(");
    while (!Accept(")")) {
      parameters.push_back(Name());
      Accept(",");
    }
    const std::string end = NewLabel();
    out_.Function(name, end, parameters);
    Block();
    out_.Label(end);
  }

  void Statement() {
    if (Accept(";")) {
      return;
    }
    if (Is("{")) {
      Block();
    } else if (Is("function") && Peek(1).kind == Token::kName) {
      Take();
      Function();
    } else if (Accept("var")) {
      const std::string name = Name();
      out_.Push({S(name)});
      if (Accept("=")) {
        Expression();
      } else {
        out_.Push({Undefined()});
      }
      out_.Op({kDefineLocal});
      Expect(";");
    } else if (Accept("if")) {
      const std::string otherwise = NewLabel();
      Expect("(");
      Expression();
      Expect(")");
      out_.Op({kNot}).If(otherwise);
      Body();
      if (Accept("else")) {
        const std::string end = NewLabel();
        out_.Jump(end).Label(otherwise);
        Body();
        out_.Label(end);
      } else {
        out_.Label(otherwise);
      }
    } else if (Accept("while")) {
      const std::string again = NewLabel(), end = NewLabel();
      out_.Label(again);
      Expect("(");
      Expression();
      Expect(")");
      out_.Op({kNot}).If(end);
      Body();
      out_.Jump(again).Label(end);
    } else if (Accept("return")) {
      if (Is(";")) {
        out_.Push({Undefined()});
      } else {
        Expression();
      }
      out_.Op({kReturn});
      Expect(";");
    } else {
      Assignment();
      Expect(";");
    }
  }

  // name = e, a.b = e, a[b] = e, or a call whose result is dropped.
  void Assignment() {
    const Place place = Postfix(true);
    if (place == Place::kValue) {
      out_.Op({kPop});
      return;
    }
    Expect("=");
    Expression();
    out_.Op({place == Place::kVariable ? kSetVariable : kSetMember});
  }

  static Val Undefined() { return {{}, Constant{kUndefined, 0}}; }
  static Val Number(const std::string& text) {
    if (text.find('.') == std::string::npos) {
      return I(int32_t(std::strtol(text.c_str(), nullptr, 10)));
    }
    return {{}, Constant{kFloat, std::bit_cast<uint32_t>(std::strtof(text.c_str(), nullptr))}};
  }

  void Expression() { Or(); }
  void Or() {
    And();
    if (Is("||")) {
      const std::string end = NewLabel();
      while (Accept("||")) {
        out_.Op({kDup}).If(end).Op({kPop});
        And();
      }
      out_.Label(end);
    }
  }
  void And() {
    Equality();
    if (Is("&&")) {
      const std::string end = NewLabel();
      while (Accept("&&")) {
        out_.Op({kDup, kNot}).If(end).Op({kPop});
        Equality();
      }
      out_.Label(end);
    }
  }
  void Equality() {
    Relation();
    for (;;) {
      if (Accept("==")) {
        Relation();
        out_.Op({kEquals});
      } else if (Accept("!=")) {
        Relation();
        out_.Op({kEquals, kNot});
      } else {
        return;
      }
    }
  }
  void Relation() {
    Sum();
    for (;;) {
      if (Accept("<")) {
        Sum();
        out_.Op({kLess});
      } else if (Accept(">")) {
        Sum();
        out_.Op({kGreater});
      } else if (Accept("<=")) {
        Sum();
        out_.Op({kGreater, kNot});
      } else if (Accept(">=")) {
        Sum();
        out_.Op({kLess, kNot});
      } else {
        return;
      }
    }
  }
  void Sum() {
    Product();
    for (;;) {
      if (Accept("+")) {
        Product();
        out_.Op({kAdd});
      } else if (Accept("-")) {
        Product();
        out_.Op({kSubtract});
      } else {
        return;
      }
    }
  }
  void Product() {
    Unary();
    for (;;) {
      if (Accept("*")) {
        Unary();
        out_.Op({kMultiply});
      } else if (Accept("/")) {
        Unary();
        out_.Op({kDivide});
      } else if (Accept("%")) {
        Unary();
        out_.Op({kModulo});
      } else {
        return;
      }
    }
  }
  void Unary() {
    if (Accept("!")) {
      Unary();
      out_.Op({kNot});
    } else if (Accept("-")) {
      out_.Push({I(0)});
      Unary();
      out_.Op({kSubtract});
    } else if (Accept("typeof")) {
      Unary();
      out_.Op({kTypeOf});
    } else {
      Postfix(false);
    }
  }

  // What is on the stack: a value; a variable's name; an object and a member's name.
  enum class Place { kValue, kVariable, kMember };

  // Arguments of a call go on the stack from the last to the first, but source has them from the
  // first: each is compiled apart, then put out in reverse.
  void Arguments() {
    std::vector<std::vector<Asm::Item>> list;
    while (!Accept(")")) {
      std::vector<Asm::Item> before = std::move(out_.items);
      out_.items.clear();
      Expression();
      list.push_back(std::move(out_.items));
      out_.items = std::move(before);
      if (!Accept(",") && !Is(")")) {
        throw std::runtime_error("expected , or )");
      }
    }
    for (auto it = list.rbegin(); it != list.rend(); ++it) {
      out_.items.insert(out_.items.end(), it->begin(), it->end());
    }
    out_.Push({I(int32_t(list.size()))});
  }

  // A value with .member, [index] and (calls). With `target` the last .member or name is left
  // as a place when = follows.
  Place Postfix(bool target) {
    const size_t start = out_.items.size();
    const Token t = Take();
    if (t.kind == Token::kNumber) {
      out_.Push({Number(t.text)});
    } else if (t.kind == Token::kText) {
      out_.Push({S(t.text)});
    } else if (t.text == "(") {
      Expression();
      Expect(")");
    } else if (t.text == "[") {
      std::vector<std::vector<Asm::Item>> list;
      while (!Accept("]")) {
        std::vector<Asm::Item> before = std::move(out_.items);
        out_.items.clear();
        Expression();
        list.push_back(std::move(out_.items));
        out_.items = std::move(before);
        Accept(",");
      }
      for (auto it = list.rbegin(); it != list.rend(); ++it) {
        out_.items.insert(out_.items.end(), it->begin(), it->end());
      }
      out_.Push({I(int32_t(list.size()))}).Op({kInitArray});
    } else if (t.text == "{") {
      int32_t count = 0;
      while (!Accept("}")) {
        out_.Push({S(Name())});
        Expect(":");
        Expression();
        ++count;
        Accept(",");
      }
      out_.Push({I(count)}).Op({kInitObject});
    } else if (t.kind != Token::kName) {
      throw std::runtime_error("unexpected " + t.text);
    } else if (t.text == "true" || t.text == "false") {
      out_.Push({B(t.text == "true")});
    } else if (t.text == "undefined") {
      out_.Push({Undefined()});
    } else if (t.text == "function") {
      Function();
    } else if (t.text == "new") {
      const std::string name = Name();
      Expect("(");
      Arguments();
      out_.Push({S(name)}).Op({kNewObject});
    } else if (t.text == "Number") {  // an instruction, not a function, in these movies
      Expect("(");
      Expression();
      Expect(")");
      out_.Op({kToNumber});
    } else if (Accept("(")) {
      Arguments();
      out_.Push({S(t.text)}).Op({kCallFunction});
    } else {
      out_.Push({S(t.text)});
      if (target && Is("=")) {
        return Place::kVariable;
      }
      out_.Op({kGetVariable});
    }
    for (;;) {
      if (Accept(".")) {
        const std::string name = Name();
        if (Accept("(")) {
          Method(start, name);
          continue;
        }
        out_.Push({S(name)});
      } else if (Accept("[")) {
        Expression();
        Expect("]");
      } else {
        return Place::kValue;
      }
      if (target && Is("=")) {
        return Place::kMember;
      }
      out_.Op({kGetMember});
    }
  }

  // object.name(arguments): the arguments go below the object, whose code is out since `start`.
  void Method(size_t start, const std::string& name) {
    const std::vector<Asm::Item> object(out_.items.begin() + start, out_.items.end());
    out_.items.resize(start);
    Arguments();
    out_.items.insert(out_.items.end(), object.begin(), object.end());
    out_.Push({S(name)}).Op({kCallMethod});
  }

  std::vector<Token> tokens_;
  size_t next_ = 0;
  int labels_ = 0;
  Asm out_;
};

}  // namespace

std::optional<Asm> CompileScript(std::string_view source, std::string* error) {
  Compiler compiler(source);
  try {
    return compiler.Run();
  } catch (const std::exception& e) {
    if (error) {
      const size_t at = std::min(compiler.at(), source.size());
      size_t line = 1;
      for (size_t i = 0; i < at; ++i) {
        line += source[i] == '\n';
      }
      *error = "line " + std::to_string(line) + ": " + e.what();
    }
    return std::nullopt;
  }
}

}  // namespace fs3
