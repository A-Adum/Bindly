#include "net/AuthManager.h"

#include <wininet.h>

#include <algorithm>
#include <chrono>
#include <cwctype>
#include <filesystem>
#include <iterator>
#include <utility>
#include <vector>

#include "app/Messages.h"
#include "app/Version.h"
#include "core/CredentialStore.h"
#include "core/Json.h"
#include "core/Logger.h"
#include "core/PathUtil.h"
#include "core/StringUtil.h"
#include "net/SupabaseConfig.h"

namespace chatter::net {
namespace {

std::wstring CredentialPath() {
  return (std::filesystem::path(AppDataDir()) / L"auth.dat").wstring();
}

constexpr size_t kMaxAuthResponseBytes = 1024 * 1024;

std::wstring Environment(std::wstring_view name) {
  std::wstring key(name);
  const DWORD needed = GetEnvironmentVariableW(key.c_str(), nullptr, 0);
  if (!needed) return {};
  std::wstring value(needed, L'\0');
  const DWORD written = GetEnvironmentVariableW(key.c_str(), value.data(), needed);
  if (!written || written >= needed) return {};
  value.resize(written);
  return Trim(value);
}

std::wstring CleanProjectUrl(std::wstring value) {
  value = Trim(value);
  while (!value.empty() && value.back() == L'/') value.pop_back();
  return value;
}

std::wstring PercentEncodeQueryValue(std::wstring_view value) {
  const std::string utf8 = WideToUtf8(value);
  constexpr wchar_t kHex[] = L"0123456789ABCDEF";
  std::wstring encoded;
  encoded.reserve(utf8.size() * 3);
  for (unsigned char c : utf8) {
    const bool unreserved = (c >= 'A' && c <= 'Z') || (c >= 'a' && c <= 'z') ||
                            (c >= '0' && c <= '9') || c == '-' || c == '.' ||
                            c == '_' || c == '~';
    if (unreserved) {
      encoded.push_back(static_cast<wchar_t>(c));
    } else {
      encoded.push_back(L'%');
      encoded.push_back(kHex[(c >> 4) & 0x0F]);
      encoded.push_back(kHex[c & 0x0F]);
    }
  }
  return encoded;
}

bool Placeholder(std::wstring_view text) {
  const auto lower = ToLower(text);
  return text.empty() || lower.find(L"your_project") != std::wstring::npos ||
         lower.find(L"your-project") != std::wstring::npos ||
         lower.find(L"example") != std::wstring::npos;
}

json::Value ParseJson(std::string_view body) {
  if (body.empty()) return {};
  std::wstring error;
  auto root = json::parse(body, &error);
  return error.empty() ? root : json::Value{};
}

AuthUser ParseUserObject(const json::Value& root) {
  AuthUser user;
  if (!root.isObject()) return user;
  user.id = root[L"id"].asString();
  user.email = root[L"email"].asString();
  user.createdAt = root[L"created_at"].asString();
  user.emailConfirmed = !root[L"email_confirmed_at"].asString().empty() ||
                        !root[L"confirmed_at"].asString().empty();
  const auto& metadata = root[L"user_metadata"];
  if (metadata.isObject()) user.username = metadata[L"username"].asString();
  if (user.username.empty()) {
    const auto& raw = root[L"raw_user_meta_data"];
    if (raw.isObject()) user.username = raw[L"username"].asString();
  }
  return user;
}

const json::Value& SessionUser(const json::Value& root) {
  if (root[L"user"].isObject()) return root[L"user"];
  return root;
}

std::string JsonBody(std::initializer_list<std::pair<std::wstring_view, json::Value>> members) {
  auto root = json::Value::Object();
  for (auto& [key, value] : members) root.set(key, std::move(value));
  return json::serialize(root, false);
}

std::wstring OperationName(AuthOperation op) {
  switch (op) {
    case AuthOperation::RestoreSession: return L"restore session";
    case AuthOperation::SignUp: return L"sign up";
    case AuthOperation::SignIn: return L"sign in";
    case AuthOperation::ResendVerification: return L"resend verification";
    case AuthOperation::PasswordReset: return L"password reset";
    case AuthOperation::RefreshUser: return L"refresh account";
    case AuthOperation::SignOut: return L"sign out";
    default: return L"auth request";
  }
}

}  // namespace

bool IsValidAccountUsername(std::wstring_view username) {
  if (username.size() < 3 || username.size() > 20) return false;
  for (wchar_t c : username) {
    const bool asciiAlpha = (c >= L'a' && c <= L'z') || (c >= L'A' && c <= L'Z');
    const bool digit = c >= L'0' && c <= L'9';
    if (!asciiAlpha && !digit && c != L'_') return false;
  }
  return true;
}

bool LooksLikeEmailAddress(std::wstring_view email) {
  if (email.size() < 5 || email.size() > 254) return false;
  const auto at = email.find(L'@');
  if (at == std::wstring_view::npos || at == 0 || at + 1 >= email.size()) return false;
  if (email.find(L'@', at + 1) != std::wstring_view::npos) return false;
  const auto dot = email.find(L'.', at + 2);
  if (dot == std::wstring_view::npos || dot + 1 >= email.size()) return false;
  for (wchar_t c : email) if (iswspace(c) || c < 32) return false;
  return true;
}

AuthManager::AuthManager() {
  config_.url = CleanProjectUrl(Environment(L"CHATTER_SUPABASE_URL"));
  if (config_.url.empty()) config_.url = CleanProjectUrl(kSupabaseProjectUrl);
  config_.publishableKey = Trim(Environment(L"CHATTER_SUPABASE_PUBLISHABLE_KEY"));
  if (config_.publishableKey.empty()) config_.publishableKey = Trim(Environment(L"CHATTER_SUPABASE_ANON_KEY"));
  if (config_.publishableKey.empty()) config_.publishableKey = Trim(kSupabasePublishableKey);
  config_.redirectUrl = Trim(Environment(L"CHATTER_SUPABASE_REDIRECT_URL"));
  if (config_.redirectUrl.empty()) config_.redirectUrl = Trim(kSupabaseRedirectUrl);
  configured_ = !Placeholder(config_.url) && !Placeholder(config_.publishableKey) &&
                StartsWith(ToLower(config_.url), L"https://");
  state_.status = configured_ ? AuthStatus::SignedOut : AuthStatus::Unconfigured;
}

AuthManager::~AuthManager() {
  SetNotifyWindow(nullptr);
  if (worker_.joinable()) worker_.join();
  ClearSessionCredentials(false);
}

void AuthManager::SetNotifyWindow(HWND hwnd) {
  std::lock_guard lock(mutex_);
  notifyWindow_ = hwnd;
}

AuthSnapshot AuthManager::Snapshot() const {
  std::lock_guard lock(mutex_);
  return state_;
}

bool AuthManager::Start(AuthOperation operation, std::function<void()> worker) {
  if (!configured()) return false;
  {
    std::lock_guard lock(mutex_);
    if (state_.busy) return false;
  }
  if (worker_.joinable()) worker_.join();
  {
    std::lock_guard lock(mutex_);
    state_.busy = true;
    state_.operation = operation;
    state_.message.clear();
    state_.error.clear();
    ++state_.revision;
  }
  Notify();
  worker_ = std::thread([this, operation, worker = std::move(worker)]() mutable {
    LogInfo(L"auth", L"Starting %s", OperationName(operation).c_str());
    try {
      worker();
    } catch (...) {
      FinishPreservingStatus(operation, {}, L"Unexpected account client failure.");
    }
  });
  return true;
}

void AuthManager::Notify() {
  HWND hwnd = nullptr;
  {
    std::lock_guard lock(mutex_);
    hwnd = notifyWindow_;
  }
  if (hwnd) PostMessageW(hwnd, WM_CHATTER_EVENT, static_cast<WPARAM>(ChatterEvent::AuthChanged), 0);
}

void AuthManager::SetResult(AuthStatus status, AuthOperation operation, AuthUser user,
                            std::wstring pendingEmail, std::wstring message,
                            std::wstring error) {
  {
    std::lock_guard lock(mutex_);
    state_.status = status;
    state_.operation = operation;
    state_.busy = false;
    state_.user = std::move(user);
    state_.pendingEmail = std::move(pendingEmail);
    state_.message = std::move(message);
    state_.error = std::move(error);
    ++state_.revision;
  }
  Notify();
}

void AuthManager::FinishPreservingStatus(AuthOperation operation, std::wstring message,
                                         std::wstring error) {
  {
    std::lock_guard lock(mutex_);
    state_.operation = operation;
    state_.busy = false;
    state_.message = std::move(message);
    state_.error = std::move(error);
    ++state_.revision;
  }
  Notify();
}

bool AuthManager::InitializeAsync() {
  if (!configured()) return false;
  return Start(AuthOperation::RestoreSession, [this] {
    std::wstring refresh;
    std::wstring loadError;
    if (!LoadProtectedRefreshToken(CredentialPath(), &refresh, &loadError)) {
      // A corrupt/unreadable DPAPI blob should not permanently wedge login.
      ClearProtectedRefreshToken(CredentialPath());
      SetResult(AuthStatus::SignedOut, AuthOperation::RestoreSession, {}, {}, {}, loadError);
      return;
    }
    if (refresh.empty()) {
      SetResult(AuthStatus::SignedOut, AuthOperation::RestoreSession, {}, {}, {}, {});
      return;
    }
    RefreshWithToken(std::move(refresh), AuthOperation::RestoreSession, true);
  });
}

bool AuthManager::SignUp(std::wstring email, std::wstring password, std::wstring username) {
  email = Trim(email);
  username = Trim(username);
  if (!LooksLikeEmailAddress(email) || !IsValidAccountUsername(username) || password.size() < 8) return false;
  return Start(AuthOperation::SignUp,
               [this, email = std::move(email), password = std::move(password), username = std::move(username)]() mutable {
    auto data = json::Value::Object();
    data.set(L"username", json::Value(username));
    auto body = json::Value::Object();
    body.set(L"email", json::Value(email));
    body.set(L"password", json::Value(password));
    body.set(L"data", std::move(data));
    const auto response = Request(L"POST", L"/auth/v1/signup", json::serialize(body, false), {}, config_.redirectUrl);
    SecureZeroMemory(password.data(), password.size() * sizeof(wchar_t));
    if (response.status < 200 || response.status >= 300) {
      SetResult(AuthStatus::SignedOut, AuthOperation::SignUp, {}, {}, {}, ErrorFromResponse(response));
      return;
    }
    const auto root = ParseJson(response.body);
    const std::wstring access = root[L"access_token"].asString();
    if (!access.empty()) {
      std::wstring adoptError;
      if (!AdoptSession(response.body, AuthOperation::SignUp, &adoptError))
        SetResult(AuthStatus::SignedOut, AuthOperation::SignUp, {}, {}, {}, adoptError);
      return;
    }
    // Email-confirmation projects intentionally return no session. Keep the wording
    // enumeration-safe because Supabase may return an obfuscated user for an existing email.
    SetResult(AuthStatus::VerificationPending, AuthOperation::SignUp,
              ParseUserObject(SessionUser(root)), email,
              L"If this address can be registered, a verification email has been sent.", {});
  });
}

bool AuthManager::SignIn(std::wstring email, std::wstring password) {
  email = Trim(email);
  if (!LooksLikeEmailAddress(email) || password.empty()) return false;
  return Start(AuthOperation::SignIn,
               [this, email = std::move(email), password = std::move(password)]() mutable {
    auto body = JsonBody({{L"email", json::Value(email)}, {L"password", json::Value(password)}});
    const auto response = Request(L"POST", L"/auth/v1/token?grant_type=password", body);
    SecureZeroMemory(password.data(), password.size() * sizeof(wchar_t));
    if (response.status < 200 || response.status >= 300) {
      SetResult(AuthStatus::SignedOut, AuthOperation::SignIn, {}, {}, {}, ErrorFromResponse(response));
      return;
    }
    std::wstring error;
    if (!AdoptSession(response.body, AuthOperation::SignIn, &error))
      SetResult(AuthStatus::SignedOut, AuthOperation::SignIn, {}, {}, {}, error);
  });
}

bool AuthManager::ResendVerification(std::wstring email) {
  email = Trim(email);
  if (!LooksLikeEmailAddress(email)) return false;
  return Start(AuthOperation::ResendVerification, [this, email = std::move(email)] {
    auto body = json::Value::Object();
    body.set(L"type", json::Value(L"signup"));
    body.set(L"email", json::Value(email));
    const auto response = Request(L"POST", L"/auth/v1/resend", json::serialize(body, false), {}, config_.redirectUrl);
    if (response.status < 200 || response.status >= 300) {
      FinishPreservingStatus(AuthOperation::ResendVerification, {}, ErrorFromResponse(response));
      return;
    }
    SetResult(AuthStatus::VerificationPending, AuthOperation::ResendVerification, {}, email,
              L"Verification email requested. Check your inbox and spam folder.", {});
  });
}

bool AuthManager::SendPasswordReset(std::wstring email) {
  email = Trim(email);
  if (!LooksLikeEmailAddress(email)) return false;
  return Start(AuthOperation::PasswordReset, [this, email = std::move(email)] {
    auto body = json::Value::Object();
    body.set(L"email", json::Value(email));
    const auto response = Request(L"POST", L"/auth/v1/recover", json::serialize(body, false), {}, config_.redirectUrl);
    if (response.status < 200 || response.status >= 300) {
      FinishPreservingStatus(AuthOperation::PasswordReset, {}, ErrorFromResponse(response));
      return;
    }
    FinishPreservingStatus(AuthOperation::PasswordReset,
                           L"If an account exists for that address, a password reset email has been sent.", {});
  });
}

bool AuthManager::RefreshUser() {
  std::wstring refresh;
  {
    std::lock_guard lock(mutex_);
    if (state_.status != AuthStatus::SignedIn || refreshToken_.empty()) return false;
    refresh = refreshToken_;
  }
  // Refreshing the session also returns the authoritative current user record and rotates the
  // refresh token, so this doubles as both "check account" and token maintenance.
  return Start(AuthOperation::RefreshUser, [this, refresh = std::move(refresh)]() mutable {
    RefreshWithToken(std::move(refresh), AuthOperation::RefreshUser, false);
  });
}

bool AuthManager::SignOut() {
  std::wstring token;
  {
    std::lock_guard lock(mutex_);
    token = accessToken_;
  }
  return Start(AuthOperation::SignOut, [this, token = std::move(token)] {
    // Server-side logout is best effort. Local credentials are always cleared so the user
    // cannot get stuck signed in because their network disappeared.
    if (!token.empty()) (void)Request(L"POST", L"/auth/v1/logout", {}, token);
    ClearSessionCredentials(true);
    SetResult(AuthStatus::SignedOut, AuthOperation::SignOut, {}, {}, L"Signed out.", {});
  });
}

bool AuthManager::AdoptSession(const std::string& body, AuthOperation operation, std::wstring* error) {
  const auto root = ParseJson(body);
  const std::wstring access = root[L"access_token"].asString();
  const std::wstring refresh = root[L"refresh_token"].asString();
  const AuthUser user = ParseUserObject(SessionUser(root));
  if (access.empty() || refresh.empty() || user.id.empty()) {
    if (error) *error = L"Account server returned an incomplete session.";
    return false;
  }
  std::wstring saveError;
  if (!SaveProtectedRefreshToken(CredentialPath(), refresh, &saveError)) {
    if (error) *error = L"Signed in, but Windows could not securely save the session: " + saveError;
    return false;
  }
  {
    std::lock_guard lock(mutex_);
    if (!accessToken_.empty()) SecureZeroMemory(accessToken_.data(), accessToken_.size() * sizeof(wchar_t));
    if (!refreshToken_.empty()) SecureZeroMemory(refreshToken_.data(), refreshToken_.size() * sizeof(wchar_t));
    accessToken_ = access;
    refreshToken_ = refresh;
  }
  SetResult(AuthStatus::SignedIn, operation, user, {}, L"Signed in.", {});
  return true;
}

bool AuthManager::RefreshWithToken(std::wstring refreshToken, AuthOperation operation, bool restoring) {
  auto body = JsonBody({{L"refresh_token", json::Value(refreshToken)}});
  SecureZeroMemory(refreshToken.data(), refreshToken.size() * sizeof(wchar_t));
  const auto response = Request(L"POST", L"/auth/v1/token?grant_type=refresh_token", body);
  SecureZeroMemory(body.data(), body.size());
  if (response.status < 200 || response.status >= 300) {
    const bool rejected = response.status >= 400 && response.status < 500;
    if (rejected) ClearSessionCredentials(true);

    if (!restoring && !rejected) {
      // A transient refresh failure should not throw away an otherwise valid in-memory session.
      FinishPreservingStatus(operation, {}, ErrorFromResponse(response));
    } else {
      SetResult(AuthStatus::SignedOut, operation, {}, {}, {},
                restoring && response.status == 0
                    ? L"Saved session could not be restored because the account server is unreachable."
                    : ErrorFromResponse(response));
    }
    return false;
  }
  std::wstring error;
  if (!AdoptSession(response.body, operation, &error)) {
    // Refresh tokens may rotate on a successful refresh. If the new session cannot be adopted,
    // retaining the old persisted token can leave Chatter permanently retrying stale credentials.
    ClearSessionCredentials(true);
    SetResult(AuthStatus::SignedOut, operation, {}, {}, {}, error);
    return false;
  }
  return true;
}

void AuthManager::ClearSessionCredentials(bool clearPersisted) {
  if (clearPersisted) ClearProtectedRefreshToken(CredentialPath());
  std::lock_guard lock(mutex_);
  if (!accessToken_.empty()) SecureZeroMemory(accessToken_.data(), accessToken_.size() * sizeof(wchar_t));
  if (!refreshToken_.empty()) SecureZeroMemory(refreshToken_.data(), refreshToken_.size() * sizeof(wchar_t));
  accessToken_.clear();
  refreshToken_.clear();
}

AuthManager::HttpResult AuthManager::Request(std::wstring_view method, std::wstring_view endpoint,
                                             std::string_view body,
                                             std::wstring_view accessToken,
                                             std::wstring_view redirectTo) const {
  HttpResult result;
  std::wstring fullUrl = config_.url + std::wstring(endpoint);
  if (!redirectTo.empty()) {
    if (redirectTo.find_first_of(L"\r\n") != std::wstring_view::npos) {
      result.transportError = L"Account redirect URL is invalid.";
      return result;
    }
    fullUrl += endpoint.find(L'?') == std::wstring_view::npos ? L"?" : L"&";
    fullUrl += L"redirect_to=" + PercentEncodeQueryValue(redirectTo);
  }
  URL_COMPONENTSW parts{};
  parts.dwStructSize = sizeof(parts);
  wchar_t host[256]{};
  wchar_t path[4096]{};
  wchar_t extra[2048]{};
  parts.lpszHostName = host;
  parts.dwHostNameLength = static_cast<DWORD>(std::size(host));
  parts.lpszUrlPath = path;
  parts.dwUrlPathLength = static_cast<DWORD>(std::size(path));
  parts.lpszExtraInfo = extra;
  parts.dwExtraInfoLength = static_cast<DWORD>(std::size(extra));
  if (!InternetCrackUrlW(fullUrl.c_str(), 0, 0, &parts) || parts.nScheme != INTERNET_SCHEME_HTTPS) {
    result.transportError = L"Supabase project URL is invalid.";
    return result;
  }

  HINTERNET internet = InternetOpenW(kUserAgent, INTERNET_OPEN_TYPE_PRECONFIG,
                                     nullptr, nullptr, 0);
  if (!internet) {
    result.transportError = L"Unable to initialize Windows networking.";
    return result;
  }
  DWORD timeout = 8000;
  InternetSetOptionW(internet, INTERNET_OPTION_CONNECT_TIMEOUT, &timeout, sizeof(timeout));
  InternetSetOptionW(internet, INTERNET_OPTION_SEND_TIMEOUT, &timeout, sizeof(timeout));
  InternetSetOptionW(internet, INTERNET_OPTION_RECEIVE_TIMEOUT, &timeout, sizeof(timeout));

  HINTERNET connection = InternetConnectW(internet, host, parts.nPort, nullptr, nullptr,
                                          INTERNET_SERVICE_HTTP, 0, 0);
  if (!connection) {
    result.transportError = L"Unable to connect to the account server.";
    InternetCloseHandle(internet);
    return result;
  }
  std::wstring object(path, parts.dwUrlPathLength);
  if (parts.dwExtraInfoLength) object.append(extra, parts.dwExtraInfoLength);
  const wchar_t* acceptTypes[] = {L"application/json", nullptr};
  HINTERNET request = HttpOpenRequestW(
      connection, std::wstring(method).c_str(), object.c_str(), nullptr, nullptr, acceptTypes,
      INTERNET_FLAG_SECURE | INTERNET_FLAG_RELOAD | INTERNET_FLAG_NO_CACHE_WRITE |
          INTERNET_FLAG_NO_COOKIES,
      0);
  if (!request) {
    result.transportError = L"Unable to create the account request.";
    InternetCloseHandle(connection);
    InternetCloseHandle(internet);
    return result;
  }

  std::wstring headers = L"Accept: application/json\r\nContent-Type: application/json\r\n";
  headers += L"apikey: " + config_.publishableKey + L"\r\n";
  if (!accessToken.empty()) headers += L"Authorization: Bearer " + std::wstring(accessToken) + L"\r\n";
  const BOOL sent = HttpSendRequestW(
      request, headers.c_str(), static_cast<DWORD>(headers.size()),
      body.empty() ? nullptr : const_cast<char*>(body.data()), static_cast<DWORD>(body.size()));
  if (!sent) {
    const DWORD code = GetLastError();
    result.transportError = code == ERROR_INTERNET_TIMEOUT
        ? L"The account server timed out."
        : L"Could not reach the account server (Windows error " + std::to_wstring(code) + L").";
    InternetCloseHandle(request);
    InternetCloseHandle(connection);
    InternetCloseHandle(internet);
    return result;
  }

  DWORD statusSize = sizeof(result.status);
  HttpQueryInfoW(request, HTTP_QUERY_STATUS_CODE | HTTP_QUERY_FLAG_NUMBER, &result.status,
                 &statusSize, nullptr);
  char buffer[4096];
  for (;;) {
    DWORD received = 0;
    if (!InternetReadFile(request, buffer, sizeof(buffer), &received)) {
      const DWORD code = GetLastError();
      result.transportError = code == ERROR_INTERNET_TIMEOUT
          ? L"The account server timed out while reading its response."
          : L"The account server response could not be read (Windows error " +
                std::to_wstring(code) + L").";
      result.body.clear();
      result.status = 0;
      break;
    }
    if (received == 0) break;
    if (result.body.size() + received > kMaxAuthResponseBytes) {
      result.transportError = L"Account server response was unexpectedly large.";
      result.body.clear();
      result.status = 0;
      break;
    }
    result.body.append(buffer, received);
  }
  InternetCloseHandle(request);
  InternetCloseHandle(connection);
  InternetCloseHandle(internet);
  return result;
}

std::wstring AuthManager::ErrorFromResponse(const HttpResult& response) {
  if (!response.transportError.empty()) return response.transportError;
  const auto root = ParseJson(response.body);
  for (const auto* key : {L"msg", L"message", L"error_description", L"error"}) {
    const auto value = root[key].asString();
    if (!value.empty()) return value;
  }
  if (response.status == 429) return L"Too many account requests. Try again shortly.";
  if (response.status == 401 || response.status == 400) return L"Email or password was not accepted.";
  if (response.status >= 500) return L"The account service is temporarily unavailable.";
  return response.status ? L"Account request failed (HTTP " + std::to_wstring(response.status) + L")."
                         : L"Account request failed.";
}

}  // namespace chatter::net
