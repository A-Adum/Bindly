#include "net/Community.h"

#include <windows.h>
#include <wincrypt.h>
#include <winhttp.h>

#include <algorithm>
#include <cmath>
#include <memory>
#include <stdexcept>
#include <unordered_set>
#include <utility>

#include "app/Version.h"
#include "core/Json.h"
#include "core/StringUtil.h"

namespace chatter::net {
namespace {
using community::Reply;
using json::Value;

constexpr int64_t kMaxId = 999'999'999'999'999;  // The public file route accepts 1–15 digits.
constexpr size_t kPackBytes = 256 * 1024;
constexpr size_t kSkinBytes = 4 * 1024 * 1024;
constexpr std::string_view kPng = "\x89PNG\r\n\x1a\n";
constexpr std::wstring_view kSession = L"__Host-bindly=";

size_t Limit(Reply reply) {
  switch (reply) {
    case Reply::Pack: return kPackBytes;
    case Reply::Skin: return kSkinBytes;
    case Reply::Catalog: return 768 * 1024;
    case Reply::Submission: return 1024 * 1024;  // Can include a full moderator preview.
    default: return 16 * 1024;
  }
}

CommunityResult Failure(std::wstring message) {
  CommunityResult result;
  result.error = std::move(message);
  return result;
}

bool SingleLine(std::wstring_view text, size_t limit) {
  return text.size() <= limit && !Trim(text).empty() && SanitizeMessage(text) == text &&
         text.find_first_of(L"\u061c\u200b\u200e\u200f\u202a\u202b\u202c\u202d\u202e\u2066\u2067\u2068\u2069\ufeff") == text.npos;
}

bool ValidId(int64_t id) { return id > 0 && id <= kMaxId; }

// The JSON DOM and the service both represent numbers as doubles. Never round an
// unsafe identifier, truncate a fraction or coerce a missing/non-numeric field.
int64_t Integer(const Value& value) {
  const double n = value.asDouble(-1);
  return n >= 0 && n <= 9'007'199'254'740'991.0 && n == std::trunc(n) ? static_cast<int64_t>(n) : -1;
}

CommunityResult Catalog(const Value& root) {
  constexpr auto invalid = L"Bindly returned an invalid community catalog.";
  if (!root.isArray() || root.size() > 2000) return Failure(invalid);
  CommunityResult result;
  std::unordered_set<int64_t> ids;
  result.items.reserve(root.size());
  ids.reserve(root.size());
  for (const auto& row : root.items()) {
    const int64_t id = Integer(row[L"id"]);
    const bool counted = row.has(L"downloads");
    const int64_t downloads = counted ? Integer(row[L"downloads"]) : 0;
    const auto kind = row[L"kind"].asString();
    auto title = row[L"title"].asString();
    if (row.size() != (counted ? 4u : 3u) || !ValidId(id) || !ids.insert(id).second || downloads < 0 ||
        (kind != L"pack" && kind != L"skin") || !SingleLine(title, 80)) return Failure(invalid);
    result.items.push_back({id, kind == L"skin", std::move(title), downloads});
  }
  return result;
}

bool Alphanumeric(wchar_t c) {
  return (c >= L'a' && c <= L'z') || (c >= L'A' && c <= L'Z') || (c >= L'0' && c <= L'9');
}

bool ValidToken(std::string_view token) {
  return !token.empty() && token.size() <= 256 && std::all_of(token.begin(), token.end(), [](unsigned char c) {
    return Alphanumeric(c) || c == '-' || c == '_';
  });
}

std::string SessionToken(std::wstring_view header) {
  if (!header.starts_with(kSession)) return {};
  header.remove_prefix(kSession.size());
  const auto token = header.substr(0, header.find(L';'));
  if (token.size() > 256 || !std::all_of(token.begin(), token.end(), [](wchar_t c) { return c < 128; })) return {};
  std::string value(token.begin(), token.end());
  if (!ValidToken(value)) return {};
  bool secure = false, root = false;
  header.remove_prefix(token.size());
  while (!header.empty()) {
    header.remove_prefix(1);
    const auto attr = header.substr(0, header.find(L';'));
    const auto name = Trim(attr.substr(0, attr.find(L'=')));
    if (IEquals(name, L"Domain")) return {};
    if (IEquals(Trim(attr), L"Secure")) secure = true;
    if (IEquals(name, L"Path")) {
      if (!IEquals(Trim(attr), L"Path=/")) return {};
      root = true;
    }
    header.remove_prefix(attr.size());
  }
  if (!secure || !root) return {};
  return value;
}

CommunityResult HttpFailure(unsigned status, std::string_view body) {
  if (status == 401) {
    auto result = Failure(L"Your Bindly session has expired. Sign in again.");
    result.expired = true;
    return result;
  }
  if (status == 404) return Failure(L"This community item or service is unavailable. Try refreshing.");
  if (status >= 400 && status < 600 && body.size() <= 4096) {
    auto message = json::parse(body)[L"error"].asString();
    if (SingleLine(message, 240)) return Failure(std::move(message));
  }
  if (status == 429) return Failure(L"Too many requests. Please try again later.");
  return Failure(L"Bindly request failed (HTTP " + std::to_wstring(status) + L").");
}

using HttpHandle = std::unique_ptr<void, decltype(&WinHttpCloseHandle)>;

// Expose a blocking operation to the worker, but wait on async I/O to enforce
// one wall-clock deadline even when the peer trickles data indefinitely.
struct Transfer {
  std::unique_ptr<void, decltype(&CloseHandle)> ready{CreateEventW(nullptr, FALSE, FALSE, nullptr), CloseHandle};
  std::string upload;
  char chunk[16384];
  DWORD status = 0;
  DWORD count = 0;

