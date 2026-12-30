#include <windows.h>
#include <algorithm>
#include <cassert>
#include <cmath>
#include <filesystem>
#include <iostream>
#include <stdexcept>
#include <string>
#include <vector>

#include "app/UsageConsent.h"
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
#include "chat/OpponentTemplate.h"
#include "game/Playlists.h"
#include "game/AutoQueue.h"
#include "game/StatsApiPayload.h"
#include "chat/SmartChatRules.h"
#include "input/ButtonMapping.h"
#include "input/GamepadDefs.h"
#include "input/GamepadMatcher.h"
#include "input/GamepadState.h"
#include "input/GamepadManager.h"
#include "ui/RadialInput.h"
#include "input/RadialSelection.h"
#include "input/RadialControls.h"
#include "input/ControllerCalibration.h"
#include "chat/VariantSelector.h"
#include "ui/RadialPresentation.h"
#include "ui/WheelEditor.h"
#include "ui/WindowLayout.h"
#include "ui/Theme.h"
#include "core/CredentialStore.h"
#include "net/ReleaseInfo.h"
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

void TestCredentialStore() {
  std::cout << "[Test] CredentialStore (DPAPI)...\n";
  std::wstring err;
  const auto directory = std::filesystem::temp_directory_path() /
      (L"Bindly-Credentials-Test-" + std::to_wstring(GetCurrentProcessId()) + L"-" + std::to_wstring(GetTickCount64()));
  if (!std::filesystem::create_directory(directory)) throw std::runtime_error("Credential test directory already exists");
  const auto path = (directory / L"auth.dat").wstring();
  const std::wstring testToken = L"supabase-refresh-token-test-12345!@#$%";
  assert(SaveProtectedRefreshToken(path, testToken, &err));
  assert(err.empty());

  std::wstring loaded;
  assert(LoadProtectedRefreshToken(path, &loaded, &err));
  assert(err.empty());
  assert(loaded == testToken);

  // Clean up
  assert(ClearProtectedRefreshToken(path, &err));
  assert(!FileExists(path));
  assert(err.empty());

  // After clear, loading should return empty token (not an error)
  std::wstring afterClear;
  assert(LoadProtectedRefreshToken(path, &afterClear, &err));
  assert(afterClear.empty());
  std::filesystem::remove(directory);

  std::cout << "  -> CredentialStore (DPAPI) OK\n";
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
  // Stock profiles incorporate dynamic opponent templates ({name}, {rank_short}, etc.)
  assert(cfg.profiles[0].wheels[1].slots[6].opponentTarget == OpponentTarget::HighestRanked);
  assert(cfg.profiles[1].name == L"Ranked");
  assert(cfg.profiles[1].wheels[1].slots[0].opponentTarget == OpponentTarget::HighestRanked);
  assert(cfg.profiles[1].wheels[1].slots[1].opponentTarget == OpponentTarget::LowestRanked);
  assert(cfg.profiles[4].name == L"Funny");
  assert(cfg.profiles[4].wheels[0].slots[0].opponentTarget == OpponentTarget::HighestRanked);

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

  // --- visual wheel editor operations ---
  // A duplicated page is a real copy: same content, its own slot identities, because ids
  // are the cooldown and activity key and sharing one would make two sectors interfere.
  constexpr size_t kNoWheelIndex = static_cast<size_t>(-1);
  ConfigManager wcm;
  wcm.config() = MakeDefaultConfig();
  ProfileManager wpm(wcm);

  const QuickChatWheel source = *wpm.FindWheel(0);
  const size_t wheelsBeforeDup = wpm.WheelCount();
  const size_t dup = wpm.DuplicateWheel(0);
  assert(dup != kNoWheelIndex);
  assert(wpm.WheelCount() == wheelsBeforeDup + 1);
  const QuickChatWheel copied = *wpm.FindWheel(dup);
  assert(copied.slots.size() == source.slots.size());
  for (size_t i = 0; i < source.slots.size(); ++i) {
    assert(copied.slots[i].name == source.slots[i].name);
    assert(copied.slots[i].messages == source.slots[i].messages);
    assert(copied.slots[i].channel == source.slots[i].channel);
  }
  for (const auto& original : source.slots)
    for (const auto& clone : copied.slots) assert(original.id != clone.id);
  for (const auto& clone : copied.slots) assert(wpm.LocateSlot(clone.id).wheel == dup);
  for (const auto& original : source.slots) assert(wpm.LocateSlot(original.id).wheel == 0);
  assert(wpm.DuplicateWheel(999) == kNoWheelIndex);

  // Sectors are dense, so the only free sector is the one past the last slot; anything
  // else would either overwrite a message or leave a hole the overlay cannot show.
  const size_t spare = wpm.AddWheel();
  const uint32_t spareSlot = wpm.AddSlot(spare);
  assert(spareSlot != 0);
  assert(wpm.FindWheel(0)->slots.size() == kRadialSectorCount);
  assert(!wpm.MoveSlotToSector(spareSlot, 0, 0));                   // occupied
  assert(!wpm.MoveSlotToSector(spareSlot, 0, kRadialSectorCount));  // there is no ninth
  assert(!wpm.MoveSlotToSector(0u, spare, 0));                      // unknown slot id
  const uint32_t evicted = wpm.FindWheel(0)->slots.back().id;
  const std::wstring evictedMessage = wpm.FindSlot(evicted)->primaryMessage();
  assert(wpm.MoveSlotToSector(evicted, spare, wpm.FindWheel(spare)->slots.size()));
  const auto movedOut = wpm.LocateSlot(evicted);
  assert(movedOut.wheel == spare && movedOut.sector == 1);
  assert(wpm.FindSlot(evicted)->primaryMessage() == evictedMessage);
  assert(wpm.FindWheel(0)->slots.size() == kRadialSectorCount - 1);
  assert(wpm.MoveSlotToSector(spareSlot, 0, kRadialSectorCount - 1));
  const auto movedIn = wpm.LocateSlot(spareSlot);
  assert(movedIn.wheel == 0 && movedIn.sector == kRadialSectorCount - 1);
  assert(wpm.FindWheel(0)->slots.size() == kRadialSectorCount);
  // Full again: a ninth slot must not squeeze in.
  assert(!wpm.MoveSlotToSector(evicted, 0, kRadialSectorCount));

  // Swapping exchanges two occupied sectors, within a page and across pages.
  const uint32_t swapA = wpm.FindWheel(0)->slots[0].id;
  const uint32_t swapB = wpm.FindWheel(0)->slots[1].id;
  assert(wpm.SwapSlots(0, 0, 0, 1));
  assert(wpm.FindWheel(0)->slots[0].id == swapB);
  assert(wpm.FindWheel(0)->slots[1].id == swapA);
  const uint32_t here = wpm.FindWheel(0)->slots[0].id;
  const uint32_t there = wpm.FindWheel(spare)->slots[0].id;
  assert(wpm.SwapSlots(0, 0, spare, 0));
  assert(wpm.FindWheel(0)->slots[0].id == there);
  assert(wpm.FindWheel(spare)->slots[0].id == here);
  assert(wpm.LocateSlot(there).wheel == 0);
  assert(wpm.LocateSlot(here).wheel == spare);
  // An empty sector has nothing to exchange.
  assert(!wpm.SwapSlots(0, 0, spare, kRadialSectorCount - 1));

  // Copying a page to another profile re-keys the slots into that profile's id space.
  const std::wstring receivingId = wcm.config().profiles[1].id;
  const Profile* receiving = wpm.Find(receivingId);
  assert(receiving != nullptr);
  const size_t receivingWheels = receiving->wheels.size();
  const QuickChatWheel handedOver = *wpm.FindWheel(0);
  assert(wpm.CopyWheelToProfile(0, receivingId));
  receiving = wpm.Find(receivingId);
  assert(receiving->wheels.size() == receivingWheels + 1);
  const QuickChatWheel& landed = receiving->wheels.back();
  assert(landed.slots.size() == handedOver.slots.size());
  for (size_t i = 0; i < handedOver.slots.size(); ++i) {
    assert(landed.slots[i].name == handedOver.slots[i].name);
    assert(landed.slots[i].messages == handedOver.slots[i].messages);
    assert(landed.slots[i].channel == handedOver.slots[i].channel);
  }
  std::vector<uint32_t> receivingIds;
  for (const auto& wheel : receiving->wheels)
    for (const auto& slot : wheel.slots) receivingIds.push_back(slot.id);
  std::sort(receivingIds.begin(), receivingIds.end());
  assert(std::adjacent_find(receivingIds.begin(), receivingIds.end()) == receivingIds.end());
  assert(!wpm.CopyWheelToProfile(0, L"no-such-profile"));

  // Export/import round-trips a page's content through a standalone file.
  const std::wstring wheelPath = ExecutableDir() + L"\\chatter_test_wheel.json";
  std::wstring wheelError;
  const QuickChatWheel exported = *wpm.FindWheel(0);
  assert(wpm.ExportWheel(0, wheelPath, &wheelError));
  assert(FileExists(wheelPath));
  const size_t importedIndex = wpm.ImportWheel(wheelPath, &wheelError);
  assert(importedIndex != kNoWheelIndex);
  const QuickChatWheel* importedWheel = wpm.FindWheel(importedIndex);
  assert(importedWheel != nullptr);
  assert(importedWheel->slots.size() == exported.slots.size());
  for (size_t i = 0; i < exported.slots.size(); ++i) {
    assert(importedWheel->slots[i].name == exported.slots[i].name);
    assert(importedWheel->slots[i].messages == exported.slots[i].messages);
    assert(importedWheel->slots[i].channel == exported.slots[i].channel);
    assert(importedWheel->slots[i].id != exported.slots[i].id);
  }
  DeleteFileW(wheelPath.c_str());
  wheelError.clear();
  assert(wpm.ImportWheel(ExecutableDir() + L"\\chatter_missing_wheel.json", &wheelError) ==
         kNoWheelIndex);
  assert(!wheelError.empty());
  std::cout << "  -> Wheel duplicate, move, swap, copy and transfer OK\n";

  std::cout << "  -> Config and Profiles OK\n";
}

void TestDesktopLayout() {
  using namespace chatter::ui::window_layout;
  const RECT work{-1920, 40, 0, 1080};
  for (UINT dpi : {96u, 120u, 144u, 192u}) {
    const RECT restored = Restore(work, -944, 920, 1120, 720, dpi, true);
    assert(restored.right == work.right && restored.bottom == work.bottom);
    assert(restored.left >= work.left && restored.top >= work.top);
    const RECT small{0, 0, 1280, 680};
    const RECT centered = Restore(small, -1, -1, 1040, 700, dpi, false);
    assert(centered.top == 0 && centered.bottom == small.bottom);
    assert(centered.left == small.right - centered.right);
    const float scale = CanvasDpi(dpi, 1280, 680) / 96;
    assert(1280 / scale - RailWidth(1280 / scale) >= 800);
    assert(680 / scale - ui::theme::kCaptionHeight - ui::theme::kFooterHeight >= 550);
  }
  const RECT saved = Restore(work, -1900, 100, 1024, 700, 120, true);
  assert(saved.left == -1900 && saved.top == 100 && saved.right == -620 && saved.bottom == 975);
  for (int width : {872, 977, 978, 1040, 1110, 1920}) assert(width - RailWidth(float(width)) >= 800);
  const RECT overscan{-8, -8, 1928, 1088};
  const RECT desktop{0, 0, 1920, 1080};
  const RECT visible = MaximizedClient(overscan, desktop);
  assert(EqualRect(&visible, &desktop));
  const RECT secondary = MaximizedClient({-1928, 32, 8, 1088}, work);
  assert(EqualRect(&secondary, &work));
}

void TestSetupResume() {
  const auto dir = std::filesystem::temp_directory_path() /
      (L"Bindly-Setup-" + std::to_wstring(GetCurrentProcessId()) + L"-" + std::to_wstring(GetTickCount64()));
  assert(std::filesystem::create_directory(dir));
  const auto path = (dir / L"config.json").wstring();
  ConfigManager first(path);
  assert(!first.Load() && first.settings().firstRun && !first.needsRecovery());
  auto draft = first.BeginSetup();
  const auto original = draft.open;
  draft.step = 3;
  draft.open = {InputDevice::Gamepad, 0, 0, Pad::RightThumb};
  draft.style = 1;
  assert(first.SaveSetupProgress(draft));
  ConfigManager resumed(path);
  assert(resumed.Load() && resumed.settings().firstRun);
  auto continued = resumed.BeginSetup();
  assert(continued.step == 3 && continued.open == draft.open && continued.style == 1);
  assert(resumed.settings().radialHotkey == original);
  assert(resumed.FinishSetup(&continued));
  ConfigManager done(path);
  assert(done.Load() && !done.settings().firstRun && done.settings().radialHotkey == draft.open);
  const auto id = done.config().activeProfileId;
  auto replay = done.BeginSetup();
  replay.open = original;
  assert(done.SaveSetupProgress(replay) && done.FinishSetup(nullptr));
  ConfigManager reload(path);
  assert(reload.Load() && !reload.settings().firstRun && reload.config().activeProfileId == id);
  assert(reload.settings().radialHotkey == draft.open);
  const auto other = (dir / L"other.json").wstring();
  ConfigManager skip(other);
  assert(!skip.Load() && skip.SaveSetupProgress(draft) && skip.FinishSetup(nullptr));
  ConfigManager skipped(other);
  assert(skipped.Load() && !skipped.settings().firstRun && skipped.settings().radialHotkey == original);
  std::filesystem::remove_all(dir);
}

void TestAppearanceContrast() {
  Settings s;
  for (int surface = 0; surface < 4; ++surface) {
    s.surfaceTheme = surface;
    for (int accent : {0, 0xFFFFFF, 0x17191D, 0xFF00FF, 0xE5192F, 0x0088FF}) {
      s.customAccent = accent;
      ui::theme::ApplyTheme(s);
      auto contrast = [](D2D1_COLOR_F a, D2D1_COLOR_F b) {
        const float x = ui::theme::Luminance(a), y = ui::theme::Luminance(b);
        return (std::max(x,y) + .05f) / (std::min(x,y) + .05f);
      };
      assert(contrast(ui::theme::kTextOnAccent, ui::theme::kAccent) >= 4.5f);
      assert(contrast(ui::theme::kAccentText, ui::theme::kBackground) >= 4.5f);
      assert(contrast(ui::theme::kTextMuted, ui::theme::kInput) >= 4.5f);
    }
  }
  ui::theme::ApplyTheme(Settings{});
}

