#include "Json.h"
#include "StringUtil.h"

#include <charconv>
#include <cmath>
#include <limits>
#include <stdexcept>
#include <unordered_set>

namespace chatter::json {
namespace {
constexpr size_t kMaxBytes = 16 * 1024 * 1024;
constexpr size_t kMaxDepth = 64;
const Value nullValue;
struct ParseError { std::wstring message; };
}

Value Value::Object() { Value v; v.type_ = Type::Object; return v; }
Value Value::Array() { Value v; v.type_ = Type::Array; return v; }
bool Value::asBool(bool fallback) const { return isBool() ? bool_ : fallback; }
double Value::asDouble(double fallback) const { return isNumber() ? num_ : fallback; }
int Value::asInt(int fallback) const {
  return isNumber() && std::isfinite(num_) && num_ >= std::numeric_limits<int>::min() &&
         num_ <= std::numeric_limits<int>::max() ? static_cast<int>(num_) : fallback;
}
std::wstring Value::asString(std::wstring_view fallback) const { return isString() ? str_ : std::wstring(fallback); }
const Value& Value::operator[](std::wstring_view key) const {
  if (isObject()) for (const auto& member : members_) if (member.first == key) return member.second;
  return nullValue;
}
bool Value::has(std::wstring_view key) const {
  if (isObject()) for (const auto& member : members_) if (member.first == key) return true;
  return false;
}
void Value::set(std::wstring_view key, Value v) {
  if (isNull()) type_ = Type::Object;
  if (!isObject()) throw std::logic_error("JSON value is not an object");
  for (auto& member : members_) if (member.first == key) { member.second = std::move(v); return; }
  members_.emplace_back(std::wstring(key), std::move(v));
}
const Value& Value::operator[](size_t index) const { return isArray() && index < items_.size() ? items_[index] : nullValue; }
void Value::push(Value v) {
  if (isNull()) type_ = Type::Array;
  if (!isArray()) throw std::logic_error("JSON value is not an array");
  items_.push_back(std::move(v));
}
size_t Value::size() const { return isArray() ? items_.size() : isObject() ? members_.size() : 0; }

class Parser {
 public:
  explicit Parser(std::wstring_view input) : input_(input) {}
  Value run() {
    Value result = value(0);
    whitespace();
    if (position_ != input_.size()) fail(L"Trailing data");
    return result;
  }
 private:
  std::wstring_view input_;
  size_t position_ = 0;
  [[noreturn]] void fail(std::wstring_view message) const {
    throw ParseError{std::wstring(message) + L" at UTF-16 offset " + std::to_wstring(position_)};
  }
  wchar_t peek() const { return position_ < input_.size() ? input_[position_] : L'\0'; }
  bool take(wchar_t c) {
    if (position_ < input_.size() && input_[position_] == c) { ++position_; return true; }
    return false;
  }
  void whitespace() {
    while (position_ < input_.size()) {
      const wchar_t c = input_[position_];
      if (c != L' ' && c != L'\t' && c != L'\r' && c != L'\n') break;
      ++position_;
    }
  }
  static bool digit(wchar_t c) { return c >= L'0' && c <= L'9'; }
  wchar_t hexUnit() {
    unsigned unit = 0;
    for (int i = 0; i < 4; ++i) {
      if (position_ >= input_.size()) fail(L"Incomplete Unicode escape");
      const wchar_t c = input_[position_++];
      unsigned nibble;
      if (c >= L'0' && c <= L'9') nibble = c - L'0';
      else if (c >= L'a' && c <= L'f') nibble = c - L'a' + 10;
      else if (c >= L'A' && c <= L'F') nibble = c - L'A' + 10;
      else fail(L"Invalid Unicode escape");
      unit = (unit << 4) | nibble;
    }
    return static_cast<wchar_t>(unit);
  }
  std::wstring string() {
    if (!take(L'"')) fail(L"Expected string");
    std::wstring result;
    while (position_ < input_.size()) {
      wchar_t c = input_[position_++];
      if (c == L'"') return result;
      if (c < 0x20) fail(L"Unescaped control character in string");
      if (c != L'\\') { result += c; continue; }
      if (position_ >= input_.size()) fail(L"Incomplete string escape");
      c = input_[position_++];
      switch (c) {
        case L'"': result += L'"'; break;
        case L'\\': result += L'\\'; break;
        case L'/': result += L'/'; break;
        case L'b': result += L'\b'; break;
        case L'f': result += L'\f'; break;
        case L'n': result += L'\n'; break;
        case L'r': result += L'\r'; break;
        case L't': result += L'\t'; break;
        case L'u': {
          const wchar_t high = hexUnit();
          if (IsLowSurrogate(high)) fail(L"Unpaired low surrogate");
          result += high;
          if (IsHighSurrogate(high)) {
            if (!take(L'\\') || !take(L'u')) fail(L"Missing low surrogate escape");
            const wchar_t low = hexUnit();
            if (!IsLowSurrogate(low)) fail(L"Invalid low surrogate");
            result += low;
          }
          break;
        }
        default: fail(L"Invalid string escape");
      }
    }
    fail(L"Unterminated string");
  }
  Value number() {
    const size_t start = position_;
    take(L'-');
    if (take(L'0')) {
      if (digit(peek())) fail(L"Leading zero in number");
    } else {
      if (peek() < L'1' || peek() > L'9') fail(L"Expected digit");
      while (digit(peek())) ++position_;
    }
    if (take(L'.')) {
      if (!digit(peek())) fail(L"Missing fractional digits");
      while (digit(peek())) ++position_;
    }
    if (take(L'e') || take(L'E')) {
      if (!take(L'+')) take(L'-');
      if (!digit(peek())) fail(L"Missing exponent digits");
      while (digit(peek())) ++position_;
    }
    std::string token;
    token.reserve(position_ - start);
    for (size_t i = start; i < position_; ++i) token += static_cast<char>(input_[i]);
    double parsed = 0;
    const auto conversion = std::from_chars(token.data(), token.data() + token.size(), parsed, std::chars_format::general);
    if (conversion.ec != std::errc{} || conversion.ptr != token.data() + token.size() || !std::isfinite(parsed))
      fail(L"Number is outside the supported finite range");
    return Value(parsed);
  }
  Value value(size_t depth) {
    whitespace();
    const wchar_t c = peek();
    if (c == L'"') return Value(string());
    if (c == L'-' || digit(c)) return number();
    for (const auto& literal : {std::wstring_view(L"null"), std::wstring_view(L"true"), std::wstring_view(L"false")}) {
      if (input_.substr(position_, literal.size()) == literal) {
        position_ += literal.size();
        return literal == L"null" ? Value{} : Value(literal == L"true");
      }
    }
    if (c != L'{' && c != L'[') fail(L"Expected JSON value");
    if (depth >= kMaxDepth) fail(L"Maximum nesting depth of 64 exceeded");
    ++position_;
    whitespace();
    if (c == L'[') {
      Value result = Value::Array();
      if (take(L']')) return result;
      for (;;) {
        result.items_.push_back(value(depth + 1));
        whitespace();
        if (take(L']')) return result;
        if (!take(L',')) fail(L"Expected comma or closing bracket");
      }
    }
    Value result = Value::Object();
    std::unordered_set<std::wstring> keys;
    if (take(L'}')) return result;
    for (;;) {
      whitespace();
      auto key = string();
      if (!keys.insert(key).second) fail(L"Duplicate object key");
      whitespace();
      if (!take(L':')) fail(L"Expected colon after object key");
      auto child = value(depth + 1);
      result.members_.emplace_back(std::move(key), std::move(child));
      whitespace();
      if (take(L'}')) return result;
      if (!take(L',')) fail(L"Expected comma or closing brace");
    }
  }
};

namespace {
class Writer {
 public:
  explicit Writer(bool pretty) : pretty_(pretty) {}
  std::string run(const Value& v) {
    value(v, 0);
    if (pretty_) append("\n");
    return std::move(output_);
  }
 private:
  bool pretty_;
  std::string output_;
  void append(std::string_view bytes) {
    if (bytes.size() > kMaxBytes - output_.size()) throw std::length_error("JSON output exceeds 16 MiB");
    output_.append(bytes);
  }
  void indent(size_t depth) {
    if (!pretty_) return;
    append("\n");
    for (size_t i = 0; i < depth; ++i) append("  ");
  }
  void string(std::wstring_view text) {
    append("\"");
    for (size_t i = 0; i < text.size(); ++i) {
      uint32_t c = static_cast<uint16_t>(text[i]);
      switch (c) {
        case '"': append("\\\""); continue;
        case '\\': append("\\\\"); continue;
        case '\b': append("\\b"); continue;
        case '\f': append("\\f"); continue;
        case '\n': append("\\n"); continue;
        case '\r': append("\\r"); continue;
        case '\t': append("\\t"); continue;
      }
      if (c < 0x20) {
        constexpr char digits[] = "0123456789abcdef";
        char escape[] = {'\\', 'u', '0', '0', digits[c >> 4], digits[c & 15]};
        append(std::string_view(escape, sizeof(escape)));
        continue;
      }
      if (IsHighSurrogate(text[i])) {
        if (i + 1 >= text.size() || !IsLowSurrogate(text[i + 1])) throw std::invalid_argument("Unpaired UTF-16 high surrogate");
        c = 0x10000 + ((c - 0xD800) << 10) + (static_cast<uint16_t>(text[++i]) - 0xDC00);
      } else if (IsLowSurrogate(text[i])) throw std::invalid_argument("Unpaired UTF-16 low surrogate");
      char bytes[4];
      size_t count;
      if (c <= 0x7F) { bytes[0] = static_cast<char>(c); count = 1; }
      else if (c <= 0x7FF) {
        bytes[0] = static_cast<char>(0xC0 | (c >> 6)); bytes[1] = static_cast<char>(0x80 | (c & 63)); count = 2;
      } else if (c <= 0xFFFF) {
        bytes[0] = static_cast<char>(0xE0 | (c >> 12)); bytes[1] = static_cast<char>(0x80 | ((c >> 6) & 63));
        bytes[2] = static_cast<char>(0x80 | (c & 63)); count = 3;
      } else {
        bytes[0] = static_cast<char>(0xF0 | (c >> 18)); bytes[1] = static_cast<char>(0x80 | ((c >> 12) & 63));
        bytes[2] = static_cast<char>(0x80 | ((c >> 6) & 63)); bytes[3] = static_cast<char>(0x80 | (c & 63)); count = 4;
      }
      append(std::string_view(bytes, count));
    }
    append("\"");
  }
  void value(const Value& v, size_t depth) {
    switch (v.type()) {
      case Value::Type::Null: append("null"); return;
      case Value::Type::Bool: append(v.asBool() ? "true" : "false"); return;
      case Value::Type::Number: {
        const double number = v.asDouble();
        if (!std::isfinite(number)) throw std::invalid_argument("JSON cannot represent a nonfinite number");
        char bytes[64];
        const auto converted = std::to_chars(bytes, bytes + sizeof(bytes), number, std::chars_format::general);
        if (converted.ec != std::errc{}) throw std::runtime_error("JSON number formatting failed");
        append(std::string_view(bytes, static_cast<size_t>(converted.ptr - bytes)));
        return;
      }
      case Value::Type::String: string(v.asString()); return;
      case Value::Type::Array:
      case Value::Type::Object: break;
    }
    if (depth >= kMaxDepth) throw std::length_error("JSON nesting exceeds 64 levels");
    const bool object = v.isObject();
    append(object ? "{" : "[");
    for (size_t i = 0; i < v.size(); ++i) {
      if (i) append(",");
      indent(depth + 1);
      if (object) {
        const auto& member = v.members()[i];
        string(member.first);
        append(pretty_ ? ": " : ":");
        value(member.second, depth + 1);
      } else value(v.items()[i], depth + 1);
    }
    if (v.size()) indent(depth);
    append(object ? "}" : "]");
  }
};
}  // namespace

Value parse(std::string_view utf8, std::wstring* error) {
  if (error) error->clear();
  try {
    if (utf8.size() > kMaxBytes) throw ParseError{L"JSON input exceeds 16 MiB"};
    if (utf8.starts_with("\xEF\xBB\xBF")) utf8.remove_prefix(3);
    const auto wide = Utf8ToWide(utf8);
    return Parser(wide).run();
  } catch (const ParseError& e) {
    if (error) *error = e.message;
  } catch (const std::invalid_argument&) {
    if (error) *error = L"JSON input is not valid UTF-8";
  } catch (const std::bad_alloc&) {
    if (error) *error = L"Insufficient memory to parse JSON";
  } catch (const std::exception&) {
    if (error) *error = L"Unable to parse JSON";
  }
  return {};
}
std::string serialize(const Value& v, bool pretty) { return Writer(pretty).run(v); }
}  // namespace chatter::json