  bool Wait(DWORD expected, ULONGLONG deadline) const {
    const auto now = GetTickCount64();
    return now < deadline && WaitForSingleObject(ready.get(), static_cast<DWORD>(deadline - now)) == WAIT_OBJECT_0 &&
           status == expected;
  }
};

void CALLBACK Notify(HINTERNET, DWORD_PTR context, DWORD status, void*, DWORD count) {
  auto* transfer = reinterpret_cast<Transfer*>(context);
  switch (status) {
    case WINHTTP_CALLBACK_STATUS_SENDREQUEST_COMPLETE:
    case WINHTTP_CALLBACK_STATUS_HEADERS_AVAILABLE:
    case WINHTTP_CALLBACK_STATUS_READ_COMPLETE:
    case WINHTTP_CALLBACK_STATUS_REQUEST_ERROR:
      transfer->status = status;
      transfer->count = count;
      SetEvent(transfer->ready.get());
      break;
    case WINHTTP_CALLBACK_STATUS_HANDLE_CLOSING:
      delete transfer;
      break;
  }
}

std::wstring ReadSession(HINTERNET request) {
  std::wstring session;
  DWORD index = 0;
  for (;;) {
    wchar_t buffer[1024];
    DWORD length = sizeof(buffer);
    if (!WinHttpQueryHeaders(request, WINHTTP_QUERY_SET_COOKIE, nullptr, buffer, &length, &index)) {
      if (GetLastError() != ERROR_WINHTTP_HEADER_NOT_FOUND) return {};
      return session;
    }
    const std::wstring_view header(buffer, length / sizeof(wchar_t));
    if (!header.starts_with(kSession)) continue;
    if (!session.empty()) return {};  // Ambiguous session.
    session = header;
  }
}

CommunityResult Send(Reply reply, const std::wstring& path, std::string body = {}, std::string_view cookie = {}) {
  constexpr auto network = L"Couldn't reach Bindly. Check your connection and try again.";
  constexpr auto interrupted = L"The Bindly request timed out or was interrupted.";
  constexpr auto tooLarge = L"The Bindly response is too large.";
  const auto deadline = GetTickCount64() + 20000;
  const bool post = !body.empty();
  HttpHandle client(WinHttpOpen(kUserAgent, WINHTTP_ACCESS_TYPE_NO_PROXY, WINHTTP_NO_PROXY_NAME,
                                WINHTTP_NO_PROXY_BYPASS, WINHTTP_FLAG_ASYNC), WinHttpCloseHandle);
  if (!client || !WinHttpSetTimeouts(client.get(), 5000, 5000, 10000, 15000)) return Failure(network);
  HttpHandle connection(WinHttpConnect(client.get(), L"bindly.org", INTERNET_DEFAULT_HTTPS_PORT, 0), WinHttpCloseHandle);
  if (!connection) return Failure(network);
  HttpHandle request(WinHttpOpenRequest(connection.get(), post ? L"POST" : L"GET", path.c_str(), nullptr,
      WINHTTP_NO_REFERER, WINHTTP_DEFAULT_ACCEPT_TYPES, WINHTTP_FLAG_SECURE), WinHttpCloseHandle);
  DWORD disabled = WINHTTP_DISABLE_REDIRECTS | WINHTTP_DISABLE_COOKIES | WINHTTP_DISABLE_AUTHENTICATION;
  if (!request || !WinHttpSetOption(request.get(), WINHTTP_OPTION_DISABLE_FEATURE, &disabled, sizeof(disabled)))
    return Failure(network);
  if (post) {
    std::wstring headers = L"Origin: https://bindly.org\r\nContent-Type: application/json; charset=utf-8\r\n";
    if (!cookie.empty()) {
      headers += L"Cookie: ";
      headers += kSession;
      headers.append(cookie.begin(), cookie.end());
      headers += L"\r\n";
    }
    if (!WinHttpAddRequestHeaders(request.get(), headers.c_str(), static_cast<DWORD>(headers.size()),
                                  WINHTTP_ADDREQ_FLAG_ADD)) return Failure(network);
  }
  auto transfer = std::make_unique<Transfer>();
  transfer->upload = std::move(body);
  DWORD_PTR context = reinterpret_cast<DWORD_PTR>(transfer.get());
  if (!transfer->ready || !WinHttpSetOption(request.get(), WINHTTP_OPTION_CONTEXT_VALUE, &context, sizeof(context)))
    return Failure(network);
  constexpr DWORD events = WINHTTP_CALLBACK_FLAG_HANDLES | WINHTTP_CALLBACK_FLAG_SENDREQUEST_COMPLETE |
      WINHTTP_CALLBACK_FLAG_HEADERS_AVAILABLE | WINHTTP_CALLBACK_FLAG_READ_COMPLETE | WINHTTP_CALLBACK_FLAG_REQUEST_ERROR;
  if (WinHttpSetStatusCallback(request.get(), Notify, events, 0) == WINHTTP_INVALID_STATUS_CALLBACK) return Failure(network);
  // Closing cancels outstanding I/O but callbacks can still be running. Only
  // HANDLE_CLOSING may release the event and the upload/read buffers from here.
  auto* io = transfer.release();
  const auto size = static_cast<DWORD>(io->upload.size());
  if (!WinHttpSendRequest(request.get(), WINHTTP_NO_ADDITIONAL_HEADERS, 0, post ? io->upload.data() : nullptr,
                          size, size, context) || !io->Wait(WINHTTP_CALLBACK_STATUS_SENDREQUEST_COMPLETE, deadline))
    return Failure(network);
  if (!WinHttpReceiveResponse(request.get(), nullptr) || !io->Wait(WINHTTP_CALLBACK_STATUS_HEADERS_AVAILABLE, deadline))
    return Failure(interrupted);

  DWORD status = 0, length = sizeof(status);
  if (!WinHttpQueryHeaders(request.get(), WINHTTP_QUERY_STATUS_CODE | WINHTTP_QUERY_FLAG_NUMBER, nullptr,
                           &status, &length, nullptr)) return Failure(interrupted);
  if (status == 401 || (status != 200 && (status < 400 || !post))) return HttpFailure(status, {});
  const size_t limit = status == 200 ? Limit(reply) : 4096;
  DWORD expected = 0;
  length = sizeof(expected);
  const bool sized = WinHttpQueryHeaders(request.get(), WINHTTP_QUERY_CONTENT_LENGTH | WINHTTP_QUERY_FLAG_NUMBER,
                                        nullptr, &expected, &length, nullptr) != FALSE;
  if (!sized && GetLastError() != ERROR_WINHTTP_HEADER_NOT_FOUND) return Failure(interrupted);
  if (expected > limit) return status == 200 ? Failure(tooLarge) : HttpFailure(status, {});
  std::string response;
  response.reserve(expected);
  for (;;) {
    if (!WinHttpReadData(request.get(), io->chunk, sizeof(io->chunk), nullptr) ||
        !io->Wait(WINHTTP_CALLBACK_STATUS_READ_COMPLETE, deadline)) return Failure(interrupted);
    if (!io->count) break;
    if (io->count > limit - response.size()) return status == 200 ? Failure(tooLarge) : HttpFailure(status, {});
    response.append(io->chunk, io->count);
  }
  if (sized && response.size() != expected) return Failure(interrupted);
  if (status != 200) return HttpFailure(status, response);
  return community::ParseReply(reply, status, std::move(response),
                                reply == Reply::Verification ? ReadSession(request.get()) : std::wstring{});
}

CommunityResult SignIn(const std::wstring& email, const std::wstring* code) {
  if (!SingleLine(email, 254) || email.find(L'@') == email.npos) return Failure(L"Enter a valid email address.");
  auto data = Value::Object();
  data.set(L"email", Value(Trim(email)));
  if (code) {
    if (code->size() != 8 || code->find_first_not_of(L"0123456789") != code->npos)
      return Failure(L"Enter the eight-digit code from your email.");
    data.set(L"code", Value(*code));
  }
  return Send(code ? Reply::Verification : Reply::Confirmation, code ? L"/api/account/verify" : L"/api/account/request",
              json::serialize(data, false));
}
}  // namespace

namespace community {
CommunityResult ParseReply(Reply reply, unsigned status, std::string body, std::wstring_view setCookie) {
  if (status != 200) return HttpFailure(status, body);
  constexpr auto invalid = L"Bindly returned an invalid response.";
  if (body.empty() || body.size() > Limit(reply)) return Failure(invalid);
  CommunityResult result;
  if (reply == Reply::Pack || reply == Reply::Skin) {
    if (reply == Reply::Skin && !body.starts_with(kPng)) return Failure(L"The downloaded skin is not a PNG.");
    result.bytes = std::move(body);
    return result;
  }
  const auto root = json::parse(body);
  if (reply == Reply::Catalog) return Catalog(root);
  if (!root.isObject() || root.has(L"error")) return Failure(invalid);
  if (reply == Reply::Verification) {
    if (!root[L"user"].isObject()) return Failure(invalid);
    result.cookie = SessionToken(setCookie);
    if (result.cookie.empty()) return Failure(L"Bindly did not return a valid session. Sign in again.");
  } else if (reply == Reply::Submission) {
    result.id = Integer(root[L"pack"][L"id"]);
    if (!ValidId(result.id)) return Failure(invalid);
  } else if (!root[L"ok"].asBool()) return Failure(invalid);
  return result;
}

std::string EncodeSubmission(const std::wstring& title, bool skin, const std::string& bytes) {
  if (!SingleLine(title, 80) || bytes.empty() || bytes.size() > (skin ? kSkinBytes : kPackBytes)) return {};
  if (!skin) {
    auto data = Value::Object();
    data.set(L"title", Value(title));
    data.set(L"filename", Value(L"bindly.chatterpack.json"));
    try {
      data.set(L"content", Value(Utf8ToWide(bytes)));
    } catch (const std::invalid_argument&) {
      return {};
    }
    auto encoded = json::serialize(data, false);
    if (encoded.size() > 540 * 1024) return {};
    return encoded;
  }
  if (!bytes.starts_with(kPng)) return {};
  // Base64 has no JSON metacharacters. Encode directly into the request to avoid
  // expanding a multi-megabyte PNG to UTF-16 and back through the DOM.
  std::string encoded = "{\"title\":" + json::serialize(Value(title), false) + ",\"content\":\"";
  const size_t prefix = encoded.size();
  DWORD length = static_cast<DWORD>(4 * ((bytes.size() + 2) / 3) + 1);
  encoded.resize(prefix + length + 1);
  if (!CryptBinaryToStringA(reinterpret_cast<const BYTE*>(bytes.data()), static_cast<DWORD>(bytes.size()),
                            CRYPT_STRING_BASE64 | CRYPT_STRING_NOCRLF, encoded.data() + prefix, &length)) return {};
  encoded.resize(prefix + length);
  encoded += "\"}";
  return encoded;
}
}  // namespace community

CommunityResult FetchMarket() { return Send(Reply::Catalog, L"/market/index.json"); }

CommunityResult FetchItem(int64_t id, bool skin, bool preview) {
  if (!ValidId(id)) return Failure(L"Invalid community item ID.");
  return Send(skin ? Reply::Skin : Reply::Pack, L"/market/" + std::to_wstring(id) +
              (skin ? L".png" : L".chatterpack.json") + (preview ? L"?preview=1" : L"?download=1"));
}

CommunityResult FetchOfficial(const std::wstring& slug) {
  if (slug.empty() || slug.size() > 80 || !std::all_of(slug.begin(), slug.end(), Alphanumeric))
    return Failure(L"Invalid official pack name.");
  return Send(Reply::Pack, L"/packs/" + slug + L".chatterpack.json");
}

CommunityResult RequestCode(const std::wstring& email) { return SignIn(email, nullptr); }

CommunityResult VerifyCode(const std::wstring& email, const std::wstring& code) { return SignIn(email, &code); }

CommunityResult LogoutMarket(const std::string& cookie) {
  if (!ValidToken(cookie)) return Failure(L"Sign in to Bindly first.");
  return Send(Reply::Confirmation, L"/api/account/logout", "{}", cookie);
}

CommunityResult PublishItem(const std::string& cookie, const std::wstring& title, bool skin, const std::string& bytes) {
  if (!ValidToken(cookie)) return Failure(L"Sign in before submitting an item.");
  auto body = community::EncodeSubmission(title, skin, bytes);
  if (body.empty()) return Failure(skin ? L"Use a title of 1–80 characters and a PNG up to 4 MiB."
                                        : L"Use a title of 1–80 characters and a UTF-8 pack up to 256 KiB.");
  return Send(Reply::Submission, skin ? L"/api/account/skins" : L"/api/account/packs", std::move(body), cookie);
}

CommunityResult ReportItem(int64_t id, const std::wstring& reason) {
  if (!ValidId(id)) return Failure(L"Invalid community item ID.");
  if (!SingleLine(reason, 500)) return Failure(L"Enter a reason of 1–500 characters.");
  auto data = Value::Object();
  data.set(L"id", Value(static_cast<double>(id)));
  data.set(L"reason", Value(reason));
  return Send(Reply::Confirmation, L"/api/account/report", json::serialize(data, false));
}
}  // namespace chatter::net
