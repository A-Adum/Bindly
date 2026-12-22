// Chatter - filesystem paths and crash-safe file writes.
#pragma once

#include <string>
#include <string_view>
#include <vector>

namespace chatter {

// %APPDATA%\Chatter  (created on demand). Falls back to the executable directory.
const std::wstring& AppDataDir();
// %APPDATA%\Chatter\config.json
std::wstring ConfigPath();
// %APPDATA%\Chatter\profiles  (export/import default location)
std::wstring ProfilesDir();
// %APPDATA%\Chatter\chatter.log
std::wstring LogPath();
// %APPDATA%\Chatter\templates  (reusable single-wheel documents). The directory is only
// created when a template is written, so a fresh install has nothing to clean up.
std::wstring WheelTemplateDir();
// Base names (no ".json") of the wheel templates on disk, sorted; empty when there are none.
std::vector<std::wstring> ListWheelTemplates();

std::wstring ExecutablePath();
std::wstring ExecutableDir();

bool FileExists(const std::wstring& path);
bool EnsureDirectory(const std::wstring& path);

// Binary assets are size-limited before allocation. Replacements keep no .bak.
bool ReadBinaryFile(const std::wstring& path, std::string& bytes, size_t maxBytes,
                    std::wstring* error = nullptr);
bool WriteBinaryFileAtomic(const std::wstring& path, std::string_view bytes);

// Strict UTF-8, at most 16 MiB. Failure clears utf8Out and optionally explains why.
bool ReadTextFile(const std::wstring& path, std::string& utf8Out, std::wstring* error = nullptr);

// Atomic replace: writes a unique sibling "<path>.tmp.<pid>.<sequence>" and flushes
// it, keeps the previous file as "<path>.bak", then ReplaceFileW/MoveFileExW into
// place. Failure never substitutes a partial write. All writes require valid UTF-8
// and are limited to 16 MiB; detailed failure is returned through error.
bool WriteTextFileAtomic(const std::wstring& path, std::string_view utf8, std::wstring* error);

// Plain (non-atomic) write, used for exports where a partial file is harmless.
bool WriteTextFile(const std::wstring& path, std::string_view utf8, std::wstring* error);

}  // namespace chatter