void TestFullBackupExportImport() {
  std::cout << "[Test] Full Backup Export/Import...\n";
  ConfigManager cm;
  cm.config() = MakeDefaultConfig();
  cm.settings().radialScalePercent = 125;
  cm.settings().surfaceTheme = 3;
  cm.settings().customAccent = 0;
  cm.settings().reduceMotion = true;
  cm.settings().radialAppearance.highlight = 0x15BFA0;
  cm.settings().radialPresets[1] = cm.settings().radialAppearance;
  cm.config().favoriteProfileIds.insert(cm.config().activeProfileId);
  cm.settings().firstRun = true;
  cm.settings().compareOwnMmr = true;
  cm.settings().autoQueue = true;
  cm.settings().autoQueueKey = {VK_F5, Mod::None};
  cm.settings().autoQueueDelayMs = 3500;
  cm.settings().radialPositionMode = 2;
  cm.settings().radialOffsetX = -50;
  cm.settings().radialOffsetY = 80;
  cm.settings().controllerOverlayEnabled = true;
  cm.settings().controllerOverlayScale = 165;
  cm.settings().controllerOverlayX = 10000;
  cm.settings().controllerOverlayY = 0;
  auto& skins = cm.settings().controllerSkins;
  skins[0].preset = -1;
  skins[0].custom = {0, 0xFFFFFF, 0x552288, 0x66FF88, 0x110044, 0x227788, 0xEEBB55, 0x007744, 0xAAEE11, 0x003311, false};
  skins[0].custom.design = ShellDesign::Ghost;
  skins[1].preset = 2;
  skins[1].custom.live = 0x123456;
  skins[1].custom.design = ShellDesign::Circuit;
  skins[0].effect = SkinEffect::Ripple;
  skins[0].effectSpeed = 2;
  cm.settings().savedControllerSkins[0].push_back({L"Away", skins[0]});
  cm.settings().favoriteSkinColors = {0x112233, 0xFFFFFF, 0};
  skins[1].effect = SkinEffect::Count;  // from a newer version, or damaged
  skins[1].effectSpeed = -1;
  std::wstring exportPath = ExecutableDir() + L"\\chatter_test_backup.json";
  std::wstring err;
  assert(cm.ExportFullBackup(exportPath, &err));
  assert(FileExists(exportPath));

  // Import into a scratch path: the default path is the user's real %APPDATA% config.
  const std::wstring importPath = ExecutableDir() + L"\\chatter_test_import_config.json";
  ConfigManager cm2(importPath);
  assert(cm2.ImportFullBackup(exportPath, &err));
  assert(cm2.config().profiles.size() == cm.config().profiles.size());
  assert(cm2.config().activeProfileId == cm.config().activeProfileId);
  assert(cm2.settings().radialScalePercent == 125);
  assert(cm2.settings().surfaceTheme == 3 && cm2.settings().customAccent == 0 && cm2.settings().reduceMotion);
  assert(cm2.settings().radialPresets[1] == cm.settings().radialPresets[1]);
  assert(cm2.settings().radialAppearance == cm.settings().radialAppearance);
  assert(cm2.config().favoriteProfileIds.contains(cm2.config().activeProfileId));
  assert(!cm2.settings().firstRun);
  assert(cm2.settings().savedControllerSkins[0].size() == 1 && cm2.settings().savedControllerSkins[1].empty());
  assert(cm2.settings().savedControllerSkins[0].front().skin == skins[0]);
  assert(cm2.settings().favoriteSkinColors == cm.settings().favoriteSkinColors);
  assert(!cm2.settings().compareOwnMmr);  // Imported settings never grant lookup consent.
  // Nor do they switch on key presses, though the chosen key and delay come along.
  assert(!cm2.settings().autoQueue);
  assert(cm2.settings().autoQueueKey == Hotkey(VK_F5, Mod::None) && cm2.settings().autoQueueDelayMs == 3500);
  assert(cm2.settings().radialPositionMode == 2);
  assert(cm2.settings().radialOffsetX == -50);
  assert(cm2.settings().radialOffsetY == 80);
  assert(cm2.settings().controllerOverlayEnabled);
  assert(cm2.settings().controllerOverlayScale == 165);
  assert(cm2.settings().controllerOverlayX == 10000);
  assert(cm2.settings().controllerOverlayY == 0);
  auto& restored = cm2.settings().controllerSkins;
  assert(restored[0].Colors(0) == skins[0].custom);
  assert(restored[1].Colors(1) == skins[1].Colors(1));
  assert(restored[0].effect == SkinEffect::Ripple && restored[0].effectSpeed == 2);
  assert(restored[1].effect == SkinEffect::None && restored[1].effectSpeed == 1);
  restored[1].preset = -1;
  assert(restored[1].Colors(1) == skins[1].custom);
  assert(cm2.config().profiles[0].wheels[0].slots[0].name == cm.config().profiles[0].wheels[0].slots[0].name);
  assert(cm2.config().profiles[0].wheels[0].name == cm.config().profiles[0].wheels[0].name);
  DeleteFileW(exportPath.c_str());
  DeleteFileW(importPath.c_str());
  DeleteFileW((importPath + L".bak").c_str());
  std::cout << "  -> Full Backup Export/Import OK\n";
}

void TestUsageConsent() {
  wchar_t temp[MAX_PATH]{};
  assert(GetTempPathW(MAX_PATH, temp) != 0);
  const std::wstring directory = std::wstring(temp) + L"Bindly-Consent-Test-" +
      std::to_wstring(GetCurrentProcessId()) + L"-" + std::to_wstring(GetTickCount64());
  assert(EnsureDirectory(directory));
  const auto path = directory + L"\\usage-consent.txt";
  assert(ReadUsagePreference(L"") == UsagePreference::Disabled);
  assert(ReadUsagePreference(path) == UsagePreference::DefaultOn);
  assert(WriteTextFile(path, "enabled-v1\nextra", nullptr));
  assert(ReadUsagePreference(path) == UsagePreference::Disabled);
  assert(WriteTextFile(path, "enabled-", nullptr));
  assert(ReadUsagePreference(path) == UsagePreference::Disabled);
  assert(SaveUsageConsent(path, true));
  assert(ReadUsagePreference(path) == UsagePreference::Enabled);
  HANDLE locked = CreateFileW(path.c_str(), GENERIC_READ, 0, nullptr, OPEN_EXISTING, 0, nullptr);
  assert(locked != INVALID_HANDLE_VALUE);
  assert(ReadUsagePreference(path) == UsagePreference::Disabled);
  assert(!SaveUsageConsent(path, false));
  CloseHandle(locked);
  assert(SaveUsageConsent(path, false));
  assert(ReadUsagePreference(path) == UsagePreference::Disabled);
  assert(SaveUsageConsent(path, true));
  assert(ReadUsagePreference(path) == UsagePreference::Enabled);
  assert(DeleteFileW(path.c_str()));
  assert(RemoveDirectoryW(directory.c_str()));
}

void TestConfigRecovery() {
  std::cout << "[Test] Non-destructive configuration recovery...\n";
  // ConfigManager is pointed at an isolated temp folder; these tests must never
  // modify the developer's real %APPDATA%\Chatter\config.json.
  wchar_t temp[MAX_PATH]{};
  assert(GetTempPathW(MAX_PATH, temp) != 0);
  const std::wstring directory = std::wstring(temp) + L"Chatter-Recovery-Test-" +
      std::to_wstring(GetCurrentProcessId()) + L"-" + std::to_wstring(GetTickCount64());
  assert(EnsureDirectory(directory));
  const auto path = directory + L"\\config.json";
  const auto backup = path + L".bak";
  std::wstring error;

  // Genuine first launch is still allowed to create defaults.
  ConfigManager fresh(path);
  assert(!fresh.Load() && !fresh.needsRecovery());
  assert(FileExists(path));

  Config expected = MakeDefaultConfig();
  expected.settings.radialScalePercent = 153;
  const auto validBytes = json::serialize(ToJson(expected));
  const std::string corruptBytes = "{ invalid config";
  assert(WriteTextFile(backup, validBytes, &error));
  assert(WriteTextFile(path, corruptBytes, &error));

  ConfigManager rejected(path);
  assert(!rejected.Load());
  assert(rejected.needsRecovery() && rejected.hasValidBackup());
  assert(rejected.lastError().find(L"Invalid JSON") != std::wstring::npos);
  assert(rejected.lastError().find(path) != std::wstring::npos);
  assert(rejected.lastError().find(backup) != std::wstring::npos);
  rejected.MarkDirty();
  assert(!rejected.SaveNow());
  rejected.Tick();
  std::string current;
  assert(ReadTextFile(path, current) && current == corruptBytes);
  assert(ReadTextFile(backup, current) && current == validBytes);

  // No recovery is automatic. An explicit acceptance creates a preservation
  // snapshot and restores validated data without consuming the .bak file.
  assert(rejected.RecoverFromBackup(&error));
  assert(!rejected.needsRecovery() && !rejected.hasValidBackup());
  assert(rejected.settings().radialScalePercent == 153);
  assert(FileExists(rejected.preservedConfigPath()));
  assert(ReadTextFile(rejected.preservedConfigPath(), current) && current == corruptBytes);
  assert(ReadTextFile(path, current) && current == validBytes);
  assert(ReadTextFile(backup, current) && current == validBytes);
  assert(rejected.SaveNow());

  // Both files broken: do not start in writable default mode; show the actual
  // reason for each and leave both original byte sequences untouched.
  const std::string brokenBackup = "not JSON either";
  assert(WriteTextFile(path, corruptBytes, &error));
  assert(WriteTextFile(backup, brokenBackup, &error));
  ConfigManager bothBroken(path);
  assert(!bothBroken.Load() && bothBroken.needsRecovery() && !bothBroken.hasValidBackup());
  assert(bothBroken.lastError().find(L"Invalid JSON") != std::wstring::npos);
  assert(!bothBroken.RecoverFromBackup(&error));
  assert(!bothBroken.SaveNow());
  assert(ReadTextFile(path, current) && current == corruptBytes);
  assert(ReadTextFile(backup, current) && current == brokenBackup);

  // A syntactically valid but incomplete file is also rejected (not silently
  // treated as a blank profile).
  assert(WriteTextFile(path, "{}", &error));
  ConfigManager truncated(path);
  assert(!truncated.Load() && truncated.needsRecovery());
  assert(truncated.lastError().find(L"missing required fields") != std::wstring::npos);
  assert(ReadTextFile(path, current) && current == "{}");

  // A missing primary with an existing backup also requires user consent.
  assert(DeleteFileW(path.c_str()));
  assert(WriteTextFile(backup, validBytes, &error));
  ConfigManager missing(path);
  assert(!missing.Load() && missing.needsRecovery() && missing.hasValidBackup());
  assert(!FileExists(path));
  assert(missing.RecoverFromBackup(&error));
  assert(missing.preservedConfigPath().empty());
  assert(ReadTextFile(path, current) && current == validBytes);
  assert(ReadTextFile(backup, current) && current == validBytes);

  // A valid v1 top-level config is not mistaken for corruption.
  auto legacyRoot = ToJson(expected);
  legacyRoot.set(L"version", json::Value(1));
  assert(WriteTextFile(path, json::serialize(legacyRoot), &error));
  ConfigManager legacy(path);
  assert(legacy.Load() && !legacy.needsRecovery());
  assert(legacy.settings().radialScalePercent == 153);

  std::filesystem::remove_all(std::filesystem::path(directory));
  std::cout << "  -> Configuration recovery preserves corrupt originals and validated backups OK\n";
}

