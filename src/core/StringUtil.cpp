#include "StringUtil.h"

#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>

#include <algorithm>
#include <array>
#include <climits>
#include <cwchar>
#include <cwctype>
#include <limits>
#include <random>
#include <stdexcept>

namespace chatter {
namespace {
int WinLength(size_t size) {
  if (size > static_cast<size_t>(INT_MAX)) throw std::length_error("String is too large");
  return static_cast<int>(size);
}

std::wstring MapCase(std::wstring_view s, DWORD flags) {
  if (s.empty()) return {};
  const int length = WinLength(s.size());
  const int count = LCMapStringEx(LOCALE_NAME_INVARIANT, flags, s.data(), length,
                                nullptr, 0, nullptr, nullptr, 0);
  if (!count) throw std::runtime_error("Unicode case mapping failed");
  std::wstring result(static_cast<size_t>(count), L'\0');
  if (!LCMapStringEx(LOCALE_NAME_INVARIANT, flags, s.data(), length,
                     result.data(), count, nullptr, nullptr, 0))
    throw std::runtime_error("Unicode case mapping failed");
  return result;
}

bool Space(wchar_t c) {
  return (c >= 9 && c <= 13) || c == 0x20 || c == 0x85 || c == 0xA0 ||
         c == 0x1680 || (c >= 0x2000 && c <= 0x200A) || c == 0x2028 ||
         c == 0x2029 || c == 0x202F || c == 0x205F || c == 0x3000;
}
}  // namespace

std::wstring Utf8ToWide(std::string_view utf8) {
  if (utf8.empty()) return {};
  const int length = WinLength(utf8.size());
  const int count = MultiByteToWideChar(CP_UTF8, MB_ERR_INVALID_CHARS, utf8.data(), length, nullptr, 0);
  if (!count) throw std::invalid_argument("Invalid UTF-8");
  std::wstring result(static_cast<size_t>(count), L'\0');
  if (MultiByteToWideChar(CP_UTF8, MB_ERR_INVALID_CHARS, utf8.data(), length, result.data(), count) != count)
    throw std::runtime_error("UTF-8 conversion failed");
  return result;
}

std::string WideToUtf8(std::wstring_view wide) {
  if (wide.empty()) return {};
  const int length = WinLength(wide.size());
  const int count = WideCharToMultiByte(CP_UTF8, WC_ERR_INVALID_CHARS, wide.data(), length,
                                      nullptr, 0, nullptr, nullptr);
  if (!count) throw std::invalid_argument("Invalid UTF-16");
  std::string result(static_cast<size_t>(count), '\0');
  if (WideCharToMultiByte(CP_UTF8, WC_ERR_INVALID_CHARS, wide.data(), length,
                        result.data(), count, nullptr, nullptr) != count)
    throw std::runtime_error("UTF-16 conversion failed");
  return result;
}

std::wstring Trim(std::wstring_view s) {
  size_t first = 0, last = s.size();
  while (first < last && Space(s[first])) ++first;
  while (last > first && Space(s[last - 1])) --last;
  return std::wstring(s.substr(first, last - first));
}
std::wstring ToLower(std::wstring_view s) { return MapCase(s, LCMAP_LOWERCASE); }
std::wstring ToUpper(std::wstring_view s) { return MapCase(s, LCMAP_UPPERCASE); }
bool IEquals(std::wstring_view a, std::wstring_view b) {
  if (a.empty() || b.empty()) return a.empty() && b.empty();
  return CompareStringOrdinal(a.data(), WinLength(a.size()), b.data(), WinLength(b.size()), TRUE) == CSTR_EQUAL;
}
bool StartsWith(std::wstring_view s, std::wstring_view prefix) { return s.starts_with(prefix); }
std::vector<std::wstring> Split(std::wstring_view s, wchar_t delim, bool keepEmpty) {
  std::vector<std::wstring> result;
  size_t start = 0;
  for (;;) {
    const size_t end = s.find(delim, start);
    const auto part = s.substr(start, end == s.npos ? s.size() - start : end - start);
    if (keepEmpty || !part.empty()) result.emplace_back(part);
    if (end == s.npos) break;
    start = end + 1;
  }
  return result;
}
std::wstring Join(const std::vector<std::wstring>& parts, std::wstring_view sep) {
  std::wstring result;
  for (size_t i = 0; i < parts.size(); ++i) {
    if (i) result.append(sep);
    result.append(parts[i]);
  }
  return result;
}

std::wstring VFmt(const wchar_t* fmt, va_list args) {
  if (!fmt) return {};
  try {
    std::array<wchar_t, 4097> buffer{};
    va_list copy;
    va_copy(copy, args);
    const int count = _vsnwprintf(buffer.data(), buffer.size() - 1, fmt, copy);
    va_end(copy);
    buffer.back() = L'\0';
    size_t length = count < 0 ? std::wcslen(buffer.data()) : static_cast<size_t>(count);
    length = std::min(length, buffer.size() - 1);
    if (length && IsHighSurrogate(buffer[length - 1])) --length;
    return std::wstring(buffer.data(), length);
  } catch (...) { return {}; }
}
std::wstring Fmt(const wchar_t* fmt, ...) {
  va_list args;
  va_start(args, fmt);
  auto result = VFmt(fmt, args);
  va_end(args);
  return result;
}
bool IsHighSurrogate(wchar_t c) { return c >= 0xD800 && c <= 0xDBFF; }
bool IsLowSurrogate(wchar_t c) { return c >= 0xDC00 && c <= 0xDFFF; }
size_t CharLengthAt(std::wstring_view s, size_t i) {
  if (i >= s.size()) return 0;
  return IsHighSurrogate(s[i]) && i + 1 < s.size() && IsLowSurrogate(s[i + 1]) ? 2 : 1;
}
size_t PrevCharIndex(std::wstring_view s, size_t i) {
  i = std::min(i, s.size());
  if (!i) return 0;
  --i;
  if (i && IsLowSurrogate(s[i]) && IsHighSurrogate(s[i - 1])) --i;
  return i;
}
size_t NextCharIndex(std::wstring_view s, size_t i) {
  return i >= s.size() ? s.size() : i + CharLengthAt(s, i);
}
size_t CodePointCount(std::wstring_view s) {
  size_t result = 0;
  for (size_t i = 0; i < s.size(); i += CharLengthAt(s, i)) ++result;
  return result;
}
std::wstring SanitizeMessage(std::wstring_view s) {
  std::wstring result;
  result.reserve(s.size());
  for (size_t i = 0; i < s.size();) {
    const wchar_t c = s[i++];
    if (IsHighSurrogate(c)) {
      if (i < s.size() && IsLowSurrogate(s[i])) { result += c; result += s[i++]; }
    } else if (!IsLowSurrogate(c) && c >= 0x20 && !(c >= 0x7F && c <= 0x9F) &&
               c != 0x2028 && c != 0x2029) {
      result += c;
    }
  }
  return result;
}
std::wstring SanitizeFileName(std::wstring_view s) {
  std::wstring result = Trim(SanitizeMessage(s));
  for (auto& c : result) if (std::wstring_view(L"<>:\"/\\|?*").find(c) != std::wstring_view::npos) c = L'_';
  if (result.size() > 200) {
    size_t length = 200;
    if (IsHighSurrogate(result[length - 1]) && IsLowSurrogate(result[length])) --length;
    result.resize(length);
  }
  while (!result.empty() && (result.back() == L'.' || result.back() == L' ')) result.pop_back();
  if (result.empty()) return L"Profile";
  auto base = ToUpper(std::wstring_view(result).substr(0, result.find(L'.')));
  while (!base.empty() && base.back() == L' ') base.pop_back();
  bool reserved = base == L"CON" || base == L"PRN" || base == L"AUX" || base == L"NUL" ||
                  base == L"CONIN$" || base == L"CONOUT$";
  if (base.size() == 4 && (base.starts_with(L"COM") || base.starts_with(L"LPT"))) {
    const wchar_t suffix = base[3];
    reserved = reserved || (suffix >= L'0' && suffix <= L'9') || suffix == 0xB9 || suffix == 0xB2 || suffix == 0xB3;
  }
  if (reserved) result.insert(result.begin(), L'_');
  return result;
}
int RandomInt(int minInclusive, int maxInclusive) {
  if (minInclusive > maxInclusive) std::swap(minInclusive, maxInclusive);
  thread_local std::mt19937 generator(std::random_device{}());
  return std::uniform_int_distribution<int>(minInclusive, maxInclusive)(generator);
}
}  // namespace chatter
