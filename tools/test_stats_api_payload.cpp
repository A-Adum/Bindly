// Linux/macOS-only portable harness for the production StatsApiPayload helper.
// On Windows, the normal smoke_test runs the same logic with production UTF-8 utilities.
#include <cassert>
#include <codecvt>
#include <iostream>
#include <locale>
#include <stdexcept>
#include "game/StatsApiPayload.h"

#ifndef _WIN32
namespace chatter {
std::wstring Utf8ToWide(std::string_view input) {
  std::wstring_convert<std::codecvt_utf8<wchar_t>> converter;
  return converter.from_bytes(input.data(), input.data() + input.size());
}
std::string WideToUtf8(std::wstring_view input) {
  std::wstring_convert<std::codecvt_utf8<wchar_t>> converter;
  return converter.to_bytes(input.data(), input.data() + input.size());
}
bool IsHighSurrogate(wchar_t c) { return c >= 0xd800 && c <= 0xdbff; }
bool IsLowSurrogate(wchar_t c) { return c >= 0xdc00 && c <= 0xdfff; }
}
#endif

int main() {
  using namespace chatter;
  const std::string payload =
      R"({"MatchGuid":"abc","Players":[{"Name":"rival","PrimaryId":"Epic|123|0","TeamNum":1}],)"
      R"("Game":{"PlaylistId":11,"bReplay":false,"bHasTarget":true,"Target":{"TeamNum":0}}})";
  std::wstring error;
  const auto data = json::parse(payload, &error);
  assert(error.empty() && data.isObject());
  auto outer = json::Value::Object();
  outer.set(L"Event", json::Value(L"UpdateState"));
  outer.set(L"Data", data);
  for (bool nested : {false, true}) {
    if (nested) outer.set(L"Data", json::Value(Utf8ToWide(payload)));
    const auto wire = json::serialize(outer, false);
    const auto envelope = json::parse(wire, &error);
    assert(error.empty());
    const auto decoded = game::DecodeStatsApiPayload(envelope, &error);
    assert(error.empty() && decoded.isObject());
    assert(decoded[L"Game"][L"PlaylistId"].asInt() == 11);
    assert(decoded[L"Game"][L"Target"][L"TeamNum"].asInt(-1) == 0);
    assert(decoded[L"Players"].size() == 1);
    assert(decoded[L"Players"][0][L"Name"].asString() == L"rival");
  }
  outer.set(L"Data", json::Value(L"{broken JSON"));
  auto bad = game::DecodeStatsApiPayload(outer, &error);
  assert(!bad.isObject() && !error.empty());
  outer.set(L"Data", json::Value(L"[]"));
  bad = game::DecodeStatsApiPayload(outer, &error);
  assert(!bad.isObject() && !error.empty());
  outer.set(L"Data", json::Value{});
  bad = game::DecodeStatsApiPayload(outer, &error);
  assert(!bad.isObject() && !error.empty());
  std::cout << "Stats API Data object, encoded string, malformed input: PASS\n";
}