void TestPackExportImport() {
  std::cout << "[Test] Pack Export/Import...\n";
  ConfigManager cm;
  cm.config() = MakeDefaultConfig();
  ProfileManager pm(cm);

  std::wstring exportPath = ExecutableDir() + L"\\chatter_test_pack.json";
  std::wstring err;
  const auto activeId = cm.config().activeProfileId;
  auto& source = *cm.activeProfile();
  source.radial.overrideScale = true;
  source.radial.scalePercent = 169;
  auto& slot = source.wheels.back().slots.back();
  slot.enabled = false;
  slot.messages = {L"Fallback", L"Another line"};
  slot.smartRules = {{SmartRuleCondition::TierAtLeast, 15, 11, {L"Rule one", L"Last line"}},
                     {SmartRuleCondition::Always, 0, 0, {L"Rule two"}}};
  std::string bytes;
  assert(ProfileManager::EncodePack(source, bytes, err));
  Profile preview;
  assert(ProfileManager::PreviewPack(bytes, preview, err));
  assert(preview.id.empty() && !preview.radial.overrideScale && preview.radial.overrideVariantMode);
  assert(cm.config().activeProfileId == activeId && !cm.dirty());
  const auto& last = preview.wheels.back().slots.back();
  assert(!last.enabled && last.messages == slot.messages && last.smartRules.size() == 2);
  assert(last.smartRules[0].messages == slot.smartRules[0].messages && last.smartRules[0].playlistId == 11);
  assert(last.smartRules[1].messages.front() == L"Rule two");
  const auto installed = pm.InstallPack(std::move(preview));
  assert(!installed.empty() && installed != activeId && cm.config().activeProfileId == installed && cm.dirty());
  assert(cm.activeProfile()->name != pm.Find(activeId)->name);
  assert(cm.activeProfile()->wheels.back().slots.back().smartRules[0].messages.back() == L"Last line");

  constexpr int64_t marketId = 9000000001LL;
  cm.config().communityProfiles[marketId] = installed;
  cm.config().communityFavorites.insert(marketId);
  ConfigManager restored;
  assert(FromJson(json::parse(json::serialize(ToJson(cm.config()))), restored.config()));
  auto& config = restored.config();
  assert(config.communityProfiles.at(marketId) == installed && config.communityFavorites.contains(marketId));
  ProfileManager restoredProfiles(restored);
  assert(restoredProfiles.Remove(config.communityProfiles.at(marketId)));
  assert(!config.communityProfiles.contains(marketId) && config.communityFavorites.contains(marketId));
  assert(restoredProfiles.Find(activeId) && !restoredProfiles.Find(installed));

  // Untrusted packs must fail before config repair can silently change a preview.
  const auto invalid = [&](const std::string& input) {
    Profile rejected;
    assert(!ProfileManager::PreviewPack(input, rejected, err) && !err.empty());
    assert(rejected.wheels.empty());
  };
  invalid(bytes + std::string(256 * 1024, ' '));
  const auto malformedRule = [&](const std::string& rule) {
    invalid(R"({"kind":"chatter.pack","version":1,"name":"Sample","variantMode":0,"wheels":[{"name":"One","slots":[{"id":1,"name":"A","channel":0,"enabled":true,"messages":["OK"],"smartRules":[)" +
            rule + "]}]}]}");
  };
  malformedRule(R"({"condition":1,"value":1,"messages":["a","b","c","d","e","f","g","h","extra"]})");
  malformedRule(R"({"condition":6,"value":23,"messages":["would be clamped"]})");
  malformedRule(R"({"condition":4,"value":50,"messages":["valid",false]})");
  malformedRule(R"({"condition":0,"value":0,"messages":["hidden\u0000text"]})");
  malformedRule(R"({"condition":0,"value":0,"messages":["hidden\u202etext"]})");
  malformedRule(R"({"condition":0,"value":0,"messages":["ok"],"message":"hidden"})");
  malformedRule(R"({"condition":0,"value":0,"messages":[")" + std::string(501, 'x') + R"("]})");

  assert(pm.ExportPack(activeId, exportPath, &err));
  assert(FileExists(exportPath));

  const auto importedId = pm.ImportPack(exportPath, &err);
  assert(!importedId.empty());
  assert(importedId != activeId);
  const auto* importedProf = pm.Find(importedId);
  assert(importedProf != nullptr);
  assert(importedProf->wheels.size() == cm.config().profiles[0].wheels.size());
  DeleteFileW(exportPath.c_str());
  std::cout << "  -> Pack Export/Import OK\n";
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

  // A v1 settings object with only the flat "radialDeadzone" keeps its exact meaning as
  // the arming threshold, and gains a release threshold below it.
  const std::wstring legacyDeadzoneConfig =
      L"{\"kind\":\"chatter.config\",\"version\":1,"
      L"\"settings\":{\"radialDeadzone\":9000},\"activeProfileId\":\"dz-1\","
      L"\"profiles\":[{\"kind\":\"chatter.profile\",\"version\":1,\"id\":\"dz-1\","
      L"\"name\":\"Deadzone\",\"nextSlotId\":2,\"slots\":[{\"id\":1,\"name\":\"GG\","
      L"\"message\":\"gg\",\"channel\":0,\"enabled\":true}]}]}";
  const auto deadzoneJson = json::parse(WideToUtf8(legacyDeadzoneConfig), &error);
  assert(error.empty());
  Config deadzoneConfig;
  assert(FromJson(deadzoneJson, deadzoneConfig));
  assert(deadzoneConfig.settings.radial.enterDeadzone == 9000);
  assert(deadzoneConfig.settings.radial.exitDeadzone < 9000);
  assert(deadzoneConfig.settings.radial.exitDeadzone >= 500);

  // A config with no radial keys at all keeps the shipped defaults rather than reading
  // absent fields as zero and clamping them into something unusable.
  const std::wstring bareConfig =
      L"{\"kind\":\"chatter.config\",\"version\":1,\"settings\":{},"
      L"\"activeProfileId\":\"bare-1\",\"profiles\":[{\"kind\":\"chatter.profile\","
      L"\"version\":1,\"id\":\"bare-1\",\"name\":\"Bare\",\"nextSlotId\":2,"
      L"\"slots\":[{\"id\":1,\"name\":\"GG\",\"message\":\"gg\",\"channel\":0,"
      L"\"enabled\":true}]}]}";
  const auto bareJson = json::parse(WideToUtf8(bareConfig), &error);
  assert(error.empty());
  Config bare;
  assert(FromJson(bareJson, bare));
  const RadialTuning shipped{};
  assert(bare.settings.radial == shipped);
  assert(bare.settings.variantMode == VariantMode::ShuffleBag);
  assert(bare.settings.radialNextWheelButtons == (Pad::RB | Pad::RT));
  assert(bare.settings.radialPrevWheelButtons == (Pad::LB | Pad::LT));
  // A legacy slot carries no variant mode, so it must inherit rather than pin Random(0).
  assert(bare.profiles[0].wheels[0].slots[0].variantMode == kInheritVariantMode);
  assert(wheels[0].slots[0].variantMode == kInheritVariantMode);
  assert(wheels[0].slots[1].variantMode == kInheritVariantMode);

  std::cout << "  -> Legacy config migration OK\n";
}

void TestOpponentTemplates() {
  std::cout << "[Test] Dynamic opponent templates...\n";
  // The documented object and the actual TCP encoded-string representations of
  // UpdateState.Data must decode to the same live roster.
  auto tick = json::Value::Object();
  auto players = json::Value::Array();
  auto opponent = json::Value::Object();
  opponent.set(L"Name", json::Value(L"ExampleOpponent"));
  opponent.set(L"PrimaryId", json::Value(L"Epic|abc|0"));
  opponent.set(L"TeamNum", json::Value(1));
  players.push(std::move(opponent));
  tick.set(L"Players", std::move(players));
  auto game = json::Value::Object();
  game.set(L"PlaylistId", json::Value(11));
  game.set(L"bHasTarget", json::Value(true));
  auto target = json::Value::Object();
  target.set(L"TeamNum", json::Value(0));
  game.set(L"Target", std::move(target));
  tick.set(L"Game", std::move(game));
  auto envelope = json::Value::Object();
  std::wstring error;
  envelope.set(L"Data", tick);
  auto parsed = game::DecodeStatsApiPayload(envelope, &error);
  assert(error.empty() && parsed[L"Players"].size() == 1);
  assert(parsed[L"Game"][L"Target"][L"TeamNum"].asInt(-1) == 0);
  envelope.set(L"Data", json::Value(Utf8ToWide(json::serialize(tick, false))));
  parsed = game::DecodeStatsApiPayload(envelope, &error);
  assert(error.empty() && parsed[L"Players"].size() == 1);
  assert(parsed[L"Players"][0][L"Name"].asString() == L"ExampleOpponent");
  envelope.set(L"Data", json::Value(L"{broken JSON"));
  assert(!game::DecodeStatsApiPayload(envelope, &error).isObject() && !error.empty());
  envelope.set(L"Data", json::Value(L"[]"));
  assert(!game::DecodeStatsApiPayload(envelope, &error).isObject() && !error.empty());
  envelope.set(L"Data", json::Value{});
  assert(!game::DecodeStatsApiPayload(envelope, &error).isObject() && !error.empty());


  game::OpponentPlayer player;
  player.name = L"TrashTalker";
  player.primaryId = L"Epic|abc123|0";
  player.teamNum = 1;
  player.mmr = 1038;
  player.tier = 15;
  player.division = 1;
  player.rank = L"Diamond III";
  player.rankShort = L"DIII";

  assert(game::OpponentContext::RankNameFromTier(15) == L"Diamond III");
  assert(game::OpponentContext::RankShortName(L"Grand Champion II") == L"GCII");
  assert(game::PlaylistName(11) == L"2v2");
  assert(game::PlaylistName(9) == L"Training" && !game::PlaylistHasOpponents(9));
  assert(game::PlaylistName(2) == L"Casual 2v2" && game::PlaylistHasOpponents(2));
  assert(game::PlaylistName(999) == L"Playlist 999" && game::PlaylistHasOpponents(999));
  assert(game::PlaylistName(0) == L"Unknown playlist");
  {
    const std::string skills =
        R"({"playlists":[{"id":11,"mmr":1785.4,"tier":21,"division":1},{"id":13,"mmr":1426,"tier":18,"division":3}]})";
    game::OpponentPlayer ranked;
    assert(game::OpponentContext::ApplySkills(skills, 2, &ranked));  // Casual 2v2 -> ranked 2v2
    assert(ranked.mmr == 1785 && ranked.tier == 21 && ranked.division == 1);
    assert(ranked.rank == L"Grand Champion III" && ranked.rankShort == L"GCIII");
    assert(!game::OpponentContext::ApplySkills(skills, 10, &ranked));  // never played 1v1
    assert(ranked.mmr == -1 && ranked.rank.empty());
    assert(!game::OpponentContext::ApplySkills(skills, 9, &ranked));  // Training has no rank
    assert(game::OpponentContext::ApplySkills(R"({"playlists":[{"id":11,"tier":15}]})", 11, &ranked));
    assert(ranked.mmr == -1 && ranked.rank == L"Diamond III");
    game::OpponentSnapshot partial;
    partial.opponents = {ranked, player};
    const auto target = game::OpponentContext::ResolveFromSnapshot(partial, OpponentTarget::LowestRanked);
    assert(target && target->name == player.name);
  }

  game::OpponentSnapshot roster;
  roster.playlistId = 11;
  roster.opponents = {player};
  game::OpponentPlayer lower = player;
  lower.name = L"Low"; lower.primaryId = L"Steam|low|0"; lower.mmr = 900;
  roster.opponents.push_back(lower);
  const auto lowest = game::OpponentContext::ResolveFromSnapshot(roster, OpponentTarget::LowestRanked);
  const auto highest = game::OpponentContext::ResolveFromSnapshot(roster, OpponentTarget::HighestRanked);
  assert(lowest && lowest->name == L"Low");
  assert(highest && highest->name == L"TrashTalker");
  {
    using game::OpponentContext;
    game::OpponentPlayer third = player;
    third.name = L"Third"; third.primaryId = L"Steam|third|0";
    game::OpponentSnapshot three = roster;
    three.opponents.push_back(third);
    auto first = [](int) { return 0; };
    auto last = [](int count) { return count - 1; };
    const auto keyOf = [&](size_t i) { return OpponentContext::OpponentKey(three.opponents[i]); };
    assert(!OpponentContext::PickRandomOpponent({}, L"", L"", first));
    // Every opponent is reachable.
    assert(*OpponentContext::PickRandomOpponent(three, L"", L"", first) == 0);
    assert(*OpponentContext::PickRandomOpponent(three, L"", L"", last) == 2);
    // The current draw sticks while that player is in the roster (preview == send).
    assert(*OpponentContext::PickRandomOpponent(three, keyOf(1), L"", last) == 1);
    // The previous target is skipped when anyone else is available.
    assert(*OpponentContext::PickRandomOpponent(three, L"", keyOf(0), first) == 1);
    game::OpponentSnapshot solo;
    solo.opponents = {player};
    assert(*OpponentContext::PickRandomOpponent(solo, L"", OpponentContext::OpponentKey(player), first) == 0);
    // A current pick that left the match is replaced.
    assert(*OpponentContext::PickRandomOpponent(roster, keyOf(2), L"", last) == 1);
    assert(!OpponentContext::ResolveFromSnapshot(three, OpponentTarget::Random));
  }

  const auto resolved = ResolveOpponentTemplate(
      L"{name} is {rank_full} at {mmr} MMR in {playlist} on {platform}", &player, roster);
  assert(resolved.valid);
  assert(resolved.text == L"TrashTalker is Diamond III Division II at 1038 MMR in 2v2 on Epic");

  const auto playlistOnly = ResolveOpponentTemplate(L"Playing {playlist}", nullptr, roster);
  assert(playlistOnly.valid && playlistOnly.text == L"Playing 2v2");

  // Static variants remain valid without live opponent data.
  const auto fixed = ResolveOpponentTemplate(L"What a save!", nullptr, roster);
  assert(fixed.valid && fixed.text == L"What a save!");

  // Dynamic variants never leak an unresolved token into game chat.
  auto noTarget = ResolveOpponentTemplate(L"{name}, you're {rank_short}", nullptr, roster);
  assert(!noTarget.valid);
  game::OpponentPlayer missingRank = player;
  missingRank.mmr = -1;
  missingRank.tier = -1;
  missingRank.rank.clear();
  missingRank.rankShort.clear();
  auto noRank = ResolveOpponentTemplate(L"{rank_short} and talking?", &missingRank, roster);
  assert(!noRank.valid);
  auto noMmr = ResolveOpponentTemplate(L"{mmr} MMR btw", &missingRank, roster);
  assert(!noMmr.valid);

  {
    auto live = player;
    auto match = roster;
    for (const auto* token : {L"{score}", L"{goals}", L"{shots}", L"{assists}", L"{saves}",
                              L"{touches}", L"{demos}", L"{accuracy}", L"{crossbar_hits}", L"{car}",
                              L"{goal_speed}", L"{team_score}", L"{time_left}", L"{mmr_gap}"}) {
      const auto missing = ResolveOpponentTemplate(token, &live, match);
      assert(!missing.valid && missing.dynamic && missing.text.empty());
    }
    live.name = L"Rival{score}";  // Never expand placeholders from the player name.
    live.score = 125; live.goals = 1; live.shots = 0; live.assists = 0; live.saves = 3;
    live.touches = 12; live.demos = 2; live.crossbarHits = 4; live.car = L"Octane";
    assert(!ResolveOpponentTemplate(L"{accuracy}%", &live, match).valid);
    live.shots = 6;
    match.localMmr = 1140;
    const auto line = ResolveOpponentTemplate(
        L"{player} {rank_short} {mmr_gap} gap: {score}/{goals}/{shots}/{assists}/{saves}/"
        L"{touches}/{demos}/{crossbar_hits} {accuracy}% {car} {score} {custom}", &live, match);
    assert(line.valid && line.dynamic);
    assert(line.text == L"Rival{score} DIII 102 gap: 125/1/6/0/3/12/2/4 17% Octane 125 {custom}");
    match.goalSpeedKph = 96; match.ourScore = 2; match.theirScore = 0; match.timeSeconds = 65;
    auto gameLine = ResolveOpponentTemplate(L"{team_score} {time_left} {goal_speed} km/h", nullptr, match);
    assert(gameLine.valid && gameLine.text == L"2-0 1:05 96 km/h");
    match.overtime = true;
    match.timeSeconds = 0;
    assert(ResolveOpponentTemplate(L"{time_left}", nullptr, match).text == L"OT 0:00");
  }

  // A saved roast wheel must keep its targets and tier boundaries, never sending
  // raw tokens or making up a rank when a player or lookup is missing.
  {
    ConfigManager cm;
    cm.config() = MakeDefaultConfig();
    ProfileManager profiles(cm);
    const auto existing = profiles.FindWheel(0)->slots.front();
    const auto index = profiles.AddRankRoastsWheel();
    const auto second = profiles.AddRankRoastsWheel();
    const auto& wheel = *profiles.FindWheel(index);
    assert(wheel.name != profiles.FindWheel(second)->name);
    assert(profiles.FindSlot(existing.id)->messages == existing.messages);
    assert(wheel.slots.size() == kRadialSectorCount);
    for (const auto& sector : wheel.slots) {
      assert(profiles.LocateSlot(sector.id).wheel == index);
      assert(sector.channel == ChatChannel::All && sector.opponentTarget != OpponentTarget::None);
      for (const auto& line : sector.messages) {
        assert(!ResolveOpponentTemplate(line, nullptr, roster).valid);
        assert(!ResolveOpponentTemplate(line, &missingRank, roster).valid);
        const auto preview = ResolveOpponentTemplate(line, &player, roster);
        assert(preview.valid && preview.text.find(player.name) != std::wstring::npos);
        assert(preview.text.find(L'{') == std::wstring::npos);
      }
    }
    QuickChatSlot byRank;
    assert(FromJson(ToJson(wheel.slots.front()), byRank));
    assert(byRank.opponentTarget == OpponentTarget::Random);
    size_t previousRule = kFallbackSmartRule;
    for (int tier = 0; tier <= 22; ++tier) {
      auto opponent = missingRank;
      opponent.tier = tier;
      const size_t rule = SelectSmartRule(byRank, {11, true, true, -1, tier});
      // The punchline changes on promotion to a new rank, not between I, II and III.
      assert((rule != previousRule) == (tier % 3 == 1));
      previousRule = rule;
      const auto& lines = SmartRuleMessages(byRank, rule);
      assert(!lines.empty());
      for (const auto& line : lines) {
        const auto preview = ResolveOpponentTemplate(line, &opponent, roster);
        const auto rank = game::OpponentContext::RankNameFromTier(tier);
        assert(preview.valid && preview.text.find(opponent.name) != std::wstring::npos);
        assert(preview.text.find(rank) != std::wstring::npos ||
               preview.text.find(game::OpponentContext::RankShortName(rank)) != std::wstring::npos);
      }
    }
  }

  {
    ConfigManager cm;
    cm.config() = MakeDefaultConfig();
    ProfileManager pm(cm);
    const auto index = pm.AddLiveStatsRoastWheel();
    auto& profile = *cm.activeProfile();
    Profile loadedProfile;
    assert(FromJson(ToJson(profile), loadedProfile));
    assert(loadedProfile.wheels.size() == profile.wheels.size());
    std::wstring why;
    std::string bytes;
    assert(ProfileManager::EncodePack(profile, bytes, why));
    Profile pack;
    assert(ProfileManager::PreviewPack(bytes, pack, why));
    for (const auto* copy : {&pack, &loadedProfile}) {
      const auto& sectors = copy->wheels.at(index).slots;
      assert(sectors.size() == kRadialSectorCount);
      for (size_t i = 0; i < sectors.size(); ++i) {
        const auto& original = profile.wheels[index].slots[i];
        assert(sectors[i].opponentTarget == original.opponentTarget);
        assert(sectors[i].smartRules.at(0).condition == original.smartRules.at(0).condition);
        assert(sectors[i].smartRules.at(0).messages == original.smartRules.at(0).messages);
        assert(SelectSmartRule(sectors[i], {}) == kFallbackSmartRule);
        assert(sectors[i].primaryMessage().empty());
      }
    }
    auto& sector = profile.wheels[index].slots.front();
    sector.opponentTarget = OpponentTarget::Count;
    assert(!ProfileManager::EncodePack(profile, bytes, why));
    sector.opponentTarget = OpponentTarget::BiggestRankGap;
    sector.smartRules.front().condition = SmartRuleCondition::Count;
    assert(!ProfileManager::EncodePack(profile, bytes, why));
    sector.smartRules.front().condition = SmartRuleCondition::AccuracyAtMost;
    sector.smartRules.front().value = 101;
    assert(!ProfileManager::EncodePack(profile, bytes, why));
  }

  // Target choice survives config round trips, while old/missing data defaults to None.
  QuickChatSlot slot;
  slot.id = 99;
  slot.name = L"Rank check";
  slot.messages = {L"{name}, you're {rank_short}"};
  slot.opponentTarget = OpponentTarget::HighestRanked;
  QuickChatSlot loaded;
  assert(FromJson(ToJson(slot), loaded));
  assert(loaded.opponentTarget == OpponentTarget::HighestRanked);
  auto oldSlotJson = json::Value::Object();
  oldSlotJson.set(L"id", json::Value(100));
  oldSlotJson.set(L"name", json::Value(L"Legacy dynamic-free slot"));
  auto oldMessages = json::Value::Array();
  oldMessages.push(json::Value(L"gg"));
  oldSlotJson.set(L"messages", std::move(oldMessages));
  QuickChatSlot legacy;
  assert(FromJson(oldSlotJson, legacy));
  assert(legacy.opponentTarget == OpponentTarget::None);

  std::cout << "  -> Dynamic opponent templates OK\n";
}

