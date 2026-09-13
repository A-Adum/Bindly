#include <windows.h>
#include <cassert>
#include <iostream>
#include <string>
#include <vector>

#include "core/StringUtil.h"
#include "core/PathUtil.h"
#include "core/Json.h"
#include "core/Logger.h"
#include "config/Model.h"
#include "config/Serialize.h"
#include "config/ConfigManager.h"
#include "config/ProfileManager.h"
#include "input/KeyNames.h"
#include "input/InputSender.h"
#include "game/RocketLeagueWindow.h"
#include "chat/QuickChatManager.h"

using namespace chatter;

void TestStringUtil() {
  std::cout << "[Test] StringUtil...\n";
  std::wstring wide = L"Hello, Rocket League! \U0001F480 \u2764";
  std::string utf8 = WideToUtf8(wide);
  std::wstring back = Utf8ToWide(utf8);
  assert(wide == back);

  // Surrogate pair navigation
  std::wstring emojiMsg = L"bro just peaked \U0001F480";
  size_t count = CodePointCount(emojiMsg);
  // "bro just peaked " is 16 chars + 1 emoji = 17 code points
  assert(count == 17);
  assert(emojiMsg.size() == 18); // 16 ASCII + 2 wchar_t surrogate pair

  size_t lastIdx = emojiMsg.size() - 2;
  assert(IsHighSurrogate(emojiMsg[lastIdx]));
  assert(IsLowSurrogate(emojiMsg[lastIdx + 1]));
  assert(CharLengthAt(emojiMsg, lastIdx) == 2);
  assert(PrevCharIndex(emojiMsg, emojiMsg.size()) == lastIdx);
  assert(NextCharIndex(emojiMsg, lastIdx) == emojiMsg.size());

  // Sanitization
  std::wstring dirty = L"clean\r\n\ttext \x01\x02 \U0001F480";
  std::wstring clean = SanitizeMessage(dirty);
  assert(clean.find(L'\r') == std::wstring::npos);
  assert(clean.find(L'\n') == std::wstring::npos);
  assert(clean.find(L'\t') == std::wstring::npos);
  assert(clean.find(L"\U0001F480") != std::wstring::npos);

  std::cout << "  -> StringUtil OK\n";
}

void TestJson() {
  std::cout << "[Test] Json...\n";
  auto obj = json::Value::Object();
  obj.set(L"name", json::Value(L"Chatter"));
  obj.set(L"enabled", json::Value(true));
  obj.set(L"delay", json::Value(25));
  obj.set(L"emoji", json::Value(L"Peaked \U0001F480"));

  auto arr = json::Value::Array();
  arr.push(json::Value(1));
  arr.push(json::Value(2));
  arr.push(json::Value(3));
  obj.set(L"slots", std::move(arr));

  std::string serialized = json::serialize(obj, true);
  assert(!serialized.empty());

  std::wstring err;
  json::Value parsed = json::parse(serialized, &err);
  assert(err.empty());
  assert(parsed.isObject());
  assert(parsed[L"name"].asString() == L"Chatter");
  assert(parsed[L"enabled"].asBool() == true);
  assert(parsed[L"delay"].asInt() == 25);
  assert(parsed[L"slots"].size() == 3);
  assert(parsed[L"slots"][1].asInt() == 2);

  std::cout << "  -> Json OK\n";
}

void TestKeyNames() {
  std::cout << "[Test] KeyNames...\n";
  Hotkey hk1{0x70 /*F1*/, Mod::Ctrl | Mod::Shift};
  std::wstring storage = HotkeyStorage(hk1);
  assert(storage == L"CTRL+SHIFT+F1");
  Hotkey parsed = HotkeyFromStorage(storage);
  assert(parsed == hk1);

  std::wstring display = HotkeyDisplay(hk1);
  assert(display.find(L"Ctrl") != std::wstring::npos);
  assert(display.find(L"Shift") != std::wstring::npos);
  assert(display.find(L"F1") != std::wstring::npos);

  // Mouse buttons
  Hotkey mouseHk{VK_XBUTTON1, Mod::None};
  assert(IsMouseVk(mouseHk.vk));
  std::wstring mStorage = HotkeyStorage(mouseHk);
  assert(mStorage == L"MOUSE4");
  assert(HotkeyFromStorage(mStorage) == mouseHk);

  // Unbound
  Hotkey unbound{};
  assert(!unbound.valid());
  assert(HotkeyStorage(unbound).empty());
  // Gamepad hotkey tests
  Hotkey padHk{InputDevice::Gamepad, 0, 0, Pad::Back | Pad::DPadUp};
  assert(padHk.isGamepad());
  assert(padHk.valid());
  std::wstring padStorage = HotkeyStorage(padHk);
  assert(padStorage == L"PAD:BACK+DPAD_UP");
  Hotkey padParsed = HotkeyFromStorage(padStorage);
  assert(padParsed.isGamepad());
  assert(padParsed.gamepadButtons == (Pad::Back | Pad::DPadUp));
  assert(padParsed == padHk);

  std::wstring padDisplay = HotkeyDisplay(padHk);
  assert(padDisplay == L"Pad: Back + D-Pad Up");
  assert(ValidateHotkey(padHk).empty());

  // Complex chord
  Hotkey chordHk{InputDevice::Gamepad, 0, 0, Pad::LT | Pad::RT | Pad::Y};
  std::wstring chordStorage = HotkeyStorage(chordHk);
  assert(chordStorage == L"PAD:LT+RT+Y");
  Hotkey chordParsed = HotkeyFromStorage(chordStorage);
  assert(chordParsed == chordHk);
  assert(HotkeyDisplay(chordHk) == L"Pad: LT + RT + Y");

  std::cout << "  -> KeyNames OK\n";
}

