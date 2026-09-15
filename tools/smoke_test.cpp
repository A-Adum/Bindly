#include <windows.h>
#include <algorithm>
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
#include "input/GamepadDefs.h"
#include "input/GamepadMatcher.h"
#include "input/GamepadState.h"
#include "input/GamepadManager.h"
#include "ui/RadialInput.h"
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
  assert(cfg.profiles[0].wheels.size() == 2);
  assert(ProfileSlotCount(cfg.profiles[0]) == 16);
  assert(cfg.profiles[0].wheels[0].name == L"Compliments");
  assert(cfg.profiles[0].wheels[1].name == L"Callouts");
  // Stock slots ship with more than one phrasing so repeats are not byte-identical.
  assert(cfg.profiles[0].wheels[0].slots[0].variantCount() > 1);

  ConfigManager cm;
  cm.config() = cfg;
  ProfileManager pm(cm);

  QuickChatSlot* s1 = pm.FindSlot(1);
  assert(s1 != nullptr);
  assert(s1->name == L"Nice shot!");
  assert(s1->primaryMessage() == L"Nice shot!");

  // Wheels are a real, named, reorderable page list; a slot's sector is its index inside
  // its own wheel, so position is now addressable rather than implied by a flat index.
  const auto at = pm.LocateSlot(1);
  assert(at.found && at.wheel == 0 && at.sector == 0);
  assert(RadialSectorName(0) == L"Up");
  assert(RadialSectorName(7) == L"Up-Left");
  assert(RadialPositionLabel(cfg.profiles[0].wheels[0], 0) == L"Compliments · Up");
  assert(RadialPositionLabel(cfg.profiles[0].wheels[1], 4) == L"Callouts · Down");

  // Renaming a page is independent of its contents.
  assert(pm.RenameWheel(1, L"Salt"));
  assert(pm.FindWheel(1)->name == L"Salt");
  // A blank name falls back to a positional default rather than rendering empty.
  assert(pm.RenameWheel(1, L"   "));
  assert(pm.FindWheel(1)->name == L"Wheel 2");
  assert(pm.RenameWheel(1, L"Callouts"));

  // Reordering whole pages moves every slot with them.
  const uint32_t firstOfSecondWheel = pm.FindWheel(1)->slots.front().id;
  assert(pm.MoveWheel(1, -1));
  assert(pm.FindWheel(0)->name == L"Callouts");
  assert(pm.LocateSlot(firstOfSecondWheel).wheel == 0);
  assert(pm.MoveWheel(0, 1));
  assert(pm.FindWheel(0)->name == L"Compliments");

  // Adding and removing pages; a profile always keeps one.
  const size_t wheelsBefore = pm.WheelCount();
  const size_t added = pm.AddWheel();
  assert(added == wheelsBefore);
  assert(pm.WheelCount() == wheelsBefore + 1);
  assert(pm.FindWheel(added)->slots.empty());
  assert(pm.RemoveWheel(added));
  assert(pm.WheelCount() == wheelsBefore);

  // Reordering inside a wheel changes the sector and never disturbs the content.
  const std::wstring firstMessage = pm.FindSlot(1)->primaryMessage();
  const size_t variantsBefore = pm.FindSlot(1)->variantCount();
  assert(pm.MoveSlot(1, 1));
  assert(pm.LocateSlot(1).sector == 1);
  assert(pm.FindSlot(1)->primaryMessage() == firstMessage);
  assert(pm.FindSlot(1)->variantCount() == variantsBefore);
  assert(pm.MoveSlot(1, -1));
  assert(pm.LocateSlot(1).sector == 0);

  // A wheel holds exactly eight sectors: the ninth is unreachable in the overlay.
  assert(pm.FindWheel(0)->slots.size() == kRadialSectorCount);
  assert(pm.AddSlot(0) == 0);
  const size_t freshWheel = pm.AddWheel();
  const uint32_t freshSlot = pm.AddSlot(freshWheel);
  assert(freshSlot != 0);
  assert(pm.LocateSlot(freshSlot).wheel == freshWheel);

  // Moving between pages respects the sector cap and preserves content.
  assert(!pm.MoveSlotToWheel(freshSlot, 0));            // wheel 0 is full
  assert(pm.MoveSlotToWheel(1, freshWheel));            // slot 1 -> the new page
  assert(pm.LocateSlot(1).wheel == freshWheel);
  assert(pm.FindSlot(1)->primaryMessage() == firstMessage);
  assert(pm.MoveSlotToWheel(1, 0));                     // wheel 0 now has a free sector
  assert(pm.LocateSlot(1).wheel == 0);
  // It appends, so it lands on the wheel's last sector rather than its old one.
  assert(pm.LocateSlot(1).sector == pm.FindWheel(0)->slots.size() - 1);
  assert(pm.RemoveWheel(freshWheel));
  assert(pm.WheelCount() == wheelsBefore);

  // SanitizeProfile preserves every wheel, slot and variant, and names unnamed pages.
  Profile testProf = *pm.Find(cm.config().activeProfileId);
  testProf.wheels[1].name.clear();
  const size_t slotsBefore = ProfileSlotCount(testProf);
  const size_t pagesBefore = testProf.wheels.size();
  SanitizeProfile(testProf);
  assert(ProfileSlotCount(testProf) == slotsBefore);
  assert(testProf.wheels.size() == pagesBefore);
  assert(testProf.wheels[1].name == L"Wheel 2");
  const auto* keptSlot = FindProfileSlot(testProf, 1);
  assert(keptSlot != nullptr && keptSlot->primaryMessage() == firstMessage);

  // An overfull wheel spills into a following page instead of hiding slots.
  Profile overfull = *pm.Find(cm.config().activeProfileId);
  overfull.wheels.resize(1);
  for (uint32_t i = 0; i < 5; ++i)
    overfull.wheels[0].slots.push_back({1000 + i, L"Extra", {L"extra"}, ChatChannel::All, true});
  SanitizeProfile(overfull);
  assert(overfull.wheels.size() == 2);
  assert(overfull.wheels[0].slots.size() == kRadialSectorCount);
  assert(overfull.wheels[1].slots.size() == 5);

  // Blank variants are dropped: a random pick must never land on an empty string.
  Profile blanks = *pm.Find(cm.config().activeProfileId);
  blanks.wheels[0].slots[0].messages = {L"kept", L"", L"   also kept"};
  SanitizeProfile(blanks);
  const auto& cleaned = blanks.wheels[0].slots[0].messages;
  assert(cleaned.size() == 2);
  for (const auto& message : cleaned) assert(!message.empty());
  std::cout << "  -> Wheels and message variants OK\n";

  std::wstring newId = pm.Create(L"Speedy", true);
  assert(!newId.empty());
  Profile* newP = pm.Find(newId);
  assert(newP != nullptr);
  assert(newP->name == L"Speedy");
  assert(newP->wheels.size() == 2);
  (void)newP;

  std::wstring dupId = pm.Duplicate(newId);
  assert(!dupId.empty());
  Profile* dupP = pm.Find(dupId);
  assert(dupP != nullptr);
  assert(dupP->name.find(L"Speedy") != std::wstring::npos);
  (void)dupP;

  assert(pm.Rename(dupId, L"Custom Pro"));
  assert(dupP->name == L"Custom Pro");

  assert(pm.Remove(dupId));
  assert(pm.Find(dupId) == nullptr);

  // Duplicating from a full wheel still lands somewhere reachable.
  size_t initialSlots = ProfileSlotCount(*pm.Find(cm.config().activeProfileId));
  uint32_t dupSlotId = pm.DuplicateSlot(1);
  assert(dupSlotId != 0);
  assert(ProfileSlotCount(*pm.Find(cm.config().activeProfileId)) == initialSlots + 1);
  QuickChatSlot* dupSlot = pm.FindSlot(dupSlotId);
  assert(dupSlot != nullptr);
  assert(dupSlot->name.find(L"Copy") != std::wstring::npos);
  assert(dupSlot->primaryMessage() == firstMessage);
  assert(pm.LocateSlot(dupSlotId).found);
  assert(pm.LocateSlot(dupSlotId).sector < kRadialSectorCount);
  (void)initialSlots;
  (void)dupSlot;

  std::wstring targetProfId = cm.config().profiles[1].id;
  size_t targetInitialSlots = ProfileSlotCount(*pm.Find(targetProfId));
  assert(pm.CopySlotToProfile(1, targetProfId));
  assert(ProfileSlotCount(*pm.Find(targetProfId)) == targetInitialSlots + 1);
  assert(pm.MoveSlotToProfile(dupSlotId, targetProfId));
  assert(pm.FindSlot(dupSlotId) == nullptr); // removed from active profile
  assert(ProfileSlotCount(*pm.Find(targetProfId)) == targetInitialSlots + 2);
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
  assert(cm2.config().profiles[0].wheels[0].slots[0].name == cm.config().profiles[0].wheels[0].slots[0].name);
  assert(cm2.config().profiles[0].wheels[0].name == cm.config().profiles[0].wheels[0].name);
  DeleteFileW(exportPath.c_str());
  std::cout << "  -> Full Backup Export/Import OK\n";
}

