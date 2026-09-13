// Chatter - external Rocket League quick-chat companion.
// String / UTF conversion helpers. Everything inside the app is UTF-16 (std::wstring);
// UTF-8 is used only at the JSON/file boundary.
#pragma once

#include <cstdarg>
#include <cstdint>
#include <string>
#include <string_view>
#include <vector>

namespace chatter {

// Strict conversions: malformed input throws std::invalid_argument; never replaces
// invalid sequences with silently corrupted text.
std::wstring Utf8ToWide(std::string_view utf8);
std::string  WideToUtf8(std::wstring_view wide);

std::wstring Trim(std::wstring_view s);
std::wstring ToLower(std::wstring_view s);
std::wstring ToUpper(std::wstring_view s);
bool         IEquals(std::wstring_view a, std::wstring_view b);
bool         StartsWith(std::wstring_view s, std::wstring_view prefix);
std::vector<std::wstring> Split(std::wstring_view s, wchar_t delim, bool keepEmpty = false);
std::wstring Join(const std::vector<std::wstring>& parts, std::wstring_view sep);

// printf-style formatting, never throws, truncates at 8 KB.
std::wstring Fmt(const wchar_t* fmt, ...);
std::wstring VFmt(const wchar_t* fmt, va_list args);

// ---- UTF-16 code point navigation (surrogate pair aware) -------------------
bool   IsHighSurrogate(wchar_t c);
bool   IsLowSurrogate(wchar_t c);
// Length in wchar_t of the code point starting at index i (1 or 2). 0 if out of range.
size_t CharLengthAt(std::wstring_view s, size_t i);
// Index of the code point boundary before / after i. Clamped to [0, size()].
size_t PrevCharIndex(std::wstring_view s, size_t i);
size_t NextCharIndex(std::wstring_view s, size_t i);
// Number of code points (not wchar_t) in s.
size_t CodePointCount(std::wstring_view s);

// Strips characters that must never be typed / stored in a single-line message
// (control characters, newlines, tabs) while keeping all printable Unicode.
std::wstring SanitizeMessage(std::wstring_view s);

// A filesystem-safe version of a profile name, e.g. "Ranked 2v2" -> "Ranked 2v2".
std::wstring SanitizeFileName(std::wstring_view s);

// Random helpers (thread-safe, non-cryptographic).
int RandomInt(int minInclusive, int maxInclusive);

}  // namespace chatter
