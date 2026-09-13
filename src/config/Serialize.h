// Chatter - Config <-> JSON mapping.
#pragma once

#include "config/Model.h"
#include "core/Json.h"

namespace chatter {

json::Value ToJson(const Hotkey& hk);          // string, e.g. "CTRL+1" ("" when unbound)
json::Value ToJson(const QuickChatSlot& slot);
json::Value ToJson(const Profile& profile);    // {"kind":"chatter.profile", ...}
json::Value ToJson(const Settings& settings);
json::Value ToJson(const Config& config);

// All readers are tolerant: unknown fields are ignored, missing fields keep the value
// already present in the output object (so pass in a default-constructed instance).
void FromJson(const json::Value& v, Hotkey& out);
bool FromJson(const json::Value& v, QuickChatSlot& out);
bool FromJson(const json::Value& v, Profile& out);
void FromJson(const json::Value& v, Settings& out);
bool FromJson(const json::Value& v, Config& out);

// Clamps every numeric setting into a safe range and repairs invalid enum values.
// Called after loading and whenever the UI edits a value.
void ClampSettings(Settings& s);
// Repairs a profile: unique slot ids, bounded name/message length, valid channel.
void SanitizeProfile(Profile& p);

}  // namespace chatter