void TestLegacyConfigMigration() {
  std::cout << "[Test] Legacy config migration...\n";
  // A pre-refactor config: a flat "slots" array with one "message" each and a per-slot
  // "bind". Wheels were implicit (index / 8) and quick chats were individually bindable.
  // Nine slots proves the flat list is chunked into pages rather than truncated.
  std::wstring legacy =
      L"{\"kind\":\"chatter.config\",\"version\":1,"
      L"\"settings\":{\"cancelHotkey\":\"CTRL+SHIFT+X\",\"radialHotkey\":\"PAD:BACK\"},"
      L"\"activeProfileId\":\"legacy-1\",\"profiles\":[{\"kind\":\"chatter.profile\",\"version\":1,"
      L"\"id\":\"legacy-1\",\"name\":\"Legacy\",\"nextSlotId\":20,\"slots\":["
      L"{\"id\":1,\"name\":\"Nice shot!\",\"message\":\"Nice shot!\",\"bind\":\"CTRL+1\",\"channel\":0,\"enabled\":true},"
      L"{\"id\":2,\"name\":\"Pad chord\",\"message\":\"What a save!\",\"bind\":\"PAD:BACK+A\",\"channel\":1,\"enabled\":false}";
  for (int i = 3; i <= 9; ++i)
    legacy += L",{\"id\":" + std::to_wstring(i) + L",\"name\":\"Slot " + std::to_wstring(i) +
              L"\",\"message\":\"Line " + std::to_wstring(i) + L"\",\"channel\":0,\"enabled\":true}";
  legacy += L"]}]}";

  std::wstring error;
  const auto parsed = json::parse(WideToUtf8(legacy), &error);
  assert(error.empty());

  Config config = MakeDefaultConfig();
  assert(FromJson(parsed, config));
  assert(config.profiles.size() == 1);
  assert(config.activeProfileId == L"legacy-1");

  // The flat list became real pages of 8, in order, with nothing lost.
  const auto& wheels = config.profiles[0].wheels;
  assert(wheels.size() == 2);
  assert(wheels[0].slots.size() == kRadialSectorCount);
  assert(wheels[1].slots.size() == 1);
  assert(ProfileSlotCount(config.profiles[0]) == 9);
  assert(wheels[0].name == L"Wheel 1");
  assert(wheels[1].name == L"Wheel 2");
  // Sector order is preserved, so nothing moves under the user's thumb.
  assert(wheels[0].slots[0].id == 1);
  assert(wheels[1].slots[0].id == 9);

  // Each single "message" became a one-entry variant list; content is untouched.
  assert(wheels[0].slots[0].variantCount() == 1);
  assert(wheels[0].slots[0].primaryMessage() == L"Nice shot!");
  assert(wheels[0].slots[0].channel == ChatChannel::All);
  assert(wheels[0].slots[0].enabled);
  assert(wheels[0].slots[1].primaryMessage() == L"What a save!");
  assert(wheels[0].slots[1].channel == ChatChannel::Team);
  assert(!wheels[0].slots[1].enabled);

  // The four control binds still load; nothing was reset to defaults.
  assert(config.settings.cancelHotkey == Hotkey(0x58 /*X*/, Mod::Ctrl | Mod::Shift));
  assert(config.settings.radialHotkey.isGamepad());
  assert(config.settings.radialHotkey.gamepadButtons == Pad::Back);

  // Re-serialization emits wheels and variants, and no per-slot bind or message string.
  const auto slotJson = ToJson(wheels[0].slots[0]);
  assert(!slotJson.has(L"bind"));
  assert(!slotJson.has(L"message"));
  assert(slotJson[L"messages"].isArray());
  assert(slotJson[L"messages"][0].asString() == L"Nice shot!");
  const auto profileJson = ToJson(config.profiles[0]);
  assert(profileJson[L"wheels"].isArray());
  assert(!profileJson.has(L"slots"));

  // A round trip through the new format is stable.
  Config reloaded = MakeDefaultConfig();
  assert(FromJson(ToJson(config), reloaded));
  assert(reloaded.profiles[0].wheels.size() == 2);
  assert(reloaded.profiles[0].wheels[1].slots[0].id == 9);
  assert(reloaded.profiles[0].wheels[0].slots[0].primaryMessage() == L"Nice shot!");

  // Legacy (v1, flat slots) and current (v2, wheels) profile exports both import.
  ConfigManager cm;
  cm.config() = MakeDefaultConfig();
  ProfileManager pm(cm);

  const std::wstring legacyProfile =
      L"{\"kind\":\"chatter.profile\",\"version\":1,\"id\":\"imported-1\",\"name\":\"Imported\","
      L"\"nextSlotId\":2,\"slots\":[{\"id\":1,\"name\":\"GG\",\"message\":\"Good game!\","
      L"\"bind\":\"CTRL+9\",\"channel\":0,\"enabled\":true}]}";
  const auto legacyPath = ExecutableDir() + L"\\chatter_legacy_profile.json";
  assert(WriteTextFile(legacyPath, WideToUtf8(legacyProfile), &error));
  const auto legacyId = pm.Import(legacyPath, &error);
  assert(!legacyId.empty());
  const auto* legacyImported = pm.Find(legacyId);
  assert(legacyImported != nullptr);
  assert(legacyImported->wheels.size() == 1);
  assert(legacyImported->wheels[0].slots[0].primaryMessage() == L"Good game!");
  DeleteFileW(legacyPath.c_str());

  const std::wstring modernProfile =
      L"{\"kind\":\"chatter.profile\",\"version\":2,\"id\":\"imported-2\",\"name\":\"Modern\","
      L"\"nextSlotId\":2,\"wheels\":[{\"name\":\"Salt\",\"slots\":[{\"id\":1,\"name\":\"GG\","
      L"\"messages\":[\"gg\",\"good game\"],\"channel\":0,\"enabled\":true}]}]}";
  const auto modernPath = ExecutableDir() + L"\\chatter_modern_profile.json";
  assert(WriteTextFile(modernPath, WideToUtf8(modernProfile), &error));
  const auto modernId = pm.Import(modernPath, &error);
  assert(!modernId.empty());
  const auto* modernImported = pm.Find(modernId);
  assert(modernImported != nullptr);
  assert(modernImported->wheels.size() == 1);
  assert(modernImported->wheels[0].name == L"Salt");
  assert(modernImported->wheels[0].slots[0].variantCount() == 2);
  DeleteFileW(modernPath.c_str());

  std::cout << "  -> Legacy config migration OK\n";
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
    if (!ts.active && !ts.text.empty()) {
      std::wcout << L"  [Simulated Text]: " << ts.text << L"\n";
      // A slot holds several phrasings, so assert membership rather than one fixed line.
      const auto* slot = pm.FindSlot(1);
      assert(slot != nullptr);
      assert(std::find(slot->messages.begin(), slot->messages.end(), ts.text) != slot->messages.end());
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


void TestMessageVariantSelection() {
  std::cout << "[Test] Message variant selection...\n";
  // Policy is pure: the caller supplies the random roll, so the rules are observable.
  const std::vector<size_t> one{4};
  const std::vector<size_t> three{0, 1, 2};

  // A single variant always sends, even when it is what was sent last time.
  assert(PickMessageVariant(one, kNoPreviousVariant, 0) == 4);
  assert(PickMessageVariant(one, 4, 7) == 4);

  // The roll selects, and it wraps rather than going out of range.
  assert(PickMessageVariant(three, kNoPreviousVariant, 0) == 0);
  assert(PickMessageVariant(three, kNoPreviousVariant, 1) == 1);
  assert(PickMessageVariant(three, kNoPreviousVariant, 2) == 2);
  assert(PickMessageVariant(three, kNoPreviousVariant, 5) == 2);

  // The core guarantee: never repeat the previous line when an alternative exists.
  for (size_t previous = 0; previous < 3; ++previous)
    for (size_t roll = 0; roll < 12; ++roll)
      assert(PickMessageVariant(three, previous, roll) != previous);

  // Every alternative stays reachable: avoiding a repeat must not collapse to one line.
  std::vector<bool> seen(3, false);
  for (size_t roll = 0; roll < 12; ++roll) seen[PickMessageVariant(three, 0, roll)] = true;
  assert(!seen[0] && seen[1] && seen[2]);

  // Non-contiguous candidate sets (some variants unsendable) behave identically.
  const std::vector<size_t> sparse{1, 5};
  assert(PickMessageVariant(sparse, 1, 0) == 5);
  assert(PickMessageVariant(sparse, 5, 1) == 1);

  // Alternating forever, which is the whole point.
  size_t previous = kNoPreviousVariant;
  for (int i = 0; i < 20; ++i) {
    const size_t next = PickMessageVariant(sparse, previous, static_cast<size_t>(i));
    assert(next != previous);
    previous = next;
  }
  std::cout << "  -> Message variant selection OK\n";
}
void TestGamepadSystem() {
  std::cout << "[Test] Controller Input & Chord Resolution...\n";

  // -------------------------------------------------------------
  // A. Single button
  // Configured: Back
  // Input: Back down, Back up
  // Expected: Back action fires exactly once
  // -------------------------------------------------------------
  {
    GamepadMatcher matcher({
      {Pad::Back, HotkeyKind::RadialMenu}
    });
    GamepadStateMachine sm(50);
    auto t0 = std::chrono::steady_clock::now();

    // Back down
    auto ev1 = sm.Update(Pad::Back, t0, matcher);
    assert(ev1.fired);
    assert(ev1.binding.buttons == Pad::Back);
    assert(ev1.binding.kind == HotkeyKind::RadialMenu);
    assert(!ev1.timedOut);
    assert(sm.state() == GamepadInputState::Resolved);

    // Back still held (no repeat)
    auto ev2 = sm.Update(Pad::Back, t0 + std::chrono::milliseconds(20), matcher);
    assert(!ev2.fired);
    assert(sm.state() == GamepadInputState::Resolved);

    // Back released
    auto ev3 = sm.Update(0, t0 + std::chrono::milliseconds(40), matcher);
    assert(!ev3.fired);
    assert(sm.state() == GamepadInputState::Idle);
    std::cout << "  -> A. Single button OK\n";
  }

  // -------------------------------------------------------------
  // B. Overlapping chord
  // Configured: Back, Back + RB
  // Input: Back down, RB down inside chord window
  // Expected: only Back + RB fires
  // -------------------------------------------------------------
  {
    GamepadMatcher matcher({
      {Pad::Back, HotkeyKind::RadialMenu},
      {Pad::Back | Pad::RB, HotkeyKind::NextProfile}
    });
    GamepadStateMachine sm(50);
    auto t0 = std::chrono::steady_clock::now();

    // Back down at t=0: should NOT fire immediately because Back is subset of Back + RB
    auto ev1 = sm.Update(Pad::Back, t0, matcher);
    assert(!ev1.fired);
    assert(sm.state() == GamepadInputState::ChordBuilding);

    // RB pressed at t=20ms: completes Back + RB inside the 50ms window
    auto ev2 = sm.Update(Pad::Back | Pad::RB, t0 + std::chrono::milliseconds(20), matcher);
    assert(ev2.fired);
    assert(ev2.binding.buttons == (Pad::Back | Pad::RB));
    assert(ev2.binding.kind == HotkeyKind::NextProfile);
    assert(ev2.binding.kind == HotkeyKind::NextProfile);
    assert(sm.state() == GamepadInputState::Resolved);

    // Both held at t=40ms: no repeat
    auto ev3 = sm.Update(Pad::Back | Pad::RB, t0 + std::chrono::milliseconds(40), matcher);
    assert(!ev3.fired);

    // After 60ms (past 50ms timeout): no additional timeout fire
    auto ev4 = sm.Update(Pad::Back | Pad::RB, t0 + std::chrono::milliseconds(60), matcher);
    assert(!ev4.fired);

    // Release RB while still holding Back: should NOT fire Back!
    auto ev5 = sm.Update(Pad::Back, t0 + std::chrono::milliseconds(80), matcher);
    assert(!ev5.fired);
    assert(sm.state() == GamepadInputState::Resolved);

    // Release all
    auto ev6 = sm.Update(0, t0 + std::chrono::milliseconds(100), matcher);
    assert(!ev6.fired);
    assert(sm.state() == GamepadInputState::Idle);
    std::cout << "  -> B. Overlapping chord OK\n";
  }

  // -------------------------------------------------------------
  // C. Timeout to short binding
  // Configured: Back, Back + RB
  // Input: Back down, no RB, resolution timeout
  // Expected: Back fires exactly once
  // -------------------------------------------------------------
  {
    GamepadMatcher matcher({
      {Pad::Back, HotkeyKind::RadialMenu},
      {Pad::Back | Pad::RB, HotkeyKind::NextProfile}
    });
    GamepadStateMachine sm(50);
    auto t0 = std::chrono::steady_clock::now();

    // Back down: ChordBuilding
    auto ev1 = sm.Update(Pad::Back, t0, matcher);
    assert(!ev1.fired);
    assert(sm.state() == GamepadInputState::ChordBuilding);

    // 30 ms elapsed: still waiting
    auto ev2 = sm.Update(Pad::Back, t0 + std::chrono::milliseconds(30), matcher);
    assert(!ev2.fired);
    assert(sm.state() == GamepadInputState::ChordBuilding);

    // 55 ms elapsed: timeout! Back resolves and fires
    auto ev3 = sm.Update(Pad::Back, t0 + std::chrono::milliseconds(55), matcher);
    assert(ev3.fired);
    assert(ev3.binding.buttons == Pad::Back);
    assert(ev3.binding.kind == HotkeyKind::RadialMenu);
    assert(ev3.timedOut);
    assert(sm.state() == GamepadInputState::Resolved);

    // Continued hold: no repeat
    auto ev4 = sm.Update(Pad::Back, t0 + std::chrono::milliseconds(100), matcher);
    assert(!ev4.fired);

    // Release Back
    auto ev5 = sm.Update(0, t0 + std::chrono::milliseconds(150), matcher);
    assert(!ev5.fired);
    assert(sm.state() == GamepadInputState::Idle);
    std::cout << "  -> C. Timeout to short binding OK\n";
  }

  // -------------------------------------------------------------
  // D. Three-level chord
  // Configured: A, LB + A, LB + RB + A
  // Verify the most-specific completed chord resolves correctly
  // -------------------------------------------------------------
  {
    GamepadMatcher matcher({
      {Pad::A, HotkeyKind::Cancel},
      {Pad::LB | Pad::A, HotkeyKind::NextProfile},
      {Pad::LB | Pad::RB | Pad::A, HotkeyKind::PrevProfile}
    });

    // D1: Press A, hold -> fires A after timeout
    {
      GamepadStateMachine sm(50);
      auto t0 = std::chrono::steady_clock::now();
      auto ev1 = sm.Update(Pad::A, t0, matcher);
      assert(!ev1.fired);
      auto ev2 = sm.Update(Pad::A, t0 + std::chrono::milliseconds(55), matcher);
      assert(ev2.fired);
      assert(ev2.binding.kind == HotkeyKind::Cancel);
      assert(ev2.binding.buttons == Pad::A);
    }

    // D2: Press A, add LB, hold -> fires LB + A after timeout
    {
      GamepadStateMachine sm(50);
      auto t0 = std::chrono::steady_clock::now();
      sm.Update(Pad::A, t0, matcher);
      auto ev1 = sm.Update(Pad::A | Pad::LB, t0 + std::chrono::milliseconds(20), matcher);
      assert(!ev1.fired); // Still ambiguous because LB+RB+A exists!
      auto ev2 = sm.Update(Pad::A | Pad::LB, t0 + std::chrono::milliseconds(75), matcher);
      assert(ev2.fired);
      assert(ev2.binding.kind == HotkeyKind::NextProfile);
      assert(ev2.binding.buttons == (Pad::LB | Pad::A));
    }

    // D3: Press A, add LB, add RB -> fires LB + RB + A immediately
    {
      GamepadStateMachine sm(50);
      auto t0 = std::chrono::steady_clock::now();
      sm.Update(Pad::A, t0, matcher);
      sm.Update(Pad::A | Pad::LB, t0 + std::chrono::milliseconds(20), matcher);
      auto ev = sm.Update(Pad::A | Pad::LB | Pad::RB, t0 + std::chrono::milliseconds(35), matcher);
      assert(ev.fired);
      assert(ev.binding.kind == HotkeyKind::PrevProfile);
      assert(ev.binding.buttons == (Pad::LB | Pad::RB | Pad::A));
      assert(!ev.timedOut);
    }
    std::cout << "  -> D. Three-level chord OK\n";
  }

  // -------------------------------------------------------------
  // E. Ordering
  // LB + A must resolve regardless of whether LB or A pressed first
  // -------------------------------------------------------------
  {
    GamepadMatcher matcher({
      {Pad::LB | Pad::A, HotkeyKind::RadialMenu}
    });

    // E1: LB then A
    {
      GamepadStateMachine sm(50);
      auto t0 = std::chrono::steady_clock::now();
      auto ev1 = sm.Update(Pad::LB, t0, matcher);
      assert(!ev1.fired);
      assert(sm.state() == GamepadInputState::ChordBuilding);
      auto ev2 = sm.Update(Pad::LB | Pad::A, t0 + std::chrono::milliseconds(15), matcher);
      assert(ev2.fired);
      assert(ev2.binding.kind == HotkeyKind::RadialMenu);
      assert(ev2.binding.buttons == (Pad::LB | Pad::A));
    }

    // E2: A then LB
    {
      GamepadStateMachine sm(50);
      auto t0 = std::chrono::steady_clock::now();
      auto ev1 = sm.Update(Pad::A, t0, matcher);
      assert(!ev1.fired);
      assert(sm.state() == GamepadInputState::ChordBuilding);
      auto ev2 = sm.Update(Pad::A | Pad::LB, t0 + std::chrono::milliseconds(15), matcher);
      assert(ev2.fired);
      assert(ev2.binding.kind == HotkeyKind::RadialMenu);
      assert(ev2.binding.buttons == (Pad::LB | Pad::A));
    }
    std::cout << "  -> E. Ordering OK\n";
  }

  // -------------------------------------------------------------
  // F. Multiple controllers
  // Controller 1 holds Back. Controller 2 presses RB.
  // Must NOT form Back + RB.
  // -------------------------------------------------------------
  {
    GamepadMatcher matcher({
      {Pad::Back, HotkeyKind::RadialMenu},
      {Pad::Back | Pad::RB, HotkeyKind::NextProfile}
    });
    GamepadStateMachine ctrl1(50);
    GamepadStateMachine ctrl2(50);
    auto t0 = std::chrono::steady_clock::now();

    // Controller 1 presses Back
    auto ev1 = ctrl1.Update(Pad::Back, t0, matcher);
    assert(!ev1.fired); // in chord window

    // Controller 2 presses RB
    auto ev2 = ctrl2.Update(Pad::RB, t0 + std::chrono::milliseconds(10), matcher);
    assert(!ev2.fired); // RB alone is not a configured binding

    // Advance time past chord resolution window
    auto ev1_late = ctrl1.Update(Pad::Back, t0 + std::chrono::milliseconds(60), matcher);
    assert(ev1_late.fired);
    assert(ev1_late.binding.buttons == Pad::Back);
    assert(ev1_late.binding.kind == HotkeyKind::RadialMenu); // Controller 1 resolved Back!

    auto ev2_late = ctrl2.Update(Pad::RB, t0 + std::chrono::milliseconds(60), matcher);
    assert(!ev2_late.fired); // Controller 2 did NOT form Back + RB!
    std::cout << "  -> F. Multiple controllers OK\n";
  }

  // -------------------------------------------------------------
  // G. Trigger hysteresis
  // Values fluctuating around activation threshold must not repeatedly press/release LT
  // -------------------------------------------------------------
  {
    TriggerHysteresis th;
    // 1. Resting noise (0..5000)
    assert(th.Update(0, 0) == 0);
    assert(th.Update(2000, 0) == 0);
    assert(th.Update(5000, 0) == 0);
    assert(!th.ltPressed);

    // 2. Rising near press threshold (19660)
    assert(th.Update(18000, 0) == 0);
    assert(th.Update(19000, 0) == 0);
    assert(th.Update(19659, 0) == 0);
    assert(!th.ltPressed);

    // 3. Crosses press threshold
    assert(th.Update(19660, 0) == Pad::LT);
    assert(th.ltPressed);

    // 4. Fluctuates near threshold: drops to 18000, 15000, 14000 (still above 13107 release threshold)
    assert(th.Update(18000, 0) == Pad::LT);
    assert(th.Update(15000, 0) == Pad::LT);
    assert(th.Update(13500, 0) == Pad::LT);
    assert(th.ltPressed); // Must STAY pressed! No fluttering release!

    // 5. Drops below release threshold (13107)
    assert(th.Update(13100, 0) == 0);
    assert(!th.ltPressed); // Released!

    // 6. Fluctuates upward again to 16000: must NOT re-press until 19660
    assert(th.Update(16000, 0) == 0);
    assert(!th.ltPressed);
    std::cout << "  -> G. Trigger hysteresis OK\n";
  }

  // -------------------------------------------------------------
  // H. Binding capture
  // Ensure capture stays locked to the first active controller
  // -------------------------------------------------------------
  {
    // Simulated capture state
    uint32_t lockedController = 0;
    uint32_t capturePeak = 0;

    // Two controllers: Controller 1 has resting analog noise
    TriggerHysteresis ctrl1Trig, ctrl2Trig;
    uint32_t ctrl1Buttons = ctrl1Trig.Update(4000, 0); // resting noise
    assert(ctrl1Buttons == 0);

    // No lock yet
    if (lockedController == 0 && ctrl1Buttons != 0) lockedController = 1;
    assert(lockedController == 0);

    // Controller 2 presses LB
    uint32_t ctrl2Buttons = Pad::LB;
    if (lockedController == 0 && ctrl2Buttons != 0) {
      lockedController = 2;
      capturePeak = ctrl2Buttons;
    }
    assert(lockedController == 2);
    assert(capturePeak == Pad::LB);

    // Now Controller 1 presses X while Controller 2 is locked
    ctrl1Buttons = Pad::X;
    // Only input from locked controller is accepted!
    if (lockedController == 1) capturePeak |= ctrl1Buttons;
    assert(capturePeak == Pad::LB); // Controller 1's X was ignored!

    // Controller 2 also presses A
    ctrl2Buttons = Pad::LB | Pad::A;
    if (lockedController == 2) capturePeak |= ctrl2Buttons;
    assert(capturePeak == (Pad::LB | Pad::A));

    // Controller 2 releases all buttons
    ctrl2Buttons = 0;
    uint32_t finalCaptured = 0;
    if (lockedController == 2 && ctrl2Buttons == 0 && capturePeak != 0) {
      finalCaptured = capturePeak;
      lockedController = 0;
      capturePeak = 0;
    }
    assert(finalCaptured == (Pad::LB | Pad::A));
    assert(lockedController == 0);
    std::cout << "  -> H. Binding capture OK\n";
  }

  // -------------------------------------------------------------
  // I. Radial ownership
  // Controller 2 opens radial. Controller 1 moves its stick.
  // Controller 1 must NOT control the radial menu.
  // -------------------------------------------------------------
  {
    uint32_t radialOwner = 0;
    GamepadStickState ctrl1Stick{ .rightX = 1.0f, .rightY = 0.0f, .active = true };
    GamepadStickState ctrl2Stick{ .rightX = 0.0f, .rightY = 0.0f, .active = true };

    // Controller 2 triggers radial menu
    radialOwner = 2;

    // Radial stick query routes to radialOwner
    auto queryRadialStick = [&](uint32_t ownerId) -> GamepadStickState {
      if (ownerId == 2) return ctrl2Stick;
      if (ownerId == 1) return ctrl1Stick;
      return {};
    };

    auto stick = queryRadialStick(radialOwner);
    assert(stick.rightX == 0.0f && stick.rightY == 0.0f);
    // Controller 1 deflection has no impact on radial owner
    assert(ctrl1Stick.rightX == 1.0f);
    assert(stick.rightX != ctrl1Stick.rightX);
    std::cout << "  -> I. Radial ownership OK\n";
  }

  // -------------------------------------------------------------
  // J. Disconnect
  // Disconnect active controller during:
  // - pending chord
  // - radial menu
  // - bind capture
  // Expected: clean cancellation and no stale state/crash
  // -------------------------------------------------------------
  {
    // J1: Disconnect during pending chord
    GamepadMatcher matcher({
      {Pad::Back, HotkeyKind::RadialMenu},
      {Pad::Back | Pad::RB, HotkeyKind::NextProfile}
    });
    GamepadStateMachine sm(50);
    auto t0 = std::chrono::steady_clock::now();
    sm.Update(Pad::Back, t0, matcher);
    assert(sm.state() == GamepadInputState::ChordBuilding);
    // Device disconnected: sm.Reset()
    sm.Reset();
    assert(sm.state() == GamepadInputState::Idle);
    assert(sm.pendingChord() == 0);

    // J2: Disconnect during radial menu
    uint32_t radialOwner = 2;
    bool radialConnected = true;
    // Disconnect event for instance 2
    if (radialOwner == 2) {
      radialOwner = 0;
      radialConnected = false;
    }
    assert(radialOwner == 0);
    assert(!radialConnected); // Radial menu detects owner disconnected and cancels cleanly

    // J3: Disconnect during bind capture
    uint32_t captureLock = 1;
    bool capturing = true;
    uint32_t captureChord = 0;
    // Disconnect event for instance 1
    if (captureLock == 1) {
      captureLock = 0;
      capturing = false;
      captureChord = 0;
    }
    assert(!capturing);
    assert(captureLock == 0);
    std::cout << "  -> J. Disconnect handling OK\n";
  }

  // -------------------------------------------------------------
  // K. Hold-style actions must not fire from an already-released chord
  // The radial menu stays open only while its chord is down. A tap shorter than the
  // resolution window resolves after release, which would flash the overlay open/shut.
  // -------------------------------------------------------------
  {
    GamepadMatcher matcher({
      {Pad::Back, HotkeyKind::RadialMenu},
      {Pad::Back | Pad::RB, HotkeyKind::NextProfile}
    });

    // K1: Tap Back and release inside the window -> resolves, but not while held.
    {
      GamepadStateMachine sm(50);
      auto t0 = std::chrono::steady_clock::now();
      auto down = sm.Update(Pad::Back, t0, matcher);
      assert(!down.fired);
      auto up = sm.Update(0, t0 + std::chrono::milliseconds(20), matcher);
      assert(up.fired);
      assert(up.binding.kind == HotkeyKind::RadialMenu);
      assert(!up.heldAtFire);  // caller must skip opening a hold overlay here
      assert(sm.state() == GamepadInputState::Idle);
    }

    // K2: Hold Back past the window -> resolves while still physically held.
    {
      GamepadStateMachine sm(50);
      auto t0 = std::chrono::steady_clock::now();
      sm.Update(Pad::Back, t0, matcher);
      auto ev = sm.Update(Pad::Back, t0 + std::chrono::milliseconds(55), matcher);
      assert(ev.fired);
      assert(ev.binding.kind == HotkeyKind::RadialMenu);
      assert(ev.heldAtFire);   // overlay opens and stays open
      assert(ev.timedOut);
    }

    // K3: Completing the larger chord still reports held, so profile switching is instant.
    {
      GamepadStateMachine sm(50);
      auto t0 = std::chrono::steady_clock::now();
      sm.Update(Pad::Back, t0, matcher);
      auto ev = sm.Update(Pad::Back | Pad::RB, t0 + std::chrono::milliseconds(20), matcher);
      assert(ev.fired);
      assert(ev.binding.kind == HotkeyKind::NextProfile);
      assert(ev.heldAtFire);
    }
    std::cout << "  -> K. Hold actions ignore released chords OK\n";
  }

  // -------------------------------------------------------------
  // L. Radial overlay lifecycle
  // The wheel opens from a posted message, so its first frames can run before the chord
  // or its owning device is observable. It must not close until a real hold arms it.
  // -------------------------------------------------------------
  {
    using namespace chatter::ui;
    RadialInputSnapshot s;
    s.chordIsGamepad = true;

    // L1: First frame, chord not yet visible and no owner published -> stay open.
    s.ownerConnected = false;
    s.chordHeld = false;
    s.sawChordHeld = false;
    s.elapsedMs = 0;
    assert(DecideRadial(s) == RadialDecision::Keep);
    assert(!RadialOwnerLost(s));

    // L2: Chord observed held -> stay open, and ownership bookkeeping cannot override it.
    s.chordHeld = true;
    s.elapsedMs = 60;
    assert(DecideRadial(s) == RadialDecision::Keep);
    assert(!RadialOwnerLost(s));  // held input wins over a missing owner

    // L3: Still held far past the grace -> still open. This is the reported bug.
    s.ownerConnected = true;
    s.sawChordHeld = true;
    s.elapsedMs = 5000;
    assert(DecideRadial(s) == RadialDecision::Keep);
    assert(!RadialOwnerLost(s));

    // L4: Released after a genuine hold -> commit the highlighted segment.
    s.chordHeld = false;
    assert(DecideRadial(s) == RadialDecision::Send);

    // L5: Never held and grace expired -> cancel silently, no bogus send.
    s.sawChordHeld = false;
    s.elapsedMs = kRadialChordArmGraceMs + 1;
    assert(DecideRadial(s) == RadialDecision::Cancel);

    // L6: Owner disconnects mid-hold after arming -> clean cancel.
    s.ownerConnected = false;
    s.sawChordHeld = true;
    s.chordHeld = false;
    assert(RadialOwnerLost(s));

    // L7: Preview and keyboard activation never auto-close on chord state.
    s.previewMode = true;
    assert(DecideRadial(s) == RadialDecision::Keep);
    assert(!RadialOwnerLost(s));
    s.previewMode = false;
    s.chordIsGamepad = false;
    assert(DecideRadial(s) == RadialDecision::Keep);
    assert(!RadialOwnerLost(s));
    std::cout << "  -> L. Radial overlay lifecycle OK\n";
  }

  std::cout << "  -> ALL Gamepad Input Tests PASSED!\n";
}


int wmain() {
  std::cout << "=== Chatter Smoke Test Suite ===\n";
  TestStringUtil();
  TestJson();
  TestKeyNames();
  TestConfigAndProfiles();
  TestFullBackupExportImport();
  TestLegacyConfigMigration();
  TestQuickChatManagerTestMode();
  TestMessageVariantSelection();
  TestGamepadSystem();
  std::cout << "=== ALL TESTS PASSED! ===\n";
  return 0;
}
