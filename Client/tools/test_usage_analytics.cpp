#include "net/UsageAnalytics.h"

#include <cassert>
#include <filesystem>
#include <vector>

#include "app/Version.h"
#include "config/Model.h"
#include "core/Json.h"
#include "core/PathUtil.h"

namespace {
std::mutex mutex;
std::condition_variable received;
std::vector<chatter::json::Value> reports;
std::chrono::sys_days today;
bool acknowledge = true;
bool hold = false;

void WaitForReport(size_t count) {
  std::unique_lock lock(mutex);
  assert(received.wait_for(lock, std::chrono::seconds(5), [count] { return reports.size() >= count; }));
}
}  // namespace

namespace chatter {
// A held send stays open until consent is revoked. An unacknowledged one returns
// as it would on a disconnected machine.
bool PostUsage(std::string body, HANDLE cancel, DWORD timeout) {
  std::unique_lock lock(mutex);
  reports.push_back(json::parse(body));
  const bool held = std::exchange(hold, false), stored = acknowledge && !held;
  received.notify_one();
  lock.unlock();
  if (held) assert(WaitForSingleObject(cancel, timeout) == WAIT_OBJECT_0);
  return stored;
}

std::chrono::sys_days UsageToday() {
  std::lock_guard lock(mutex);
  return today;
}
}  // namespace chatter

