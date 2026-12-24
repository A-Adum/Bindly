#include "net/UsageAnalytics.h"

#include <bcrypt.h>
#include <winhttp.h>

#include <cstdio>
#include <locale>
#include <memory>
#include <optional>
#include <sstream>
#include <system_error>
#include <utility>

#include "app/Version.h"
#include "config/Model.h"
#include "core/PathUtil.h"

namespace chatter {

using Day = std::chrono::sys_days;

#ifdef BINDLY_USAGE_TEST
// The offline test target supplies the sink and date, and does not link WinHTTP.
bool PostUsage(std::string body, HANDLE cancel, DWORD timeout);
Day UsageToday();
#else
namespace {

Day UsageToday() { return std::chrono::floor<std::chrono::days>(std::chrono::system_clock::now()); }

using HttpHandle = std::unique_ptr<void, decltype(&WinHttpCloseHandle)>;
using Event = std::unique_ptr<void, decltype(&CloseHandle)>;

// Closing an async request cancels I/O but isn't a callback barrier. Keep both the
// upload buffer and notification events alive until WinHTTP releases the handle.
struct Request {
  std::string body;
  Event sent{CreateEventW(nullptr, FALSE, FALSE, nullptr), CloseHandle};
  Event done{CreateEventW(nullptr, FALSE, FALSE, nullptr), CloseHandle};
};

void CALLBACK Notify(HINTERNET, DWORD_PTR context, DWORD status, void*, DWORD) {
  auto* request = reinterpret_cast<Request*>(context);
  switch (status) {
    case WINHTTP_CALLBACK_STATUS_SENDREQUEST_COMPLETE:
      SetEvent(request->sent.get());
      break;
    case WINHTTP_CALLBACK_STATUS_HEADERS_AVAILABLE:
    case WINHTTP_CALLBACK_STATUS_REQUEST_ERROR:
      SetEvent(request->done.get());
      break;
    case WINHTTP_CALLBACK_STATUS_HANDLE_CLOSING:
      delete request;
      break;
  }
}

// True only once the server confirms it stored the report.
bool PostUsage(std::string body, HANDLE cancel, DWORD timeout) {
  HttpHandle client(WinHttpOpen(kUserAgent, WINHTTP_ACCESS_TYPE_NO_PROXY, WINHTTP_NO_PROXY_NAME,
                                WINHTTP_NO_PROXY_BYPASS, WINHTTP_FLAG_ASYNC), WinHttpCloseHandle);
  const int ms = static_cast<int>(timeout);
  if (!client || !WinHttpSetTimeouts(client.get(), ms, ms, ms, ms)) return false;
  HttpHandle connection(WinHttpConnect(client.get(), L"bindly.org", INTERNET_DEFAULT_HTTPS_PORT, 0),
                        WinHttpCloseHandle);
  if (!connection) return false;
  HttpHandle request(WinHttpOpenRequest(connection.get(), L"POST", L"/api/v1/usage", nullptr,
      WINHTTP_NO_REFERER, WINHTTP_DEFAULT_ACCEPT_TYPES, WINHTTP_FLAG_SECURE), WinHttpCloseHandle);
  if (!request) return false;
  DWORD disabled = WINHTTP_DISABLE_REDIRECTS | WINHTTP_DISABLE_COOKIES | WINHTTP_DISABLE_AUTHENTICATION;
  if (!WinHttpSetOption(request.get(), WINHTTP_OPTION_DISABLE_FEATURE, &disabled, sizeof(disabled))) return false;

  auto state = std::make_unique<Request>();
  state->body = std::move(body);
  DWORD_PTR context = reinterpret_cast<DWORD_PTR>(state.get());
  if (!state->sent || !state->done ||
      !WinHttpSetOption(request.get(), WINHTTP_OPTION_CONTEXT_VALUE, &context, sizeof(context))) return false;
  constexpr DWORD notifications = WINHTTP_CALLBACK_FLAG_HANDLES | WINHTTP_CALLBACK_FLAG_SENDREQUEST_COMPLETE |
                                  WINHTTP_CALLBACK_FLAG_HEADERS_AVAILABLE | WINHTTP_CALLBACK_FLAG_REQUEST_ERROR;
  if (WinHttpSetStatusCallback(request.get(), Notify, notifications, 0) == WINHTTP_INVALID_STATUS_CALLBACK) return false;
  auto* pending = state.release();  // HANDLE_CLOSING owns it from here on.
  if (WaitForSingleObject(cancel, 0) != WAIT_TIMEOUT) return false;
  const ULONGLONG deadline = GetTickCount64() + timeout;
  const DWORD size = static_cast<DWORD>(pending->body.size());
  if (!WinHttpSendRequest(request.get(), L"Content-Type: application/json\r\n", static_cast<DWORD>(-1),
                          pending->body.data(), size, size, context)) return false;
  HANDLE events[] = {cancel, pending->done.get(), pending->sent.get()};
  if (WaitForMultipleObjects(3, events, FALSE, timeout) != WAIT_OBJECT_0 + 2) return false;
  if (!WinHttpReceiveResponse(request.get(), nullptr)) return false;
  // No response content, redirects, or retry queue: the next report is cumulative.
  const auto now = GetTickCount64();
  if (now >= deadline ||
      WaitForMultipleObjects(2, events, FALSE, static_cast<DWORD>(deadline - now)) != WAIT_OBJECT_0 + 1) return false;
  DWORD status = 0, length = sizeof(status);
  return WinHttpQueryHeaders(request.get(), WINHTTP_QUERY_STATUS_CODE | WINHTTP_QUERY_FLAG_NUMBER,
                             WINHTTP_HEADER_NAME_BY_INDEX, &status, &length, WINHTTP_NO_HEADER_INDEX) &&
         status == 204;
}

}  // namespace
#endif

namespace {

std::string DayText(Day day) {
  const std::chrono::year_month_day date{day};
  char text[32];
  std::snprintf(text, sizeof(text), "%04d-%02u-%02u", static_cast<int>(date.year()),
                static_cast<unsigned>(date.month()), static_cast<unsigned>(date.day()));
  return text;
}

// A missing or damaged date reads as the epoch, so the next report counts as new.
// A file that can't be read gives nothing: claiming would recount this install every run.
std::optional<Day> ReadDay(const std::wstring& path) {
  if (path.empty()) return std::nullopt;
  std::string text;
  if (!ReadBinaryFile(path, text, 64)) {
    if (GetFileAttributesW(path.c_str()) == INVALID_FILE_ATTRIBUTES && GetLastError() == ERROR_FILE_NOT_FOUND)
      return Day{};
    return std::nullopt;
  }
  int year = 0;
  unsigned month = 0, day = 0;
  if (std::sscanf(text.c_str(), "%4d-%2u-%2u", &year, &month, &day) != 3) return Day{};
  const std::chrono::year_month_day date{std::chrono::year{year}, std::chrono::month{month}, std::chrono::day{day}};
  return date.ok() ? Day{date} : Day{};
}

Day WeekStart(Day day) { return day - (std::chrono::weekday{day} - std::chrono::Monday); }

Day MonthStart(Day day) {
  const std::chrono::year_month_day date{day};
  return Day{date.year() / date.month() / 1};
}

}  // namespace

UsageAnalytics& UsageAnalytics::Get() {
  static UsageAnalytics analytics;
  return analytics;
}

UsageAnalytics::~UsageAnalytics() { Shutdown(); }

bool UsageAnalytics::Enabled() const {
  std::lock_guard lock(mutex_);
  return enabled_;
}

void UsageAnalytics::SetEnabled(bool enabled, std::wstring dayFile) {
  std::lock_guard lock(mutex_);
  if (enabled == enabled_ || stopping_) return;
  if (!enabled) {
    enabled_ = false;
    session_ = {};
    SetEvent(cancel_);
    wake_.notify_one();
    return;
  }

  unsigned char random[16];
  if (BCryptGenRandom(nullptr, random, sizeof(random), BCRYPT_USE_SYSTEM_PREFERRED_RNG) != 0) return;
  if (!worker_.joinable()) {
    cancel_ = CreateEventW(nullptr, TRUE, FALSE, nullptr);
    if (!cancel_) return;
    try {
      worker_ = std::thread(&UsageAnalytics::Worker, this, std::move(dayFile));
    } catch (const std::system_error&) {
      CloseHandle(cancel_);
      cancel_ = nullptr;
      return;
    }
  }
  constexpr char hex[] = "0123456789abcdef";
  for (size_t i = 0; i < sizeof(random); ++i) {
    session_.id[2 * i] = hex[random[i] >> 4];
    session_.id[2 * i + 1] = hex[random[i] & 15];
  }
  session_.start = Clock::now();
  enabled_ = true;
}

void UsageAnalytics::Count(unsigned Session::*field) {
  std::lock_guard lock(mutex_);
  if (enabled_) ++(session_.*field);
}

void UsageAnalytics::Open() { Count(&Session::opens); }
void UsageAnalytics::Switch() { Count(&Session::switches); }
void UsageAnalytics::Blocked() { Count(&Session::blocked); }
void UsageAnalytics::Simulated() { Count(&Session::simulated); }

void UsageAnalytics::RecordDispatch(DispatchResult result, ChatChannel channel, unsigned retries,
                                    unsigned recovered, std::uint64_t elapsedMs) {
  std::lock_guard lock(mutex_);
  if (!enabled_) return;
  session_.retries += retries;
  session_.recovered += recovered;
  session_.dispatchMs += elapsedMs;
  switch (result) {
    case DispatchResult::Completed:
      switch (channel) {
        case ChatChannel::All: ++session_.all; break;
        case ChatChannel::Team: ++session_.team; break;
        case ChatChannel::Party: ++session_.party; break;
      }
      break;
    case DispatchResult::Prepare: ++session_.failedPrepare; break;
    case DispatchResult::Open: ++session_.failedOpen; break;
    case DispatchResult::Type: ++session_.failedType; break;
    case DispatchResult::Enter: ++session_.failedEnter; break;
  }
}

void UsageAnalytics::Observe(bool controller, bool overlay, bool mappings, bool stats,
                             unsigned profiles, unsigned wheels, unsigned slots) {
  std::lock_guard lock(mutex_);
  if (!enabled_) return;
  session_.controller |= controller;
  session_.overlay |= overlay;
  session_.mappings |= mappings;
  session_.stats |= stats;
  session_.profiles = profiles;
  session_.wheels = wheels;
  session_.slots = slots;
  if (!session_.ready) {
    session_.ready = true;
    wake_.notify_one();
  }
}

std::string UsageAnalytics::Session::Encode(Clock::time_point now) const {
  const unsigned sent = team + all + party;
  const unsigned aborted = failedPrepare + failedOpen + failedType + failedEnter;
  std::ostringstream out;
  out.imbue(std::locale::classic());
  out << std::boolalpha << "{\"session\":\"" << id << "\",\"version\":\"" BINDLY_VERSION_STRING "\""
      << ",\"seq\":" << seq << ",\"seconds\":" << std::chrono::duration_cast<std::chrono::seconds>(now - start).count()
      << ",\"opens\":" << opens << ",\"sent\":" << sent
      << ",\"team\":" << team << ",\"all\":" << all << ",\"party\":" << party
      << ",\"blocked\":" << blocked << ",\"aborted\":" << aborted << ",\"simulated\":" << simulated
      << ",\"attempts\":" << sent + aborted << ",\"failedPrepare\":" << failedPrepare
      << ",\"failedOpen\":" << failedOpen << ",\"failedType\":" << failedType
      << ",\"failedEnter\":" << failedEnter << ",\"retries\":" << retries
      << ",\"recovered\":" << recovered << ",\"dispatchMs\":" << dispatchMs
      << ",\"switches\":" << switches << ",\"controller\":" << controller << ",\"overlay\":" << overlay
      << ",\"mappings\":" << mappings << ",\"stats\":" << stats << ",\"profiles\":" << profiles
      << ",\"wheels\":" << wheels << ",\"slots\":" << slots << ",\"newDay\":" << newDay
      << ",\"newWeek\":" << newWeek << ",\"newMonth\":" << newMonth << '}';
  return std::move(out).str();
}

void UsageAnalytics::Worker(std::wstring dayFile) {
  auto counted = ReadDay(dayFile);
  std::unique_lock lock(mutex_);
  for (;;) {
    wake_.wait(lock, [this] { return stopping_ || session_.ready; });
    if (!session_.ready) return;
    const bool final = stopping_;
    const auto now = Clock::now();
    ++session_.seq;
    // Checked for every report, because the app can stay open for days.
    const Day today = UsageToday();
    session_.newDay = counted && today != *counted;
    session_.newWeek = counted && WeekStart(today) != WeekStart(*counted);
    session_.newMonth = counted && MonthStart(today) != MonthStart(*counted);
    const Session snapshot = session_;
    ResetEvent(cancel_);
    lock.unlock();
    if (PostUsage(snapshot.Encode(now), cancel_, final ? 1500 : 5000) && snapshot.newDay) {
      counted = today;
      WriteBinaryFileAtomic(dayFile, DayText(today));
    }
    if (final) return;
    lock.lock();
    wake_.wait_until(lock, now + std::chrono::minutes(2), [this] {
      return stopping_ || !session_.ready || session_.seq == 0;
    });
  }
}

void UsageAnalytics::Shutdown() {
  std::call_once(shutdown_, [this] {
    {
      std::lock_guard lock(mutex_);
      stopping_ = true;
      enabled_ = false;
      if (!worker_.joinable()) return;
      SetEvent(cancel_);
      wake_.notify_one();
    }
    worker_.join();
    CloseHandle(cancel_);
    session_ = {};
  });
}

}  // namespace chatter
