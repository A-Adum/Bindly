// Rank provider used by Dynamic Opponent Chats.
//
// Any HTTPS server implementing mmr-api-v2's skill route works
// (https://github.com/kalilamodow/mmr-api-v2):
//   GET <endpoint>?playerId=<Stats API PrimaryId>  ->  {"playlists":[{"id","mmr","tier","division"}]}
// The default is the public mmr-api-v2 instance. CHATTER_RANK_API_URL replaces it (for example
// with a self-hosted instance); CHATTER_RANK_API_KEY is sent as a bearer token if set.
// Do NOT compile a privileged/service-role/API secret into the desktop client.
#pragma once

namespace chatter::net {

inline constexpr wchar_t kOpponentRankApiEndpoint[] = L"https://mmr.kmdw.dev/get-skills";

}  // namespace chatter::net
