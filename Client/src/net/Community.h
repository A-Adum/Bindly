#pragma once

#include <cstdint>
#include <string>
#include <string_view>
#include <vector>

namespace chatter::net {

struct MarketItem {
  int64_t id = 0;
  bool skin = false;
  std::wstring title;
  int64_t downloads = 0;
};

struct CommunityResult {
  std::wstring error;
  std::vector<MarketItem> items;
  std::string bytes;   // Untrusted. Validate the pack or PNG before preview or install.
  std::string cookie;  // Opaque, memory only. Never log or persist this value.
  int64_t id = 0;
  bool expired = false;
};

// Synchronous; call on a worker thread. An empty error indicates success.
CommunityResult FetchMarket();
CommunityResult FetchItem(int64_t id, bool skin, bool preview);
CommunityResult FetchOfficial(const std::wstring& slug);
CommunityResult RequestCode(const std::wstring& email);
CommunityResult VerifyCode(const std::wstring& email, const std::wstring& code);
CommunityResult LogoutMarket(const std::string& cookie);
CommunityResult PublishItem(const std::string& cookie, const std::wstring& title, bool skin,
                            const std::string& bytes);
CommunityResult ReportItem(int64_t id, const std::wstring& reason);

// Wire format, independent of WinHTTP.
namespace community {
enum class Reply { Catalog, Pack, Skin, Verification, Submission, Confirmation };
CommunityResult ParseReply(Reply reply, unsigned status, std::string body, std::wstring_view setCookie = {});
std::string EncodeSubmission(const std::wstring& title, bool skin, const std::string& bytes);
}  // namespace community

}  // namespace chatter::net