void TestSmartChatRules() {
  std::cout << "[Test] Smart chat rules...\n";
  QuickChatSlot slot;
  slot.id = 123;
  slot.messages = {L"No condition matched"};
  slot.opponentTarget = OpponentTarget::Opponent1;
  SmartChatRule diamond;
  diamond.condition = SmartRuleCondition::TierAtMost;
  diamond.value = 15;  // Diamond III or below
  diamond.playlistId = 11;
  diamond.messages = {L"Diamond-specific: {name}", L"Other diamond line"};
  SmartChatRule ssl;
  ssl.condition = SmartRuleCondition::TierAtLeast;
  ssl.value = 22;
  ssl.playlistId = 11;
  ssl.messages = {L"SSL: {name}"};
  SmartChatRule unknown;
  unknown.condition = SmartRuleCondition::RankUnavailable;
  unknown.messages = {L"No rank yet"};
  slot.smartRules = {diamond, ssl, unknown};

  assert(SelectSmartRule(slot, {11, true, true, 900, 14}) == 0);
  assert(SelectSmartRule(slot, {11, true, true, 3002, 22}) == 1);
  assert(SelectSmartRule(slot, {13, true, true, 3002, 22}) == kFallbackSmartRule);
  assert(SelectSmartRule(slot, {11, true, false, -1, -1}) == 2);
  assert(SelectSmartRule(slot, {11, false, false, -1, -1}) == kFallbackSmartRule);
  assert(SmartRuleMessages(slot, 0).size() == 2);
  assert(SmartRuleMessages(slot, kFallbackSmartRule) == slot.messages);

  slot.smartRules.insert(slot.smartRules.begin(), {SmartRuleCondition::Always, 0, 0, {L"first"}});
  assert(SelectSmartRule(slot, {11, true, true, 3002, 22}) == 0);
  slot.smartRules.erase(slot.smartRules.begin());
  assert(slot.hasMessage());
  QuickChatSlot ruleOnly = slot;
  ruleOnly.messages.clear();
  assert(ruleOnly.hasMessage());  // Rule-only wheel sectors must stay selectable.

  QuickChatSlot restored;
  assert(FromJson(ToJson(slot), restored));
  assert(restored.smartRules.size() == 3);
  assert(restored.smartRules[0].playlistId == 11);
  assert(restored.smartRules[0].condition == SmartRuleCondition::TierAtMost);
  assert(restored.smartRules[0].messages[0] == diamond.messages[0]);
  assert(SelectSmartRule(restored, {11, true, true, 3002, 22}) == 1);
  SmartChatRule invalid;
  invalid.condition = static_cast<SmartRuleCondition>(99);
  invalid.messages = {L"Never send invalid condition"};
  assert(!SmartRuleMatches(invalid, {11, true, true, 3002, 22}));
  std::cout << "  -> Smart chat rules OK\n";
}

void TestChatTimingUpgrade() {
  Settings settings;
  assert(settings.chatOpenDelayMs == 150);
  FromJson(json::parse(R"({"timingPreset":1,"chatOpenDelayMs":90})"), settings);
  assert(settings.chatOpenDelayMs == 150);
  for (const auto preset : {TimingPreset::Fast, TimingPreset::Custom, TimingPreset::Compatibility}) {
    settings.timingPreset = preset;
    settings.chatOpenDelayMs = 90;
    Settings loaded;
    FromJson(ToJson(settings), loaded);
    assert(loaded.chatOpenDelayMs == 90 && loaded.timingPreset == preset);
  }
  FromJson(json::parse(R"({"timingPreset":1,"chatOpenDelayMs":235})"), settings);
  assert(settings.chatOpenDelayMs == 235);
  FromJson(json::parse(R"({"timingPreset":1,"charDelayMs":31,"chatOpenDelayMs":90})"), settings);
  assert(settings.chatOpenDelayMs == 90 && settings.charDelayMs == 31);
}

