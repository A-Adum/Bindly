#include "net/UpdateChecker.h"

#include <windows.h>
#include <cassert>
#include <filesystem>

#include "core/PathUtil.h"

using namespace chatter;
using net::ParseReleaseResponse;
using net::UpdateChecker;
using net::UpdateStatus;

static std::string Release(const std::string& asset) {
  return R"({"tag_name":"v99999.10.0","body":"","assets":[{"name":"LICENSE","state":"uploaded","size":1,"digest":"sha256:)" +
         std::string(64, 'b') + "\"}," + asset + "]}";
}

static std::string Asset(const std::string& digest, const char* size = "5", const char* state = "uploaded") {
  return R"({"name":"Chatter.exe","state":")" + std::string(state) + R"(","size":)" + size +
         R"(,"digest":")" + digest + "\"}";
}

static void TestReleaseAsset() {
  const std::string good = "sha256:" + std::string(64, 'a');
  const auto info = ParseReleaseResponse(200, Release(Asset(good)));
  assert(info.status == UpdateStatus::UpdateAvailable && info.latestVersion == L"99999.10.0");
  assert(info.size == 5 && info.sha256 == std::string(64, 'a'));
  // Without a trustworthy checksum the update is still reported, but only the release page is offered.
  for (const auto& asset : {Asset(""), Asset("sha256:abc"), Asset("sha512:" + std::string(64, 'a')),
                            Asset("sha256:" + std::string(64, 'g')), Asset(good, "0"), Asset(good, "-5"),
                            Asset(good, "999999999999"), Asset(good, "5", "starter"), std::string("null")}) {
    const auto other = ParseReleaseResponse(200, Release(asset));
    assert(other.status == UpdateStatus::UpdateAvailable && other.sha256.empty());
  }
}

static std::string Read(const std::wstring& path) {
  std::string bytes;
  return ReadBinaryFile(path, bytes, 1024) ? bytes : "<missing>";
}

static void TestInstall() {
  const auto dir = std::filesystem::temp_directory_path() / (L"bindly-update-" + std::to_wstring(GetCurrentProcessId()));
  std::filesystem::create_directories(dir);
  const std::wstring exe = (dir / L"My Bindly.exe").wstring();
  const std::wstring staged = exe + L".update", old = exe + L".old";

  // SHA-256 of "MZnew".
  std::string digest = UpdateChecker::Sha256("MZnew");
  assert(UpdateChecker::Sha256("abc") == "ba7816bf8f01cfea414140de5dae2223b00361a396177a9cb410ff61f20015ad");
  assert(WriteBinaryFileAtomic(staged, "MZnew"));
  assert(UpdateChecker::Verified(staged, 5, digest));
  assert(!UpdateChecker::Verified(staged, 6, digest));
  assert(!UpdateChecker::Verified(staged, 5, std::string(64, 'a')));
  assert(!UpdateChecker::Verified(dir / L"none", 5, digest));
  assert(WriteBinaryFileAtomic(staged, "<html"));
  assert(!UpdateChecker::Verified(staged, 5, UpdateChecker::Sha256("<html")));  // not an executable

  // A missing download must leave the working program in place.
  assert(WriteBinaryFileAtomic(exe, "MZold"));
  std::filesystem::remove(staged);
  assert(!UpdateChecker::SwapExecutable(exe) && Read(exe) == "MZold");

  // A leftover from an earlier update is replaced, and a failed launch restores the old program.
  assert(WriteBinaryFileAtomic(staged, "MZnew") && WriteBinaryFileAtomic(old, "MZancient"));
  assert(UpdateChecker::SwapExecutable(exe) && Read(exe) == "MZnew" && Read(old) == "MZold");
  assert(UpdateChecker::RestoreExecutable(exe) && Read(exe) == "MZold" && !FileExists(old));
  std::filesystem::remove_all(dir);
}

int main() {
  TestReleaseAsset();
  TestInstall();
}
