// Optional rank-provider endpoint used by Dynamic Opponent Chats.
//
// Point this at your own HTTPS backend (for example an OmniStats-backed service) before
// shipping. Do NOT compile a privileged/service-role/API secret into the desktop client.
// CHATTER_RANK_API_URL and CHATTER_RANK_API_KEY override these values for development.
#pragma once

namespace chatter::net {

inline constexpr wchar_t kOpponentRankApiEndpoint[] = L"";

}  // namespace chatter::net