int main(int argc, char**) {
  using namespace chatter;
  using namespace std::chrono_literals;
  const auto path = std::filesystem::temp_directory_path() /
      (L"Bindly-Usage-Day-" + std::to_wstring(GetCurrentProcessId()) + L".txt");
  std::filesystem::remove(path);
  auto& usage = UsageAnalytics::Get();

  // One report on a given date: which periods does it claim?
  auto claims = [&](std::chrono::year_month_day date, bool stored) {
    size_t before;
    {
      std::lock_guard lock(mutex);
      today = date;
      acknowledge = stored;
      before = reports.size();
    }
    usage.SetEnabled(true, path.wstring());
    usage.Observe(false, false, false, false, 1, 1, 1);
    WaitForReport(before + 1);
    usage.SetEnabled(false);
    std::lock_guard lock(mutex);
    const auto& report = reports.back();
    return std::string(report[L"newDay"].asBool() ? "D" : "") + (report[L"newWeek"].asBool() ? "W" : "") +
           (report[L"newMonth"].asBool() ? "M" : "");
  };
  auto saved = [&] {
    std::string text;
    assert(ReadTextFile(path.wstring(), text));
    return text;
  };

  if (argc > 1) {
    assert(claims(2026y / 12 / 30, false) == "DWM");  // a new install that starts offline
    assert(claims(2026y / 12 / 30, true) == "DWM");
    assert(claims(2026y / 12 / 30, true) == "");
    usage.Shutdown();
    assert(saved() == "2026-12-30");
    std::filesystem::remove(path);
    return 0;
  }

  assert(WriteTextFile(path.wstring(), "2026-12-30", nullptr));  // a Wednesday, from an earlier run
  assert(claims(2026y / 12 / 30, true) == "");
  assert(claims(2026y / 12 / 31, false) == "D");
  assert(claims(2026y / 12 / 31, true) == "D");  // claimed again until the server confirms
  assert(claims(2026y / 12 / 31, true) == "");
  assert(claims(2027y / 1 / 1, true) == "DM");   // the week continues across New Year
  assert(claims(2027y / 1 / 3, true) == "D");
  assert(claims(2027y / 1 / 4, true) == "DW");   // Monday
  assert(claims(2027y / 2 / 1, true) == "DWM");
  assert(claims(2028y / 2 / 1, true) == "DWM");  // the same month a year later
  assert(claims(2028y / 2 / 1, true) == "");
  assert(saved() == "2028-02-01");
  {
    std::lock_guard lock(mutex);
    reports.clear();
    hold = true;
  }

  assert(!usage.Enabled());
  usage.Open();
  usage.Observe(true, true, true, true, 99, 99, 99);
  usage.SetEnabled(true);
  assert(usage.Enabled());
  usage.Blocked();
  usage.Observe(false, false, false, false, 2, 4, 8);
  WaitForReport(1);
  usage.SetEnabled(false);
  usage.RecordDispatch(DispatchResult::Completed, ChatChannel::All, 1, 1, 500);
  usage.Observe(true, true, true, true, 10, 10, 10);
  usage.SetEnabled(true);
  usage.Open();
  usage.RecordDispatch(DispatchResult::Completed, ChatChannel::Team, 1, 1, 200);
  usage.SetEnabled(true);
  usage.Observe(true, false, true, false, 3, 5, 11);
  WaitForReport(2);
  usage.Open();
  usage.RecordDispatch(DispatchResult::Completed, ChatChannel::Team, 0, 0, 100);
  usage.RecordDispatch(DispatchResult::Completed, ChatChannel::Party, 0, 0, 110);
  usage.RecordDispatch(DispatchResult::Completed, ChatChannel::All, 0, 0, 120);
  usage.Switch();
  usage.RecordDispatch(DispatchResult::Prepare, ChatChannel::All, 0, 0, 10);
  usage.RecordDispatch(DispatchResult::Open, ChatChannel::Team, 0, 0, 20);
  usage.RecordDispatch(DispatchResult::Type, ChatChannel::Party, 1, 0, 30);
  usage.RecordDispatch(DispatchResult::Enter, ChatChannel::Party, 0, 0, 40);
  usage.Simulated();
  usage.Observe(false, true, false, false, 1, 2, 6);
  usage.Shutdown();
  usage.Shutdown();
  assert(!usage.Enabled());
  assert(reports.size() == 3);
  const auto& old = reports[0];
  const auto& initial = reports[1];
  const auto& last = reports[2];
  for (const auto& report : reports) {
    assert(report.members().size() == 31);
    const auto id = report[L"session"].asString();
    assert(id.size() == 32 && id.find_first_not_of(L"0123456789abcdef") == std::wstring::npos);
    assert(report[L"version"].asString() == kAppVersion);
    assert(report[L"seconds"].asInt(-1) >= 0);
    for (const auto* flag : {L"controller", L"overlay", L"mappings", L"stats", L"newDay", L"newWeek", L"newMonth"})
      assert(report[flag].isBool());
  }
  assert(old[L"opens"].asInt(-1) == 0 && old[L"blocked"].asInt() == 1);
  assert(old[L"profiles"].asInt() == 2 && !old[L"controller"].asBool());
  assert(old[L"session"].asString() != initial[L"session"].asString());
  assert(initial[L"session"].asString() == last[L"session"].asString());
  assert(initial[L"seq"].asInt() == 1 && last[L"seq"].asInt() == 2);
  assert(initial[L"sent"].asInt() == 1 && initial[L"opens"].asInt() == 1);
  assert(last[L"sent"].asInt() == 4 && last[L"opens"].asInt() == 2);
  assert(last[L"team"].asInt() == 2 && last[L"all"].asInt() == 1 && last[L"party"].asInt() == 1);
  assert(last[L"blocked"].asInt(-1) == 0 && last[L"aborted"].asInt() == 4);
  assert(old[L"attempts"].asInt(-1) == 0 && old[L"dispatchMs"].asInt(-1) == 0);
  assert(initial[L"attempts"].asInt() == 1 && initial[L"dispatchMs"].asInt() == 200);
  assert(initial[L"retries"].asInt() == 1 && initial[L"recovered"].asInt() == 1);
  assert(last[L"attempts"].asInt() == 8 && last[L"dispatchMs"].asInt() == 630);
  assert(last[L"retries"].asInt() == 2 && last[L"recovered"].asInt() == 1);
  for (const auto* stage : {L"failedPrepare", L"failedOpen", L"failedType", L"failedEnter"})
    assert(last[stage].asInt() == 1);
  assert(last[L"simulated"].asInt() == 1 && last[L"switches"].asInt() == 1);
  assert(last[L"controller"].asBool() && last[L"overlay"].asBool() && last[L"mappings"].asBool());
  assert(!last[L"stats"].asBool());
  assert(last[L"profiles"].asInt() == 1 && last[L"wheels"].asInt() == 2 && last[L"slots"].asInt() == 6);
  std::filesystem::remove(path);
}
