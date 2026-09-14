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
  (void)count;
  (void)lastIdx;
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
  (void)parsed;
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

  // Punctuation and literal characters
  Hotkey commaHk = HotkeyFromStorage(L"CTRL+,");
  assert(commaHk.valid() && commaHk.vk == VK_OEM_COMMA && (commaHk.mods & Mod::Ctrl));
  Hotkey periodHk = HotkeyFromStorage(L"CTRL+.");
  assert(periodHk.valid() && periodHk.vk == VK_OEM_PERIOD && (periodHk.mods & Mod::Ctrl));
  Hotkey slashHk = HotkeyFromStorage(L"CTRL+/");
  assert(slashHk.valid() && slashHk.vk == VK_OEM_2 && (slashHk.mods & Mod::Ctrl));
  assert(HotkeyFromStorage(L"CTRL+COMMA") == commaHk);
  assert(HotkeyFromStorage(L"CTRL+PERIOD") == periodHk);
  assert(HotkeyFromStorage(L"CTRL+OEM2") == slashHk);
  (void)commaHk; (void)periodHk; (void)slashHk;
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
  (void)padParsed;
  std::wstring padDisplayXbox = HotkeyDisplay(padHk, 0);
  assert(padDisplayXbox == L"Pad: View + D-Pad Up");
  std::wstring padDisplayPS = HotkeyDisplay(padHk, 1);
  assert(padDisplayPS == L"Pad: Share + D-Pad Up");
  assert(ValidateHotkey(padHk).empty());

  // Complex chord
  Hotkey chordHk{InputDevice::Gamepad, 0, 0, Pad::LT | Pad::RT | Pad::Y};
  std::wstring chordStorage = HotkeyStorage(chordHk);
  assert(chordStorage == L"PAD:LT+RT+Y");
  Hotkey chordParsed = HotkeyFromStorage(chordStorage);
  assert(chordParsed == chordHk);
  (void)chordParsed;
  assert(HotkeyDisplay(chordHk, 0) == L"Pad: LT + RT + Y");
  assert(HotkeyDisplay(chordHk, 1) == L"Pad: L2 + R2 + Triangle");
  Hotkey padChordA{InputDevice::Gamepad, 0, 0, Pad::Back | Pad::A};
  Hotkey padChordB{InputDevice::Gamepad, 0, 0, Pad::Back | Pad::B};
  Hotkey padChordDPad{InputDevice::Gamepad, 0, 0, Pad::Back | Pad::DPadUp};
  Hotkey kbA{0x41 /*A*/, Mod::Ctrl};

  assert(padChordA != padChordB);
  assert(padChordA != padChordDPad);
  assert(padChordA.bindingKey() != padChordB.bindingKey());
  assert(padChordA.bindingKey() != padChordDPad.bindingKey());
  assert(padChordA.hash() != padChordB.hash());
  assert(padChordA.hash() != padChordDPad.hash());
  assert(padChordA.bindingKey() != kbA.bindingKey());
  assert(padChordA.hash() != kbA.hash());

  std::cout << "  -> KeyNames & BindingKey OK\n";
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

  // Test Gamepad chord duplicate detection and separation
  Hotkey chord1{InputDevice::Gamepad, 0, 0, Pad::Back | Pad::DPadUp};
  Hotkey chord2{InputDevice::Gamepad, 0, 0, Pad::Back | Pad::A};
  s1->bind = chord1;
  s2->bind = chord2;
  // Different controller chords must NOT conflict!
  assert(!pm.SlotHasConflict(1));
  assert(!pm.SlotHasConflict(2));
  assert(pm.Conflicts().empty());

  // Same controller chord MUST conflict!
  s2->bind = chord1;
  assert(pm.SlotHasConflict(1));
  assert(pm.SlotHasConflict(2));
  assert(!pm.Conflicts().empty());
  s2->bind = chord2; // resolve

  // Test SanitizeProfile does not wipe distinct gamepad chords
  Profile testProf = *pm.Find(cm.config().activeProfileId);
  SanitizeProfile(testProf);
  assert(testProf.slots[0].bind == chord1);
  assert(testProf.slots[1].bind == chord2);
  std::cout << "  -> Gamepad chord duplicate separation and sanitization OK\n";
  // Test Profile creation
  std::wstring newId = pm.Create(L"Speedy", true);
  assert(!newId.empty());
  Profile* newP = pm.Find(newId);
  assert(newP != nullptr);
  assert(newP->name == L"Speedy");
  (void)newP;

  // Test Profile duplication
  std::wstring dupId = pm.Duplicate(newId);
  assert(!dupId.empty());
  Profile* dupP = pm.Find(dupId);
  assert(dupP != nullptr);
  assert(dupP->name.find(L"Speedy") != std::wstring::npos);
  (void)dupP;

  // Test Profile rename
  assert(pm.Rename(dupId, L"Custom Pro"));
  assert(dupP->name == L"Custom Pro");

  // Test Profile delete
  assert(pm.Remove(dupId));
  assert(pm.Find(dupId) == nullptr);

  // Test Slot Duplication (Item 16)
  size_t initialSlots = pm.Find(cm.config().activeProfileId)->slots.size();
  uint32_t dupSlotId = pm.DuplicateSlot(1);
  assert(dupSlotId != 0);
  assert(pm.Find(cm.config().activeProfileId)->slots.size() == initialSlots + 1);
  QuickChatSlot* dupSlot = pm.FindSlot(dupSlotId);
  assert(dupSlot != nullptr);
  assert(dupSlot->name.find(L"Copy") != std::wstring::npos);
  assert(!dupSlot->bind.valid());
  (void)initialSlots;
  (void)dupSlot;

  // Test Slot Copy/Move between profiles (Item 16)
  std::wstring targetProfId = cm.config().profiles[1].id;
  size_t targetInitialSlots = pm.Find(targetProfId)->slots.size();
  assert(pm.CopySlotToProfile(1, targetProfId));
  assert(pm.Find(targetProfId)->slots.size() == targetInitialSlots + 1);
  assert(pm.MoveSlotToProfile(dupSlotId, targetProfId));
  assert(pm.FindSlot(dupSlotId) == nullptr); // removed from active profile
  assert(pm.Find(targetProfId)->slots.size() == targetInitialSlots + 2);
  (void)targetInitialSlots;
  std::cout << "  -> Slot Duplication, Copy, and Move OK\n";

  std::cout << "  -> Config and Profiles OK\n";
}

