// Decode the two payload formats emitted by Rocket League's local TCP Stats API.
// Some versions/transport implementations wrap Data as a JSON-encoded string;
// the documentation examples show it as a JSON object. Both must work.
#pragma once

#include "core/Json.h"
#include "core/StringUtil.h"

namespace chatter::game {

inline json::Value DecodeStatsApiPayload(const json::Value& envelope,
                                         std::wstring* error = nullptr) {
  if (error) error->clear();
  const auto& raw = envelope[L"Data"];
  if (raw.isObject()) return raw;
  if (raw.isString()) {
    try {
      auto parsed = json::parse(WideToUtf8(raw.asString()), error);
      if (parsed.isObject()) return parsed;
    } catch (...) {
      if (error) *error = L"Data contains invalid Unicode";
      return {};
    }
    if (error && error->empty()) *error = L"Data did not contain a JSON object";
    return {};
  }
  if (error) *error = L"Data was neither an object nor a JSON string";
  return {};
}

}  // namespace chatter::game