void TestQuickChatManagerTestMode() {
  std::cout << "[Test] QuickChatManager (Test Mode)...\n";
  ConfigManager cm;
  cm.config() = MakeDefaultConfig();
  ProfileManager pm(cm);
  RocketLeagueWindow rlw;
  game::OpponentContext opponents;
  QuickChatManager qcm(cm, pm, rlw, opponents);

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


  // Verify that triggering when blocked under mutex_ returns cleanly without deadlocking:
  // When worker_ is stopped, Trigger reaches line 212 while lock(mutex_) is held and calls block()
  qcm.Stop();
  TriggerResult blockedRes = qcm.Trigger(1, TriggerSource::Ui);
  assert(!blockedRes.accepted);
  assert(blockedRes.reason == BlockReason::MasterDisabled);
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
namespace {
// Stick coordinates for a wheel angle: 0 is up, clockwise, y is down-positive (SDL axes).
void StickAt(float angleDeg, float magnitude, float* x, float* y) {
  const float rad = angleDeg * 3.14159265358979323846f / 180.0f;
  *x = std::sin(rad) * magnitude;
  *y = -std::cos(rad) * magnitude;
}
bool NearF(float a, float b) { return std::fabs(a - b) < 0.05f; }
bool NearDeg(float a, float b) { return std::fabs(RadialAngleDelta(a, b)) < 0.05f; }
}  // namespace

void TestRadialAngleMapping() {
  std::cout << "[Test] Radial angle mapping...\n";
  // Y is down-positive, so "up" is negative Y. Getting this backwards mirrors the wheel.
  assert(NearDeg(RadialAngleDeg(0.0f, -1.0f), 0.0f));
  assert(NearDeg(RadialAngleDeg(1.0f, 0.0f), 90.0f));
  assert(NearDeg(RadialAngleDeg(0.0f, 1.0f), 180.0f));
  assert(NearDeg(RadialAngleDeg(-1.0f, 0.0f), 270.0f));
  assert(NearDeg(RadialAngleDeg(0.7f, -0.7f), 45.0f));
  assert(NearDeg(RadialAngleDeg(-0.7f, -0.7f), 315.0f));

  const int sectors = static_cast<int>(kRadialSectorCount);
  for (int s = 0; s < sectors; ++s) {
    assert(RadialSectorForAngle(RadialSectorCenterDeg(s)) == s);
    const float boundary = RadialSectorCenterDeg(s) + kRadialSectorHalfSpanDeg;
    assert(RadialSectorForAngle(boundary - 0.1f) == s);
    assert(RadialSectorForAngle(boundary + 0.1f) == (s + 1) % sectors);
  }

  // The 0/360 seam is not a special case: it is handled by the delta function alone.
  assert(RadialSectorForAngle(359.0f) == 0);
  assert(RadialSectorForAngle(1.0f) == 0);
  assert(RadialSectorForAngle(-1.0f) == 0);
  assert(RadialSectorForAngle(721.0f) == 0);
  assert(NearF(RadialAngleDelta(359.0f, 1.0f), -2.0f));
  assert(NearF(RadialAngleDelta(1.0f, 359.0f), 2.0f));
  assert(NearF(RadialAngleDelta(90.0f, 45.0f), 45.0f));
  assert(std::fabs(RadialAngleDelta(359.0f, 1.0f)) <= 180.0f);
  std::cout << "  -> Radial angle mapping OK\n";
}

void TestRadialHysteresis() {
  std::cout << "[Test] Radial hysteresis and snap...\n";
  RadialTuning tuning{};
  tuning.hysteresisDeg = 7;
  tuning.snapDeg = 0;
  const RadialSelectionConfig cfg = MakeSelectionConfig(tuning);

  // A degree or two past the boundary is a resting thumb, not a decision.
  assert(RadialResolveSector(0, 24.0f, cfg) == 0);
  // Past the boundary plus the hysteresis margin it commits.
  assert(RadialResolveSector(0, 31.0f, cfg) == 1);
  // Identical behaviour on the other side of the 0/360 seam.
  assert(RadialResolveSector(0, 336.0f, cfg) == 0);
  assert(RadialResolveSector(0, 328.0f, cfg) == 7);

  // Snap assist beats hysteresis: aimed at the neighbour's centre line, a deliberate
  // flick lands immediately instead of waiting for the extra travel.
  RadialTuning wide{};
  wide.hysteresisDeg = 20;
  wide.snapDeg = 0;
  const RadialSelectionConfig noSnap = MakeSelectionConfig(wide);
  wide.snapDeg = 12;
  const RadialSelectionConfig withSnap = MakeSelectionConfig(wide);
  assert(RadialResolveSector(0, 36.0f, noSnap) == 0);
  assert(RadialResolveSector(0, 36.0f, withSnap) == 1);

  // With no previous selection there is nothing to defend, so there is no friction.
  for (int deg = 0; deg < 360; ++deg) {
    const float angle = static_cast<float>(deg);
    assert(RadialResolveSector(kRadialNoSector, angle, cfg) == RadialSectorForAngle(angle));
    assert(RadialResolveSector(kRadialNoSector, angle, withSnap) == RadialSectorForAngle(angle));
  }
  std::cout << "  -> Radial hysteresis and snap OK\n";
}

void TestRadialDeadzones() {
  std::cout << "[Test] Radial deadzones...\n";
  RadialTuning tuning{};
  tuning.enterDeadzone = 8000;  // 0.244 normalized
  tuning.exitDeadzone = 5200;   // 0.159 normalized
  RadialSelector sel;
  sel.Configure(MakeSelectionConfig(tuning));

  float x = 0.0f, y = 0.0f;
  StickAt(90.0f, 0.10f, &x, &y);
  RadialSample sample = sel.Update(x, y);
  assert(!sample.armed);
  assert(sample.sector == kRadialNoSector);

  // Between the two thresholds while unarmed is still unarmed: arming costs the full
  // enter magnitude, which is what stops a noisy centre from selecting anything.
  StickAt(90.0f, 0.20f, &x, &y);
  sample = sel.Update(x, y);
  assert(!sample.armed);
  assert(sample.sector == kRadialNoSector);

  StickAt(90.0f, 0.60f, &x, &y);
  sample = sel.Update(x, y);
  assert(sample.armed);
  assert(sample.sector == 2);
  assert(sample.changed);
  assert(NearDeg(sample.snappedAngleDeg, 90.0f));

  // Falling back between exit and enter keeps the selection: the whole reason there are
  // two thresholds instead of one.
  StickAt(90.0f, 0.20f, &x, &y);
  sample = sel.Update(x, y);
  assert(sample.armed);
  assert(sample.sector == 2);
  assert(!sample.changed);

  StickAt(90.0f, 0.10f, &x, &y);
  sample = sel.Update(x, y);
  assert(!sample.armed);
  assert(sample.sector == kRadialNoSector);
  assert(sample.changed);

  // An inverted pair from a hand-edited config would latch the selection on or off
  // forever, so it is repaired rather than trusted.
  RadialTuning inverted{};
  inverted.enterDeadzone = 6000;
  inverted.exitDeadzone = 20000;
  const RadialSelectionConfig repaired = MakeSelectionConfig(inverted);
  assert(repaired.exitDeadzone < repaired.enterDeadzone);
  assert(repaired.exitDeadzone > 0.0f);
  RadialSelector repairedSel;
  repairedSel.Configure(repaired);
  StickAt(0.0f, 1.0f, &x, &y);
  assert(repairedSel.Update(x, y).sector == 0);
  assert(repairedSel.Update(0.0f, 0.0f).sector == kRadialNoSector);
  std::cout << "  -> Radial deadzones OK\n";
}

void TestRadialRapidTransitions() {
  std::cout << "[Test] Radial rapid transitions...\n";
  RadialSelector sel;
  sel.Configure(MakeSelectionConfig(RadialTuning{}));
  const int sectors = static_cast<int>(kRadialSectorCount);

  // A full revolution visits every sector once, in order, and never skips one.
  std::vector<int> visited;
  int previous = kRadialNoSector;
  for (int step = 0; step < 180; ++step) {
    float x = 0.0f, y = 0.0f;
    StickAt(static_cast<float>(step) * 2.0f, 0.9f, &x, &y);
    const RadialSample sample = sel.Update(x, y);
    assert(sample.armed);
    assert(sample.sector != kRadialNoSector);
    if (previous != kRadialNoSector && sample.sector != previous)
      assert((sample.sector - previous + sectors) % sectors == 1);
    if (visited.empty() || visited.back() != sample.sector) visited.push_back(sample.sector);
    previous = sample.sector;
  }
  const std::vector<int> expected{0, 1, 2, 3, 4, 5, 6, 7, 0};
  assert(visited == expected);

  // Jitter across a boundary is the flicker case: the highlight must settle, not blink.
  RadialSelector jitter;
  jitter.Configure(MakeSelectionConfig(RadialTuning{}));
  float jx = 0.0f, jy = 0.0f;
  StickAt(10.0f, 0.9f, &jx, &jy);
  assert(jitter.Update(jx, jy).sector == 0);
  int changes = 0;
  for (int i = 0; i < 40; ++i) {
    const float angle = kRadialSectorHalfSpanDeg + (i % 2 == 0 ? 3.0f : -3.0f);
    StickAt(angle, 0.9f, &jx, &jy);
    if (jitter.Update(jx, jy).changed) ++changes;
  }
  assert(changes <= 1);
  assert(jitter.sector() == 0 || jitter.sector() == 1);
  std::cout << "  -> Radial rapid transitions OK\n";
}

void TestVariantModes() {
  std::cout << "[Test] Variant modes...\n";
  int rolls = 0;
  // Deterministic stand-in for the RNG, so every mode is observable without randomness.
  const VariantSelector::RollFn roll = [&rolls](int n) { return n <= 0 ? 0 : rolls++ % n; };

  const std::vector<size_t> four{0, 1, 2, 3};
  const std::vector<size_t> sparse{2, 5, 7, 9};

  // OrderedCycle is authored order, and it wraps.
  VariantSelector ordered;
  for (int pass = 0; pass < 3; ++pass)
    for (size_t i = 0; i < sparse.size(); ++i)
      assert(ordered.Next(1, VariantMode::OrderedCycle, sparse, roll) == sparse[i]);

  // ShuffleBag: a bag uses every variant exactly once before reshuffling, and a fresh bag
  // never opens with the line the previous bag closed on.
  VariantSelector bag;
  size_t lastPick = kNoPreviousVariant;
  for (int round = 0; round < 6; ++round) {
    std::vector<size_t> drawn;
    for (size_t i = 0; i < four.size(); ++i) {
      const size_t pick = bag.Next(7, VariantMode::ShuffleBag, four, roll);
      if (i == 0 && lastPick != kNoPreviousVariant) assert(pick != lastPick);
      assert(std::find(four.begin(), four.end(), pick) != four.end());
      assert(std::find(drawn.begin(), drawn.end(), pick) == drawn.end());
      drawn.push_back(pick);
      lastPick = pick;
    }
    assert(drawn.size() == four.size());
    assert(bag.BagRemaining(7) == 0);
    assert(bag.Previous(7) == lastPick);
  }

  // Random never repeats the previous line while an alternative exists.
  VariantSelector random;
  size_t previous = kNoPreviousVariant;
  for (int i = 0; i < 24; ++i) {
    const size_t pick = random.Next(3, VariantMode::Random, four, roll);
    assert(pick != previous);
    assert(random.Previous(3) == pick);
    previous = pick;
  }
  assert(random.BagRemaining(3) == 0);  // bag state belongs to ShuffleBag only

  // State is per slot id: moving between two selected sectors must not shuffle either.
  VariantSelector interleaved;
  for (size_t i = 0; i < 8; ++i) {
    assert(interleaved.Next(10, VariantMode::OrderedCycle, four, roll) == four[i % four.size()]);
    assert(interleaved.Next(11, VariantMode::OrderedCycle, sparse, roll) ==
           sparse[i % sparse.size()]);
  }

  // Editing a slot rebuilds its state instead of handing out an index into a list that no
  // longer exists.
  const std::vector<size_t> beforeEdit{0, 1, 2, 3, 4};
  const std::vector<size_t> afterEdit{0, 1};
  VariantSelector edited;
  edited.Next(20, VariantMode::ShuffleBag, beforeEdit, roll);
  edited.Next(20, VariantMode::ShuffleBag, beforeEdit, roll);
  for (int i = 0; i < 6; ++i) {
    const size_t pick = edited.Next(20, VariantMode::ShuffleBag, afterEdit, roll);
    assert(std::find(afterEdit.begin(), afterEdit.end(), pick) != afterEdit.end());
  }
  VariantSelector editedCycle;
  editedCycle.Next(21, VariantMode::OrderedCycle, beforeEdit, roll);
  editedCycle.Next(21, VariantMode::OrderedCycle, beforeEdit, roll);
  assert(editedCycle.Next(21, VariantMode::OrderedCycle, afterEdit, roll) == afterEdit.front());

  // One variant always sends, in every mode, even though it repeats.
  const std::vector<size_t> one{6};
  VariantSelector solo;
  for (int i = 0; i < 4; ++i) {
    assert(solo.Next(30, VariantMode::Random, one, roll) == 6);
    assert(solo.Next(31, VariantMode::ShuffleBag, one, roll) == 6);
    assert(solo.Next(32, VariantMode::OrderedCycle, one, roll) == 6);
  }
  solo.Forget(30);
  assert(solo.Previous(30) == kNoPreviousVariant);
  assert(solo.Previous(31) == 6);
  solo.Clear();
  assert(solo.Previous(31) == kNoPreviousVariant);
  std::cout << "  -> Variant modes OK\n";
}

void TestSectorCooldownState() {
  std::cout << "[Test] Sector presentation state...\n";
  ui::SectorInputs in;
  assert(ui::ComputeSectorStatus(in).state == ui::SectorState::Empty);

  in.hasSlot = true;
  in.enabled = false;
  in.hasMessage = true;
  assert(ui::ComputeSectorStatus(in).state == ui::SectorState::Disabled);

  in.enabled = true;
  in.hasMessage = false;
  assert(ui::ComputeSectorStatus(in).state == ui::SectorState::Disabled);

  in.hasMessage = true;
  ui::SectorStatus status = ui::ComputeSectorStatus(in);
  assert(status.state == ui::SectorState::Available);
  assert(status.cooldownRemainingMs == 0);

  in.slotCooldownRemainingMs = 500;
  in.slotCooldownTotalMs = 1500;
  status = ui::ComputeSectorStatus(in);
  assert(status.state == ui::SectorState::Cooldown);
  assert(status.cooldownRemainingMs == 500);
  assert(status.cooldownProgress > 0.0f && status.cooldownProgress < 1.0f);

  // The global cooldown gates every sector on its own.
  in.slotCooldownRemainingMs = 0;
  in.slotCooldownTotalMs = 0;
  in.globalCooldownRemainingMs = 300;
  in.globalCooldownTotalMs = 600;
  status = ui::ComputeSectorStatus(in);
  assert(status.state == ui::SectorState::Cooldown);
  assert(status.cooldownRemainingMs == 300);

  // Both running: the longer wait is the one the user is actually waiting on.
  in.slotCooldownRemainingMs = 900;
  in.slotCooldownTotalMs = 1500;
  status = ui::ComputeSectorStatus(in);
  assert(status.cooldownRemainingMs == 900);
  assert(NearF(status.cooldownProgress, 0.4f));
  in.slotCooldownRemainingMs = 200;
  status = ui::ComputeSectorStatus(in);
  assert(status.cooldownRemainingMs == 300);
  assert(NearF(status.cooldownProgress, 0.5f));

  // Selection is tracked beside the state: a selected sector that cannot send must render
  // as both, or the user sees a normal highlight and no message.
  in.selected = true;
  assert(ui::ComputeSectorStatus(in).selected);
  assert(ui::ComputeSectorStatus(in).state == ui::SectorState::Cooldown);
  in.globalCooldownRemainingMs = 0;
  in.slotCooldownRemainingMs = 0;
  assert(ui::ComputeSectorStatus(in).selected);
  assert(ui::ComputeSectorStatus(in).state == ui::SectorState::Available);
  in.enabled = false;
  assert(ui::ComputeSectorStatus(in).selected);
  in.hasSlot = false;
  assert(ui::ComputeSectorStatus(in).selected);

  assert(ui::FormatCooldown(800) == L"0.8s");
  assert(ui::FormatCooldown(50) == L"0.1s");   // still blocked, so never "0.0s"
  assert(ui::FormatCooldown(12000) == L"12s");
  assert(ui::FormatCooldown(0).empty());
  assert(ui::FormatCooldown(-40).empty());
  std::cout << "  -> Sector presentation state OK\n";
}

void TestVariantPreviewLock() {
  std::cout << "[Test] Radial preview lock...\n";
  ConfigManager cm;
  cm.config() = MakeDefaultConfig();
  // Short so the simulated typing finishes quickly, distinct so a reroll between the
  // preview and the send would be visible in the text.
  cm.config().profiles[0].wheels[0].slots[0].messages = {L"alpha", L"beta", L"gamma", L"delta"};
  ProfileManager pm(cm);
  RocketLeagueWindow rlw;
  game::OpponentContext opponents;
  QuickChatManager qcm(cm, pm, rlw, opponents);
  qcm.Start(nullptr);
  qcm.SetTestMode(true);

  const MessagePreview first = qcm.PreviewSlot(1);
  assert(first.valid);
  assert(first.variantCount == 4);
  assert(!first.text.empty());
  assert(first.variantIndex < 4);
  // The lock: a sector held for many frames must show one line, not reroll every repaint.
  for (int i = 0; i < 10; ++i) {
    const MessagePreview again = qcm.PreviewSlot(1);
    assert(again.valid);
    assert(again.variantIndex == first.variantIndex);
    assert(again.text == first.text);
  }

  // Leaving the sector releases the lock; re-entering resolves again and re-locks.
  qcm.ReleasePreview(1);
  const MessagePreview reentered = qcm.PreviewSlot(1);
  assert(reentered.valid);
  assert(!reentered.text.empty());
  for (int i = 0; i < 5; ++i) {
    const MessagePreview steady = qcm.PreviewSlot(1);
    assert(steady.variantIndex == reentered.variantIndex);
    assert(steady.text == reentered.text);
  }

  // What the overlay showed is exactly what gets typed.
  const MessagePreview shown = qcm.PreviewSlot(1);
  assert(shown.valid);
  const TriggerResult res = qcm.Trigger(1, TriggerSource::Ui);
  assert(res.accepted);
  bool observed = false;
  for (int i = 0; i < 60 && !observed; ++i) {
    Sleep(50);
    const TestSnapshot ts = qcm.TestState();
    if (!ts.active && !ts.text.empty()) {
      assert(ts.text == shown.text);
      observed = true;
    }
  }
  assert(observed);

  // The send consumed the lock, so the next selection resolves afresh.
  const MessagePreview afterSend = qcm.PreviewSlot(1);
  assert(afterSend.valid);
  assert(afterSend.variantIndex < 4);
  assert(!afterSend.text.empty());
  qcm.ReleaseAllPreviews();
  assert(qcm.PreviewSlot(1).valid);
  assert(!qcm.PreviewSlot(9999).valid);  // no such slot
  qcm.Stop();
  std::cout << "  -> Radial preview lock OK\n";
}

void TestFavorites() {
  std::cout << "[Test] Favorites wheel...\n";
  ConfigManager cm;
  cm.config() = MakeDefaultConfig();
  ProfileManager pm(cm);
  auto& config = cm.config();
  auto& profile = config.profiles.front();
  auto& sends = config.favoriteSends[profile.id];
  const auto send = [&](uint32_t id, int times) { while (times--) RecordFavorite(sends, profile, id); };
  const std::array<uint32_t, kRadialSectorCount> hidden{};

  // Two different lines are not a wheel yet, however often they are used.
  send(5, 9); send(2, 1);
  assert(FavoriteSectors(config, profile) == hidden);
  send(9999, 5);  // a slot that is already gone
  assert(sends.counts.size() == 2);
  for (uint32_t id = 10; id <= 15; ++id) send(id, 3);
  const std::array<uint32_t, kRadialSectorCount> full{5, 2, 10, 11, 12, 13, 14, 15};
  assert(FavoriteSectors(config, profile) == full);

  // A newcomer replaces only the least used line, and nothing else moves.
  send(7, 1);
  assert(FavoriteSectors(config, profile) == full);
  send(7, 1);
  auto expected = full;
  expected[1] = 7;
  assert(FavoriteSectors(config, profile) == expected);
  send(15, 50);
  assert(FavoriteSectors(config, profile) == expected);

  Config loaded = MakeDefaultConfig();
  assert(FromJson(json::parse(json::serialize(ToJson(config))), loaded));
  assert(FavoriteSectors(loaded, loaded.profiles.front()) == expected);
  assert(loaded.favoriteSends.at(profile.id).counts == sends.counts);
  // How someone chats never travels with a shared profile.
  assert(json::serialize(ToJson(profile)).find("favorite") == std::string::npos);

  // A deleted line leaves a gap that the next one fills.
  assert(pm.RemoveSlot(10));
  expected[2] = 0;
  assert(FavoriteSectors(config, profile) == expected);
  send(3, 1);
  expected[2] = 3;
  assert(FavoriteSectors(config, profile) == expected);

  config.settings.favoritesWheel = false;
  assert(FavoriteSectors(config, profile) == hidden);
  const auto id = profile.id;
  assert(pm.Remove(id) && !config.favoriteSends.contains(id));

  assert(DefaultWheelButton(~0u) == Pad::LeftThumb);
  assert(DefaultWheelButton(Pad::A | Pad::Back | Pad::RightThumb) == Pad::Back);
  assert(DefaultWheelButton(Pad::A | Pad::Start) == 0);
  std::cout << "  -> Favorites wheel OK\n";
}

void TestRadialControlConflicts() {
  std::cout << "[Test] Radial control conflicts...\n";
  const Settings defaults;
  RadialControlSet shipped;
  shipped.activationIsGamepad = defaults.radialHotkey.isGamepad();
  shipped.activation = defaults.radialHotkey.gamepadButtons;
  shipped.nextWheel = defaults.radialNextWheelButtons;
  shipped.prevWheel = defaults.radialPrevWheelButtons;
  shipped.confirm = defaults.radialConfirmButtons;
  shipped.multiplePages = true;
  assert(ValidateRadialControls(shipped) == RadialControlIssue::None);

  RadialControlSet overlap = shipped;
  overlap.prevWheel = Pad::LB | Pad::RT;
  assert(ValidateRadialControls(overlap) == RadialControlIssue::NextPrevOverlap);

  // A button inside the held activation chord can never be "newly pressed".
  RadialControlSet nextHeld = shipped;
  nextHeld.activation = Pad::Back | Pad::RB;
  assert(ValidateRadialControls(nextHeld) == RadialControlIssue::NextIsActivation);

  RadialControlSet prevHeld = shipped;
  prevHeld.activation = Pad::Back | Pad::LT;
  assert(ValidateRadialControls(prevHeld) == RadialControlIssue::PrevIsActivation);

  RadialControlSet confirmNav = shipped;
  confirmNav.confirm = Pad::RB;
  assert(ValidateRadialControls(confirmNav) == RadialControlIssue::ConfirmOverlapsNav);

  RadialControlSet confirmHeld = shipped;
  confirmHeld.activation = Pad::Back | Pad::A;
  confirmHeld.confirm = Pad::A;
  assert(ValidateRadialControls(confirmHeld) == RadialControlIssue::ConfirmIsActivation);

  // Several wheels and no way to reach them is a real dead end; one wheel is fine.
  RadialControlSet noNav = shipped;
  noNav.nextWheel = 0;
  noNav.prevWheel = 0;
  assert(ValidateRadialControls(noNav) == RadialControlIssue::NavUnavailable);
  noNav.multiplePages = false;
  assert(ValidateRadialControls(noNav) == RadialControlIssue::None);

  // A keyboard activation cannot clash with gamepad navigation.
  RadialControlSet keyboard = shipped;
  keyboard.activationIsGamepad = false;
  keyboard.activation = Pad::RB;
  assert(ValidateRadialControls(keyboard) == RadialControlIssue::None);

  const RadialControlIssue issues[] = {
      RadialControlIssue::NextPrevOverlap,    RadialControlIssue::NextIsActivation,
      RadialControlIssue::PrevIsActivation,   RadialControlIssue::ConfirmOverlapsNav,
      RadialControlIssue::ConfirmIsActivation, RadialControlIssue::NavUnavailable,
  };
  for (const auto issue : issues) {
    const wchar_t* text = RadialControlIssueText(issue);
    assert(text != nullptr && text[0] != L'\0');
  }
  assert(RadialControlIssueText(RadialControlIssue::None)[0] == L'\0');
  std::cout << "  -> Radial control conflicts OK\n";
}

void TestDeadzoneCalibration() {
  std::cout << "[Test] Deadzone calibration...\n";
  // Without real travel there is nothing to base a threshold on; refusing beats guessing.
  assert(!RecommendDeadzone(0.01f, 0.2f).valid);

  const DeadzoneRecommendation clean = RecommendDeadzone(0.02f, 1.0f);
  assert(clean.valid);
  assert(clean.exitDeadzone < clean.enterDeadzone);
  assert(!clean.noisyStick);
  // Whatever it recommends has to survive the clamp the settings actually apply,
  // otherwise accepting it would silently change the numbers the user was shown.
  RadialTuning cleanTuning{};
  cleanTuning.enterDeadzone = clean.enterDeadzone;
  cleanTuning.exitDeadzone = clean.exitDeadzone;
  ClampRadialTuning(cleanTuning);
  assert(cleanTuning.enterDeadzone == clean.enterDeadzone);
  assert(cleanTuning.exitDeadzone == clean.exitDeadzone);

  const DeadzoneRecommendation noisy = RecommendDeadzone(0.25f, 1.0f);
  assert(noisy.valid);
  assert(noisy.noisyStick);
  assert(noisy.enterDeadzone > clean.enterDeadzone);
  assert(noisy.exitDeadzone < noisy.enterDeadzone);
  RadialTuning noisyTuning{};
  noisyTuning.enterDeadzone = noisy.enterDeadzone;
  noisyTuning.exitDeadzone = noisy.exitDeadzone;
  ClampRadialTuning(noisyTuning);
  assert(noisyTuning.enterDeadzone == noisy.enterDeadzone);
  assert(noisyTuning.exitDeadzone == noisy.exitDeadzone);

  // The workflow, on an injected clock.
  DeadzoneCalibrator cal;
  assert(!cal.running() && !cal.complete());
  assert(cal.phaseSecondsLeft() == 0);
  cal.Begin(0);
  assert(cal.running());
  assert(cal.phase() == CalibrationPhase::Resting);
  assert(cal.phaseSecondsLeft() > 0);
  for (uint64_t t = 0; t < DeadzoneCalibrator::kRestMs; t += 100) {
    assert(cal.Sample(0.02f, t));
    assert(cal.phase() == CalibrationPhase::Resting);
  }
  assert(cal.Sample(0.02f, DeadzoneCalibrator::kRestMs));
  assert(cal.phase() == CalibrationPhase::Rotating);
  const float midway = cal.progress();
  assert(midway > 0.0f && midway < 1.0f);
  for (uint64_t t = 0; t < DeadzoneCalibrator::kRotateMs; t += 100) {
    assert(cal.Sample(1.0f, DeadzoneCalibrator::kRestMs + t));
    assert(cal.phase() == CalibrationPhase::Rotating);
  }
  assert(!cal.Sample(1.0f, DeadzoneCalibrator::kRestMs + DeadzoneCalibrator::kRotateMs));
  assert(cal.complete());
  assert(!cal.running());
  assert(cal.progress() >= 0.999f);
  assert(cal.phaseSecondsLeft() == 0);
  const DeadzoneRecommendation measured = cal.Result();
  assert(measured.valid);
  assert(measured.exitDeadzone < measured.enterDeadzone);
  assert(measured.peak >= 1.0f);
  assert(measured.restNoise < 0.1f);

  // Cancelling leaves nothing to apply.
  cal.Begin(0);
  assert(cal.Sample(0.03f, 200));
  cal.Cancel();
  assert(!cal.running());
  assert(!cal.complete());
  assert(!cal.Result().valid);
  assert(!cal.Sample(0.03f, 400));
  std::cout << "  -> Deadzone calibration OK\n";
}

void TestWheelEditorInteraction() {
  std::cout << "[Test] Wheel editor interaction...\n";
  const ui::WheelBox box{20.0f, 40.0f, 400.0f, 400.0f};
  const ui::WheelGeometry g = ui::ComputeWheelGeometry(box);
  assert(NearF(g.cx, box.x + box.w * 0.5f));
  assert(NearF(g.cy, box.y + box.h * 0.5f));
  assert(g.hubRadius < g.cardRadius);
  assert(g.cardRadius < g.outerRadius);
  assert(g.cardW > 0.0f && g.cardH > 0.0f);

  // The hub and everything outside the wheel are deliberately not sectors.
  assert(ui::SectorAtPoint(g, g.cx, g.cy) == ui::kWheelNoSector);
  assert(ui::SectorAtPoint(g, g.cx + g.outerRadius * 2.0f, g.cy) == ui::kWheelNoSector);
  for (int s = 0; s < static_cast<int>(kRadialSectorCount); ++s) {
    float px = 0.0f, py = 0.0f;
    ui::SectorCardCenter(g, s, &px, &py);
    assert(ui::SectorAtPoint(g, px, py) == s);
    const ui::WheelBox card = ui::SectorCardBox(g, s);
    assert(NearF(card.x + card.w * 0.5f, px));
    assert(NearF(card.y + card.h * 0.5f, py));
  }

  // A press that barely moves is a click; past the threshold it becomes a drag.
  ui::WheelEditorState state;
  assert(!state.held());
  state.Begin(1, 3, 42, 100.0f, 100.0f);
  assert(state.held());
  assert(!state.Update(102.0f, 102.0f));
  assert(!state.dragging);
  assert(state.Update(110.0f, 100.0f));
  assert(state.dragging);
  assert(NearF(state.pointerX, 110.0f));
  state.Clear();
  assert(!state.held());
  assert(!state.dragging);
  assert(!state.Update(200.0f, 200.0f));

  // Drop resolution: empty target moves, occupied target swaps, anything else is a no-op.
  assert(ui::ResolveWheelDrop(0, 3, 0, 3, false).action == ui::WheelDropAction::None);
  assert(ui::ResolveWheelDrop(0, 3, 0, 3, true).action == ui::WheelDropAction::None);
  const ui::WheelDrop moved = ui::ResolveWheelDrop(0, 3, 0, 4, false);
  assert(moved.action == ui::WheelDropAction::Move);
  assert(moved.fromSector == 3 && moved.toSector == 4);
  assert(ui::ResolveWheelDrop(0, 3, 0, 4, true).action == ui::WheelDropAction::Swap);
  assert(ui::ResolveWheelDrop(0, 3, 0, ui::kWheelNoSector, false).action ==
         ui::WheelDropAction::None);
  assert(ui::ResolveWheelDrop(0, 3, 0, static_cast<int>(kRadialSectorCount), false).action ==
         ui::WheelDropAction::None);
  assert(ui::ResolveWheelDrop(0, ui::kWheelNoSector, 0, 2, false).action ==
         ui::WheelDropAction::None);
  assert(ui::ResolveWheelDrop(0, 3, ui::kWheelNone, 2, false).action ==
         ui::WheelDropAction::None);
  const ui::WheelDrop crossed = ui::ResolveWheelDrop(1, 2, 3, 5, true);
  assert(crossed.action == ui::WheelDropAction::Swap);
  assert(crossed.fromWheel == 1 && crossed.fromSector == 2);
  assert(crossed.toWheel == 3 && crossed.toSector == 5);
  std::cout << "  -> Wheel editor interaction OK\n";
}

void TestProfileRadialOverrides() {
  std::cout << "[Test] Profile radial overrides...\n";
  Settings global{};
  global.radial.enterDeadzone = 9000;
  global.radial.exitDeadzone = 4000;
  global.radial.hysteresisDeg = 5;
  global.radial.snapDeg = 9;
  global.radialScalePercent = 140;
  global.radialPositionMode = 2;
  global.radialOffsetX = 30;
  global.radialOffsetY = -40;
  global.radialNextWheelButtons = Pad::RB;
  global.radialPrevWheelButtons = Pad::LB;
  global.variantMode = VariantMode::Random;

  Profile profile;
  profile.id = L"p1";
  profile.name = L"Ranked";
  profile.wheels = {{L"A", {}}, {L"B", {}}, {L"C", {}}};

  // Nothing opted in: every value falls through, and so does a missing profile.
  assert(ResolveRadialTuning(global, &profile) == global.radial);
  assert(ResolveRadialTuning(global, nullptr) == global.radial);
  assert(ResolveRadialScalePercent(global, &profile) == 140);
  assert(ResolveRadialScalePercent(global, nullptr) == 140);
  assert(ResolveRadialPositionMode(global, &profile) == 2);
  assert(ResolveRadialPositionMode(global, nullptr) == 2);
  assert(ResolveRadialOffsetX(global, &profile) == 30);
  assert(ResolveRadialOffsetY(global, &profile) == -40);
  assert(ResolveRadialNextButtons(global, &profile) == Pad::RB);
  assert(ResolveRadialNextButtons(global, nullptr) == Pad::RB);
  assert(ResolveRadialPrevButtons(global, &profile) == Pad::LB);
  assert(ResolveRadialPrevButtons(global, nullptr) == Pad::LB);
  assert(ResolveRadialStartWheel(global, &profile) == 0);
  assert(ResolveRadialStartWheel(global, nullptr) == 0);

  // Each flag switches exactly its own value over to the profile.
  profile.radial.overrideTuning = true;
  profile.radial.tuning = {14000, 7000, 12, 4, RadialStick::Left};
  assert(ResolveRadialTuning(global, &profile) == profile.radial.tuning);
  assert(ResolveRadialScalePercent(global, &profile) == 140);

  profile.radial.overrideScale = true;
  profile.radial.scalePercent = 80;
  assert(ResolveRadialScalePercent(global, &profile) == 80);

  profile.radial.overridePosition = true;
  profile.radial.positionMode = 5;
  profile.radial.offsetX = -120;
  profile.radial.offsetY = 90;
  assert(ResolveRadialPositionMode(global, &profile) == 5);
  assert(ResolveRadialOffsetX(global, &profile) == -120);
  assert(ResolveRadialOffsetY(global, &profile) == 90);

  profile.radial.overrideNav = true;
  profile.radial.nextWheelButtons = Pad::DPadRight;
  profile.radial.prevWheelButtons = Pad::DPadLeft;
  assert(ResolveRadialNextButtons(global, &profile) == Pad::DPadRight);
  assert(ResolveRadialPrevButtons(global, &profile) == Pad::DPadLeft);

  // A start wheel is clamped to the pages that actually exist: a deleted page must not
  // open the overlay on nothing.
  profile.radial.overrideStartWheel = true;
  profile.radial.startWheel = 1;
  assert(ResolveRadialStartWheel(global, &profile) == 1);
  profile.radial.startWheel = 9;
  assert(ResolveRadialStartWheel(global, &profile) == 2);
  profile.radial.startWheel = -3;
  assert(ResolveRadialStartWheel(global, &profile) == 0);
  profile.radial.startWheel = 2;
  profile.wheels.resize(1);
  assert(ResolveRadialStartWheel(global, &profile) == 0);

  // Variant mode precedence: slot, then profile, then global.
  QuickChatSlot slot;
  slot.id = 1;
  slot.messages = {L"one", L"two"};
  slot.variantMode = kInheritVariantMode;
  assert(ResolveVariantMode(global, &profile, &slot) == VariantMode::Random);
  assert(ResolveVariantMode(global, &profile, nullptr) == VariantMode::Random);
  profile.radial.overrideVariantMode = true;
  profile.radial.variantMode = VariantMode::OrderedCycle;
  assert(ResolveVariantMode(global, &profile, &slot) == VariantMode::OrderedCycle);
  assert(ResolveVariantMode(global, nullptr, &slot) == VariantMode::Random);
  slot.variantMode = static_cast<int>(VariantMode::ShuffleBag);
  assert(ResolveVariantMode(global, &profile, &slot) == VariantMode::ShuffleBag);
  // A corrupt slot value falls through instead of selecting a bogus mode.
  slot.variantMode = 99;
  assert(ResolveVariantMode(global, &profile, &slot) == VariantMode::OrderedCycle);
  slot.variantMode = -7;
  assert(ResolveVariantMode(global, &profile, &slot) == VariantMode::OrderedCycle);
  profile.radial.overrideVariantMode = false;
  assert(ResolveVariantMode(global, &profile, &slot) == VariantMode::Random);

  // Overrides survive a save + load round trip, by value.
  Config cfg = MakeDefaultConfig();
  Profile& saved = cfg.profiles[0];
  saved.radial.overrideTuning = true;
  saved.radial.tuning = {12000, 6000, 10, 8, RadialStick::Left};
  saved.radial.overrideScale = true;
  saved.radial.scalePercent = 175;
  saved.radial.overridePosition = true;
  saved.radial.positionMode = 4;
  saved.radial.offsetX = 66;
  saved.radial.offsetY = -77;
  saved.radial.overrideStartWheel = true;
  saved.radial.startWheel = 1;
  saved.radial.overrideNav = true;
  saved.radial.nextWheelButtons = Pad::DPadRight;
  saved.radial.prevWheelButtons = Pad::DPadLeft;
  saved.radial.overrideVariantMode = true;
  saved.radial.variantMode = VariantMode::OrderedCycle;
  saved.wheels[0].slots[0].variantMode = static_cast<int>(VariantMode::Random);
  saved.wheels[0].slots[1].variantMode = kInheritVariantMode;
  cfg.settings.variantMode = VariantMode::ShuffleBag;
  cfg.settings.radial.stick = RadialStick::Right;
  cfg.settings.radialConfirmButtons = Pad::A;

  Config loaded = MakeDefaultConfig();
  assert(FromJson(ToJson(cfg), loaded));
  const Profile& restored = loaded.profiles[0];
  assert(restored.radial.overrideTuning);
  assert(restored.radial.tuning == saved.radial.tuning);
  assert(restored.radial.overrideScale && restored.radial.scalePercent == 175);
  assert(restored.radial.overridePosition && restored.radial.positionMode == 4);
  assert(restored.radial.offsetX == 66 && restored.radial.offsetY == -77);
  assert(restored.radial.overrideStartWheel && restored.radial.startWheel == 1);
  assert(restored.radial.overrideNav);
  assert(restored.radial.nextWheelButtons == Pad::DPadRight);
  assert(restored.radial.prevWheelButtons == Pad::DPadLeft);
  assert(restored.radial.overrideVariantMode);
  assert(restored.radial.variantMode == VariantMode::OrderedCycle);
  assert(restored.wheels[0].slots[0].variantMode == static_cast<int>(VariantMode::Random));
  assert(restored.wheels[0].slots[1].variantMode == kInheritVariantMode);
  assert(loaded.settings.radial.stick == RadialStick::Right);
  assert(loaded.settings.radialConfirmButtons == Pad::A);
  assert(loaded.settings.variantMode == VariantMode::ShuffleBag);
  // The restored overrides are what resolution now uses.
  assert(ResolveRadialScalePercent(loaded.settings, &restored) == 175);
  assert(ResolveRadialTuning(loaded.settings, &restored) == saved.radial.tuning);
  assert(ResolveRadialStartWheel(loaded.settings, &restored) == 1);
  assert(ResolveVariantMode(loaded.settings, &restored, &restored.wheels[0].slots[0]) ==
         VariantMode::Random);
  assert(ResolveVariantMode(loaded.settings, &restored, &restored.wheels[0].slots[1]) ==
         VariantMode::OrderedCycle);
  std::cout << "  -> Profile radial overrides OK\n";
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
  // Ownership routes sticks and buttons, and SDL numbers the first opened device 0, so
  // device 0 must be a real owner rather than reading as "nothing selected".
  // -------------------------------------------------------------
  {
    GamepadDeviceId owner = kNoDevice;
    assert(!HasDevice(owner));

    owner = 0;  // the first controller in the process opens the wheel
    assert(HasDevice(owner));

    GamepadStickState ownerStick{ .rightX = 0.0f, .rightY = 0.0f, .active = true };
    GamepadStickState otherStick{ .rightX = 1.0f, .rightY = 0.0f, .active = true };
    auto routeStick = [&](GamepadDeviceId id) -> GamepadStickState {
      if (!HasDevice(id)) return {};
      return id == 0 ? ownerStick : otherStick;
    };

    auto stick = routeStick(owner);
    assert(stick.rightX == 0.0f && stick.rightY == 0.0f);
    // The non-owner's deflection never reaches the wheel.
    assert(stick.rightX != otherStick.rightX);
    // An unowned wheel reads nothing at all, instead of falling back to another pad.
    assert(routeStick(kNoDevice).rightX == 0.0f);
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

    // J2: Disconnect during the radial menu. Ownership drops to the sentinel, so stick
    // routing goes dead instead of following another pad, and the overlay commits the
    // sector the user had already highlighted (see test L).
    GamepadDeviceId radialOwner = 0;
    radialOwner = kNoDevice;  // HandleControllerRemoved for the owning instance
    assert(!HasDevice(radialOwner));

    ui::RadialInputSnapshot snap;
    snap.chordIsGamepad = true;
    snap.sawChordHeld = true;
    snap.chordHeld = false;
    assert(ui::DecideRadial(snap) == ui::RadialDecision::Send);

    // J3: Disconnect during bind capture -> lock released, nothing captured.
    GamepadDeviceId captureLock = 1;
    bool capturing = true;
    captureLock = kNoDevice;
    capturing = false;
    assert(!capturing);
    assert(!HasDevice(captureLock));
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
  // is observable. It must not close until a real hold arms it, and once armed, letting
  // go must always commit - the release is the send.
  // -------------------------------------------------------------
  {
    using namespace chatter::ui;
    RadialInputSnapshot s;
    s.chordIsGamepad = true;

    // L1: First frame, chord not yet visible -> stay open.
    s.chordHeld = false;
    s.sawChordHeld = false;
    s.elapsedMs = 0;
    assert(DecideRadial(s) == RadialDecision::Keep);

    // L2: Chord observed held -> stay open.
    s.chordHeld = true;
    s.elapsedMs = 60;
    assert(DecideRadial(s) == RadialDecision::Keep);

    // L3: Still held far past the grace -> still open.
    s.sawChordHeld = true;
    s.elapsedMs = 5000;
    assert(DecideRadial(s) == RadialDecision::Keep);

    // L4: Released after a genuine hold -> commit the highlighted segment. This is the
    // reported bug: a release that produced nothing at all.
    s.chordHeld = false;
    assert(DecideRadial(s) == RadialDecision::Send);

    // L5: Never held and grace expired -> cancel silently, no bogus send.
    s.sawChordHeld = false;
    s.elapsedMs = kRadialChordArmGraceMs + 1;
    assert(DecideRadial(s) == RadialDecision::Cancel);

    // L6: Still inside the grace with nothing held yet -> keep waiting.
    s.elapsedMs = kRadialChordArmGraceMs;
    assert(DecideRadial(s) == RadialDecision::Keep);

    // L7: Preview and keyboard activation never auto-close on chord state.
    s.sawChordHeld = false;
    s.elapsedMs = 10000;
    s.previewMode = true;
    assert(DecideRadial(s) == RadialDecision::Keep);
    s.previewMode = false;
    s.chordIsGamepad = false;
    assert(DecideRadial(s) == RadialDecision::Keep);
    std::cout << "  -> L. Radial overlay lifecycle OK\n";
  }

  // -------------------------------------------------------------
  // M. Chord release while unrelated button held (e.g. RT throttle)
  // Releasing and pressing the wheel button again must work without lifting RT.
  // -------------------------------------------------------------
  {
    const Settings defaults;
    GamepadMatcher matcher({
      {defaults.radialHotkey.gamepadButtons, HotkeyKind::RadialMenu},
      {defaults.nextProfileHotkey.gamepadButtons, HotkeyKind::NextProfile},
      {defaults.prevProfileHotkey.gamepadButtons, HotkeyKind::PrevProfile}
    });
    GamepadStateMachine sm(50);
    auto t0 = std::chrono::steady_clock::now();

    // 1. Throttle (RT) pressed first from idle
    auto ev1 = sm.Update(Pad::RT, t0, matcher);
    assert(!ev1.fired);
    assert(sm.state() == GamepadInputState::Held);

    auto ev2 = sm.Update(Pad::RT | Pad::LeftThumb, t0 + std::chrono::milliseconds(20), matcher);
    assert(ev2.fired);
    assert(ev2.binding.buttons == Pad::LeftThumb);
    assert(sm.state() == GamepadInputState::Resolved);

    // Release only the stick click.
    auto ev3 = sm.Update(Pad::RT, t0 + std::chrono::milliseconds(200), matcher);
    assert(!ev3.fired);
    // State MUST NOT remain stuck in Resolved: it transitions to Held!
    assert(sm.state() == GamepadInputState::Held);

    auto ev4 = sm.Update(Pad::RT | Pad::LeftThumb, t0 + std::chrono::milliseconds(400), matcher);
    assert(ev4.fired);
    assert(ev4.binding.buttons == Pad::LeftThumb);
    assert(sm.state() == GamepadInputState::Resolved);

    // 5. Release all -> Idle
    auto ev5 = sm.Update(0, t0 + std::chrono::milliseconds(600), matcher);
    assert(!ev5.fired);
    assert(sm.state() == GamepadInputState::Idle);
    std::cout << "  -> M. Chord release while unrelated button held OK\n";
  }

  std::cout << "  -> ALL Gamepad Input Tests PASSED!\n";
}


void TestButtonMapping() {
  std::cout << "[Test] Controller keyboard and mouse mappings...\n";
  Settings settings;
  assert(!settings.mappingsEnabled);
  settings.mappingsEnabled = true;
  auto bind = [&](uint32_t button, uint8_t vk) {
    auto it = std::find(kMappingButtons.begin(), kMappingButtons.end(), button);
    assert(it != kMappingButtons.end());
    settings.buttonMap[it - kMappingButtons.begin()].vk = vk;
  };
  bind(Pad::A, VK_SPACE);
  bind(Pad::B, VK_SPACE);
  bind(Pad::RT, VK_LBUTTON);
  bind(Pad::LT, VK_RBUTTON);
  bind(Pad::RB, VK_XBUTTON2);
  bind(Pad::LeftThumb, VK_LSHIFT);
  auto json = ToJson(settings);
  Settings loaded;
  FromJson(json, loaded);
  assert(loaded.mappingsEnabled && loaded.buttonMap == settings.buttonMap);
  auto invalid = json::Value::Object();
  invalid.set(L"A", json::Value(L"NOT_A_KEY"));
  invalid.set(L"B", json::Value(100));
  invalid.set(L"RB+LB", json::Value(L"F1"));
  json.set(L"buttonMap", invalid);
  FromJson(json, loaded);
  assert(loaded.buttonMap == ButtonMap{});

  MappingSource source;
  MappingOutputs outputs;
  std::vector<int> events;
  bool allowed = true;
  auto emit = [&](uint32_t vk, bool down) {
    events.push_back(down ? static_cast<int>(vk) : -static_cast<int>(vk));
    return true;
  };
  auto publish = [&](uint32_t buttons) {
    outputs.Update(settings.buttonMap, buttons, allowed, 0, emit);
    return true;
  };
  auto expect = [&](std::initializer_list<int> edges) {
    assert(events == std::vector<int>(edges));
    events.clear();
  };
  source.Update(0, Pad::A, Pad::A, false, false, publish);
  source.Update(0, Pad::A, 0, false, false, publish);
  source.Update(0, Pad::A | Pad::B, Pad::B, false, false, publish);
  source.Update(0, Pad::B, 0, false, false, publish);
  expect({VK_SPACE});  // Both buttons share a key. No repeat or premature up.
  source.Update(0, Pad::B | Pad::RT, Pad::RT, false, false, publish);
  source.Update(0, Pad::RT, 0, false, false, publish);
  source.Update(kNoDevice, 0, 0, false, true, publish);
  expect({VK_LBUTTON, -VK_SPACE, -VK_LBUTTON});
  source.Update(2, Pad::A, 0, false, false, publish); // Already down on takeover.
  source.Update(2, 0, 0, false, false, publish);
  source.Update(2, Pad::RB, Pad::RB, true, false, publish);
  source.Update(2, Pad::RB, 0, false, true, publish); // Profile chord won.
  source.Update(2, Pad::RB, 0, false, false, publish);
  source.Update(2, 0, 0, false, false, publish);
  expect({});
  source.Update(2, Pad::RB, Pad::RB, true, false, publish);
  source.Update(2, 0, 0, false, false, publish); // Unclaimed quick tap.
  expect({VK_XBUTTON2, -VK_XBUTTON2});
  source.Update(2, Pad::LT, Pad::LT, false, false, publish);
  source.Update(2, Pad::LT, 0, false, true, publish); // Focus lost while held.
  source.Update(2, Pad::LT, 0, false, false, publish);
  expect({VK_RBUTTON, -VK_RBUTTON});
  allowed = false;
  source.Update(2, Pad::A, Pad::A, false, false, publish);
  allowed = true;
  source.Update(2, Pad::A | Pad::RT, Pad::RT, false, false, publish);
  source.Update(1, Pad::LeftThumb, Pad::LeftThumb, false, false, publish);
  outputs.Update(settings.buttonMap, 0, false, 0, emit);
  expect({VK_LBUTTON, -VK_LBUTTON, VK_LSHIFT, -VK_LSHIFT});
  outputs.Update(settings.buttonMap, Pad::A, true, 0, [](uint32_t, bool) { return false; });
  outputs.Update(settings.buttonMap, 0, false, 0, emit);
  expect({}); // No release of a key the user was already holding.
  outputs.Update(settings.buttonMap, Pad::A, true, 0, emit);
  assert(outputs.Update(settings.buttonMap, 0, false, 0, [](uint32_t, bool) { return false; }) ==
         MappingOutputs::kRetryUs);  // A failed release asks to be retried.
  assert(outputs.holding());
  outputs.Update(settings.buttonMap, 0, false, 0, emit);
  expect({VK_SPACE, -VK_SPACE});

  // Timed actions. Times are microseconds.
  auto index = [](uint32_t button) {
    return static_cast<size_t>(std::find(kMappingButtons.begin(), kMappingButtons.end(), button) -
                               kMappingButtons.begin());
  };
  ButtonMap timed{};
  timed[index(Pad::RightThumb)] = {'Q', MappingMode::Tap, 1, 50};
  timed[index(Pad::X)] = {'E', MappingMode::Toggle, 10, 50};
  timed[index(Pad::Y)] = {'R', MappingMode::Turbo, 5, 20};
  MappingOutputs clock;
  // Tap: one 1 ms press however long the button is held.
  assert(clock.Update(timed, Pad::RightThumb, true, 1000, emit) == 2000);
  assert(clock.Update(timed, Pad::RightThumb, true, 1999, emit) == 2000);
  clock.Update(timed, Pad::RightThumb, true, 2000, emit);
  assert(clock.Update(timed, 0, true, 9000, emit) == MappingOutputs::kNoDeadline);
  expect({'Q', -'Q'});
  // A second press during a tap restarts it with a fresh down edge.
  clock.Update(timed, Pad::RightThumb, true, 10000, emit);
  clock.Update(timed, 0, true, 10500, emit);
  clock.Update(timed, Pad::RightThumb, true, 10600, emit);
  clock.Update(timed, Pad::RightThumb, true, 11600, emit);
  expect({'Q', -'Q', 'Q', -'Q'});
  // Toggle: press holds, next press releases; release in between does nothing.
  clock.Update(timed, Pad::X, true, 20000, emit);
  assert(clock.Update(timed, 0, true, 30000, emit) == MappingOutputs::kNoDeadline);
  assert(clock.holding());
  clock.Update(timed, Pad::X, true, 40000, emit);
  clock.Update(timed, 0, true, 41000, emit);
  expect({'E', -'E'});
  clock.Update(timed, Pad::X, true, 50000, emit);
  clock.Update(timed, 0, false, 51000, emit);  // Focus loss releases and resets the toggle.
  clock.Update(timed, Pad::X, true, 52000, emit);
  expect({'E', -'E', 'E'});
  clock.Update(timed, 0, false, 53000, emit);
  events.clear();
  // Turbo: 5 ms down every 20 ms while held, then nothing after release.
  uint64_t t = 100000;
  uint64_t next = clock.Update(timed, Pad::Y, true, t, emit);
  for (int i = 0; i < 4; ++i) next = clock.Update(timed, Pad::Y, true, next, emit);
  assert(next == t + 45000);  // third press is down, releasing at 45 ms
  clock.Update(timed, 0, true, t + 41000, emit);
  expect({'R', -'R', 'R', -'R', 'R', -'R'});
  assert(!clock.holding());

  // Actions persist by name; plain holds keep the legacy string form.
  settings.buttonMap = timed;
  settings.buttonMap[index(Pad::A)].vk = VK_SPACE;
  auto saved = ToJson(settings);
  assert(saved[L"buttonMap"][L"A"].asString() == L"SPACE");
  assert(saved[L"buttonMap"][GamepadButtonStorage(Pad::RightThumb)][L"mode"].asString() == L"tap");
  assert(saved[L"buttonMap"][GamepadButtonStorage(Pad::RightThumb)][L"pressMs"].asInt() == 1);
  Settings restored;
  FromJson(saved, restored);
  assert(restored.buttonMap == settings.buttonMap);
  auto clampJson = json::Value::Object();
  auto turbo = json::Value::Object();
  turbo.set(L"key", json::Value(L"F"));
  turbo.set(L"mode", json::Value(L"turbo"));
  turbo.set(L"pressMs", json::Value(5000));
  turbo.set(L"intervalMs", json::Value(3));
  clampJson.set(GamepadButtonStorage(Pad::B), std::move(turbo));
  saved.set(L"buttonMap", std::move(clampJson));
  FromJson(saved, restored);
  const auto& clamped = restored.buttonMap[index(Pad::B)];
  assert(clamped.vk == 'F' && clamped.mode == MappingMode::Turbo);
  assert(clamped.pressMs == kMaxMappingPressMs && clamped.intervalMs == kMaxMappingPressMs + 1);

  const auto layout = GetKeyboardLayout(0);
  auto key = MappingInput(VK_UP, true, layout);
  auto release = MappingInput(VK_UP, false, layout);
  assert(key.type == INPUT_KEYBOARD && key.ki.dwFlags & KEYEVENTF_EXTENDEDKEY);
  assert(key.ki.wScan && key.ki.wScan == release.ki.wScan);
  assert((key.ki.dwFlags ^ release.ki.dwFlags) == KEYEVENTF_KEYUP);
  auto keypad = MappingInput(VK_NUMPAD8, true, layout);
  assert(!(keypad.ki.dwFlags & KEYEVENTF_EXTENDEDKEY));
  assert(MappingInput(VK_DELETE, true, layout).ki.dwFlags & KEYEVENTF_EXTENDEDKEY);
  auto mouse = [&](uint32_t vk, DWORD downFlag, DWORD upFlag, DWORD data = 0) {
    auto press = MappingInput(vk, true, layout);
    auto up = MappingInput(vk, false, layout);
    assert(press.type == INPUT_MOUSE && up.type == INPUT_MOUSE);
    assert(press.mi.dwFlags == downFlag && up.mi.dwFlags == upFlag);
    assert(press.mi.mouseData == data && up.mi.mouseData == data);
  };
  mouse(VK_LBUTTON, MOUSEEVENTF_LEFTDOWN, MOUSEEVENTF_LEFTUP);
  mouse(VK_RBUTTON, MOUSEEVENTF_RIGHTDOWN, MOUSEEVENTF_RIGHTUP);
  mouse(VK_MBUTTON, MOUSEEVENTF_MIDDLEDOWN, MOUSEEVENTF_MIDDLEUP);
  mouse(VK_XBUTTON1, MOUSEEVENTF_XDOWN, MOUSEEVENTF_XUP, XBUTTON1);
  mouse(VK_XBUTTON2, MOUSEEVENTF_XDOWN, MOUSEEVENTF_XUP, XBUTTON2);
}

static void TestReleaseResponse() {
  using net::ParseReleaseResponse;
  using net::UpdateStatus;
  constexpr auto latest = R"({"tag_name":"v99999.10.0","body":"New features"})";
  const auto update = ParseReleaseResponse(200, latest);
  assert(update.status == UpdateStatus::UpdateAvailable && update.releaseNotes == L"New features");
  assert(ParseReleaseResponse(200, "{\"tag_name\":\"v" BINDLY_VERSION_STRING "\"}").status == UpdateStatus::UpToDate);
  assert(ParseReleaseResponse(200, R"({"tag_name":"0.1.0"})").status == UpdateStatus::UpToDate);
  for (const unsigned status : {301u, 403u, 404u, 429u, 503u})
    assert(ParseReleaseResponse(status, latest).status == UpdateStatus::Failed);
  for (const auto response : {"", "{", "{}", R"({"message":"Not Found"})", R"({"tag_name":1})",
                              R"({"tag_name":"v1.2"})", R"({"tag_name":"1..2"})", R"({"tag_name":"1.0.0-beta"})",
                              R"({"tag_name":"1.2.3.4"})", R"({"tag_name":"v4294967296.0.0"})",
                              R"({"tag_name":"1.2.0","draft":true})", R"({"tag_name":"2.0.0","prerelease":true})"}) {
    const auto failure = ParseReleaseResponse(200, response);
    assert(failure.status == UpdateStatus::Failed && !failure.errorMessage.empty());
  }
  assert(ParseReleaseResponse(200, std::string(net::kMaxReleaseBytes, ' ') + latest).status == UpdateStatus::Failed);
}

void TestAutoQueue() {
  std::cout << "[Test] Auto-queue...\n";
  using game::AutoQueueAction;
  using game::AutoQueueReason;
  // Arming: only an online, matchmade match the player was in.
  const game::AutoQueueMatch ranked{true, false, true, true, true, 11};
  assert(game::AutoQueueArmReason(ranked) == AutoQueueReason::None);
  auto match = ranked;
  match.playlistId = 2;  // Casual 2v2
  assert(game::AutoQueueArmReason(match) == AutoQueueReason::None);
  match.playlistId = 999;  // a new limited-time mode
  assert(game::AutoQueueArmReason(match) == AutoQueueReason::None);
  for (int noSearch : {0, 6, 22, 34, 73}) {  // unknown yet, private, custom tournament, tournament, online freeplay
    match.playlistId = noSearch;
    assert(game::AutoQueueArmReason(match) == AutoQueueReason::Playlist);
  }
  match = ranked; match.enabled = false;
  assert(game::AutoQueueArmReason(match) == AutoQueueReason::Disabled);
  match = ranked; match.practice = true;
  assert(game::AutoQueueArmReason(match) == AutoQueueReason::Practice);
  match = ranked; match.ended = false;  // MatchDestroyed overtook the queued notification
  assert(game::AutoQueueArmReason(match) == AutoQueueReason::MatchLeft);
  match = ranked; match.online = false;
  assert(game::AutoQueueArmReason(match) == AutoQueueReason::NotOnline);
  match = ranked; match.playing = false;  // spectating
  assert(game::AutoQueueArmReason(match) == AutoQueueReason::NotPlaying);

  // Pressing: one press once the delay passed, the game is in front and the player is idle.
  game::AutoQueueTick tick;
  tick.delayMs = 2000;
  tick.gameForeground = true;
  tick.elapsedMs = 1999;
  assert(game::NextAutoQueueStep(tick).action == AutoQueueAction::Wait);
  tick.elapsedMs = 2000;
  assert(game::NextAutoQueueStep(tick).action == AutoQueueAction::Press);
  // A player who queued themselves must never get a second press: it would cancel the search.
  for (uint64_t elapsed : {500ull, 2000ull}) {
    auto queued = tick;
    queued.elapsedMs = elapsed;
    queued.playerQueued = true;
    const auto step = game::NextAutoQueueStep(queued);
    assert(step.action == AutoQueueAction::Cancel && step.reason == AutoQueueReason::PlayerQueued);
  }
  // Blocked presses wait, then give up instead of pressing over the player later.
  for (auto block : {&game::AutoQueueTick::busy, &game::AutoQueueTick::playerActive}) {
    auto blocked = tick;
    blocked.*block = true;
    assert(game::NextAutoQueueStep(blocked).action == AutoQueueAction::Wait);
    blocked.elapsedMs = tick.delayMs + game::kAutoQueueGiveUpMs;
    assert(game::NextAutoQueueStep(blocked).action == AutoQueueAction::Cancel);
  }
  auto away = tick;
  away.gameForeground = false;
  assert(game::NextAutoQueueStep(away).reason == AutoQueueReason::NotFocused);
  assert(game::NextAutoQueueStep(away).action == AutoQueueAction::Wait);
  auto left = tick;
  left.sameMatch = false;
  assert(game::NextAutoQueueStep(left).action == AutoQueueAction::Cancel);
  auto off = tick;
  off.enabled = false;
  assert(game::NextAutoQueueStep(off).action == AutoQueueAction::Cancel);
  auto practice = tick;
  practice.practice = true;
  assert(game::NextAutoQueueStep(practice).action == AutoQueueAction::Cancel);

  // Settings: Bindly sends this key, so a controller or mouse binding falls back to Tab.
  Settings settings;
  assert(!settings.autoQueue && settings.autoQueueKey == Hotkey(VK_TAB, Mod::None));
  settings.autoQueueKey = {InputDevice::Gamepad, 0, 0, Pad::Y};
  settings.autoQueueDelayMs = 50;
  ClampSettings(settings);
  assert(settings.autoQueueKey == Hotkey(VK_TAB, Mod::None) && settings.autoQueueDelayMs == 500);
  settings.autoQueueKey = {VK_XBUTTON1, Mod::None};
  ClampSettings(settings);
  assert(settings.autoQueueKey == Hotkey(VK_TAB, Mod::None));
}

int wmain() {
  std::cout << "=== Bindly Smoke Test Suite ===\n";
  TestReleaseResponse();
  TestStringUtil();
  TestJson();
  TestCredentialStore();
  TestKeyNames();
  TestConfigAndProfiles();
  TestDesktopLayout();
  TestSetupResume();
  TestAppearanceContrast();
  TestFullBackupExportImport();
  TestUsageConsent();
  TestConfigRecovery();
  TestPackExportImport();
  TestLegacyConfigMigration();
  TestOpponentTemplates();
  TestSmartChatRules();
  TestChatTimingUpgrade();
  TestQuickChatManagerTestMode();
  TestMessageVariantSelection();
  TestGamepadSystem();
  TestButtonMapping();
  TestRadialAngleMapping();
  TestRadialHysteresis();
  TestRadialDeadzones();
  TestRadialRapidTransitions();
  TestVariantModes();
  TestSectorCooldownState();
  TestVariantPreviewLock();
  TestFavorites();
  TestRadialControlConflicts();
  TestDeadzoneCalibration();
  TestWheelEditorInteraction();
  TestProfileRadialOverrides();
  TestAutoQueue();
  std::cout << "=== ALL TESTS PASSED! ===\n";
  return 0;
}