void TestFullBackupExportImport() {
  std::cout << "[Test] Full Backup Export/Import...\n";
  ConfigManager cm;
  cm.config() = MakeDefaultConfig();
  cm.settings().radialScalePercent = 125;
  cm.settings().radialPositionMode = 2;
  cm.settings().radialOffsetX = -50;
  cm.settings().radialOffsetY = 80;
  std::wstring exportPath = ExecutableDir() + L"\\chatter_test_backup.json";
  std::wstring err;
  assert(cm.ExportFullBackup(exportPath, &err));
  assert(FileExists(exportPath));

  ConfigManager cm2;
  assert(cm2.ImportFullBackup(exportPath, &err));
  assert(cm2.config().profiles.size() == cm.config().profiles.size());
  assert(cm2.config().activeProfileId == cm.config().activeProfileId);
  assert(cm2.settings().radialScalePercent == 125);
  assert(cm2.settings().radialPositionMode == 2);
  assert(cm2.settings().radialOffsetX == -50);
  assert(cm2.settings().radialOffsetY == 80);
  assert(cm2.config().profiles[0].slots[0].name == cm.config().profiles[0].slots[0].name);
  DeleteFileW(exportPath.c_str());
  std::cout << "  -> Full Backup Export/Import OK\n";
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
  (void)res;

  // Wait for typing worker to complete
  for (int i = 0; i < 50; ++i) {
    Sleep(50);
    TestSnapshot ts = qcm.TestState();
    if (!ts.text.empty()) {
      std::wcout << L"  [Simulated Text]: " << ts.text << L"\n";
      assert(ts.text == L"Nice shot!");
      break;
    }
  }
  // Wait briefly for Finish() to record activity
  Sleep(100);
  assert(qcm.sentCount() == 0); // Real count NOT incremented
  assert(qcm.testSentCount() == 1); // Test count IS incremented
  assert(qcm.Status().globalCooldownRemainingMs == 0); // Normal cooldown NOT activated
  auto acts = qcm.GetActivityHistory();
  assert(!acts.empty());
  assert(acts[0].slotName == L"Nice shot!");
  assert(acts[0].kind == ActivityKind::Simulated);
  assert(acts[0].source == L"Test");

  qcm.Stop();
  std::cout << "  -> QuickChatManager Test Mode OK\n";
}

int wmain() {
  std::cout << "=== Chatter Smoke Test Suite ===\n";
  TestStringUtil();
  TestJson();
  TestKeyNames();
  TestConfigAndProfiles();
  TestFullBackupExportImport();
  TestQuickChatManagerTestMode();
  std::cout << "=== ALL TESTS PASSED! ===\n";
  return 0;
}
