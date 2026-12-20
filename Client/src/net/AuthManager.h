// Chatter - optional Supabase email/password account client.
#pragma once

#include <windows.h>

#include <cstdint>
#include <functional>
#include <mutex>
#include <string>
#include <string_view>
#include <thread>

namespace chatter::net {

enum class AuthStatus {
  Unconfigured,
  SignedOut,
  VerificationPending,
  SignedIn,
};

enum class AuthOperation {
  None,
  RestoreSession,
  SignUp,
  SignIn,
  ResendVerification,
  PasswordReset,
  RefreshUser,
  SignOut,
};

struct AuthUser {
  std::wstring id;
  std::wstring email;
  std::wstring username;
  std::wstring createdAt;
  bool emailConfirmed = false;
};

struct AuthSnapshot {
  AuthStatus status = AuthStatus::Unconfigured;
  AuthOperation operation = AuthOperation::None;
  bool busy = false;
  AuthUser user;
  std::wstring pendingEmail;
  std::wstring message;
  std::wstring error;
  uint64_t revision = 0;
};

// Pure local validation. The server remains authoritative.
bool IsValidAccountUsername(std::wstring_view username);
bool LooksLikeEmailAddress(std::wstring_view email);

class AuthManager {
 public:
  AuthManager();
  ~AuthManager();

  AuthManager(const AuthManager&) = delete;
  AuthManager& operator=(const AuthManager&) = delete;

  void SetNotifyWindow(HWND hwnd);
  AuthSnapshot Snapshot() const;
  bool configured() const { return configured_; }

  // Restores a previously saved refresh token. Safe to call once at startup.
  bool InitializeAsync();
  bool SignUp(std::wstring email, std::wstring password, std::wstring username);
  bool SignIn(std::wstring email, std::wstring password);
  bool ResendVerification(std::wstring email);
  bool SendPasswordReset(std::wstring email);
  bool RefreshUser();
  bool SignOut();

 private:
  struct ClientConfig {
    std::wstring url;
    std::wstring publishableKey;
    std::wstring redirectUrl;
  };

  struct HttpResult {
    DWORD status = 0;
    std::string body;
    std::wstring transportError;
  };

  bool Start(AuthOperation operation, std::function<void()> worker);
  void Notify();
  void SetResult(AuthStatus status, AuthOperation operation, AuthUser user,
                 std::wstring pendingEmail, std::wstring message, std::wstring error);
  void FinishPreservingStatus(AuthOperation operation, std::wstring message, std::wstring error);

  HttpResult Request(std::wstring_view method, std::wstring_view endpoint,
                     std::string_view body, std::wstring_view accessToken = {},
                     std::wstring_view redirectTo = {}) const;
  bool AdoptSession(const std::string& body, AuthOperation operation, std::wstring* error);
  bool RefreshWithToken(std::wstring refreshToken, AuthOperation operation, bool restoring);
  void ClearSessionCredentials(bool clearPersisted);
  static std::wstring ErrorFromResponse(const HttpResult& response);

  ClientConfig config_;
  bool configured_ = false;
  mutable std::mutex mutex_;
  AuthSnapshot state_;
  std::wstring accessToken_;
  std::wstring refreshToken_;
  HWND notifyWindow_ = nullptr;
  std::thread worker_;
};

}  // namespace chatter::net