void TestConfigAndProfiles() {
  std::cout << "[Test] Config and Profiles...\n";
  Config cfg = MakeDefaultConfig();
  assert(cfg.profiles.size() == 6);
  assert(cfg.profiles[0].name == L"Default");
  assert(cfg.profiles[0].slots.size() == 16);

  ConfigManager cm;
  // Test in-memory operations with default config
  cm.config() = cfg;
  ProfileManager pm(cm);

  // Test slot lookup
  QuickChatSlot* s1 = pm.FindSlot(1);
  assert(s1 != nullptr);
  assert(s1->name == L"Nice shot!");

  // Test duplicate slot detection
  assert(pm.Conflicts().empty()); // Stock config has no conflicts

  // Create a duplicate bind
  QuickChatSlot* s2 = pm.FindSlot(2);
  assert(s2 != nullptr);
  s2->bind = s1->bind; // force conflict
  auto conflicts = pm.Conflicts();
  assert(!conflicts.empty());
  assert(pm.SlotHasConflict(1));
  assert(pm.SlotHasConflict(2));

  // Revert conflict
  s2->bind = Hotkey{0x32 /*2*/, Mod::Ctrl};
  assert(!pm.SlotHasConflict(1));

  // Test Profile creation
  std::wstring newId = pm.Create(L"Speedy", true);
  assert(!newId.empty());
  Profile* newP = pm.Find(newId);
  assert(newP != nullptr);
  assert(newP->name == L"Speedy");

  // Test Profile duplication
  std::wstring dupId = pm.Duplicate(newId);
  assert(!dupId.empty());
  Profile* dupP = pm.Find(dupId);
  assert(dupP != nullptr);
  assert(dupP->name.find(L"Speedy") != std::wstring::npos);

  // Test Profile rename
  assert(pm.Rename(dupId, L"Custom Pro"));
  assert(dupP->name == L"Custom Pro");

  // Test Profile delete
  assert(pm.Remove(dupId));
  assert(pm.Find(dupId) == nullptr);

  std::cout << "  -> Config and Profiles OK\n";
}

void TestQuickChatManagerTestMode() {
  std::cout << "[Test] QuickChatManager (Test Mode)...\n";
  ConfigManager cm;
  cm.config() = MakeDefaultConfig();
  ProfileManager pm(cm);
  RocketLeagueWindow rlw;
  QuickChatManager qcm(cm, pm, rlw);

  qcm.Start(nullptr); // Headless start
  qcm.SetTestMode(true);
  assert(qcm.testMode());

  // Trigger slot 1 in test mode via UI
  TriggerResult res = qcm.Trigger(1, TriggerSource::Ui);
  assert(res.accepted);

  // Wait for typing worker to complete
  for (int i = 0; i < 50; ++i) {
    Sleep(50);
    TestSnapshot ts = qcm.TestState();
    if (!ts.active && !ts.text.empty()) {
      std::wcout << L"  [Simulated Text]: " << ts.text << L"\n";
      assert(ts.text == L"Nice shot!");
      break;
    }
  }

  qcm.Stop();
  std::cout << "  -> QuickChatManager Test Mode OK\n";
}

int main() {
  std::cout << "=== Chatter Smoke Test Suite ===\n";
  TestStringUtil();
  TestJson();
  TestKeyNames();
  TestConfigAndProfiles();
  TestQuickChatManagerTestMode();
  std::cout << "=== ALL TESTS PASSED! ===\n";
  return 0;
}
