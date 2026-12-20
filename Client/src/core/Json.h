// Chatter - minimal, dependency-free JSON DOM.
//
// Strings are stored as UTF-16 (std::wstring); parse() takes UTF-8 bytes and
// serialize() emits UTF-8 bytes. Object members keep insertion order so the saved
// configuration file stays stable and human-readable across saves.
#pragma once

#include <cstdint>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

namespace chatter::json {

class Value {
 public:
  enum class Type { Null, Bool, Number, String, Array, Object };

  Value() = default;
  explicit Value(bool b) : type_(Type::Bool), bool_(b) {}
  explicit Value(double d) : type_(Type::Number), num_(d) {}
  explicit Value(int i) : type_(Type::Number), num_(static_cast<double>(i)) {}
  explicit Value(std::wstring s) : type_(Type::String), str_(std::move(s)) {}
  explicit Value(std::wstring_view s) : type_(Type::String), str_(s) {}
  explicit Value(const wchar_t* s) : type_(Type::String), str_(s ? s : L"") {}

  static Value Object();
  static Value Array();

  Type type() const { return type_; }
  bool isNull() const { return type_ == Type::Null; }
  bool isBool() const { return type_ == Type::Bool; }
  bool isNumber() const { return type_ == Type::Number; }
  bool isString() const { return type_ == Type::String; }
  bool isArray() const { return type_ == Type::Array; }
  bool isObject() const { return type_ == Type::Object; }

  // Lenient accessors: return the fallback when the type does not match.
  bool         asBool(bool fallback = false) const;
  double       asDouble(double fallback = 0.0) const;
  int          asInt(int fallback = 0) const;
  std::wstring asString(std::wstring_view fallback = L"") const;

  // Object access. Missing keys yield a shared null Value (never throws).
  const Value& operator[](std::wstring_view key) const;
  bool         has(std::wstring_view key) const;
  void         set(std::wstring_view key, Value v);   // appends or replaces
  const std::vector<std::pair<std::wstring, Value>>& members() const { return members_; }

  // Array access. Out-of-range yields a shared null Value.
  const Value& operator[](size_t index) const;
  void         push(Value v);
  size_t       size() const;
  const std::vector<Value>& items() const { return items_; }

 private:
  friend class Parser;
  Type                                        type_ = Type::Null;
  bool                                        bool_ = false;
  double                                      num_ = 0.0;
  std::wstring                                str_;
  std::vector<Value>                          items_;
  std::vector<std::pair<std::wstring, Value>> members_;
};

// Parses UTF-8 JSON. On failure returns a Null value and fills `error` (if given).
// Accepts a UTF-8 BOM; rejects malformed Unicode, duplicate keys and trailing data.
// Input is limited to 16 MiB and container nesting to 64 levels.
Value parse(std::string_view utf8, std::wstring* error = nullptr);

// `pretty` emits two-space indentation and trailing newline.
// Throws for malformed UTF-16, nonfinite numbers, depth > 64 or output > 16 MiB.
std::string serialize(const Value& v, bool pretty = true);

}  // namespace chatter::json
