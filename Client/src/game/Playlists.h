// Chatter - the single Rocket League playlist mapping.
//
// Every playlist name shown in the UI, written into {playlist}, offered in the smart-rule
// editor, used to pick an opponent's rank, or exported in diagnostics comes from this
// table. Ids are Rocket League's Game.PlaylistId values as reported by the local Stats API.
#pragma once

#include <string>

namespace chatter::game {

struct PlaylistInfo {
  int id;
  const wchar_t* name;
  bool hasOpponents;  // false: solo modes (training, workshop) never have an opponent roster
  bool ruleChoice;    // offered in the smart-rule playlist dropdowns, in table order
  int rankPlaylist;   // competitive playlist whose rank/MMR describes players here; 0 = none
  bool matchmade = true;  // reached by searching, so Rocket League can requeue it after the match
};

inline constexpr PlaylistInfo kPlaylists[] = {
    // Ranked first: these keep the short names already used by {playlist} templates.
    {10, L"1v1", true, true, 10},
    {11, L"2v2", true, true, 11},
    {13, L"3v3", true, true, 13},
    {61, L"4v4 Quads", true, true, 61},
    {27, L"Hoops", true, true, 27},
    {28, L"Rumble", true, true, 28},
    {29, L"Dropshot", true, true, 29},
    {30, L"Snow Day", true, true, 30},
    {63, L"Ranked Heatseeker", true, true, 63},
    // Casual modes report the rank of their competitive counterpart.
    {1, L"Casual 1v1", true, true, 10},
    {2, L"Casual 2v2", true, true, 11},
    {3, L"Casual 3v3", true, true, 13},
    {4, L"Casual Chaos", true, true, 61},
    {6, L"Private Match", true, true, 0, false},
    {34, L"Tournament", true, true, 0, false},
    {7, L"Season", true, false, 0, false},
    {8, L"Exhibition", true, false, 0, false},
    {9, L"Training", false, false, 0, false},
    {15, L"Casual Snow Day", true, false, 30},
    {16, L"Rocket Labs", true, false, 0},
    {17, L"Casual Hoops", true, false, 27},
    {18, L"Casual Rumble", true, false, 28},
    {19, L"Workshop", false, false, 0, false},
    {20, L"Custom Training Editor", false, false, 0, false},
    {21, L"Custom Training", false, false, 0, false},
    {22, L"Custom Tournament", true, false, 0, false},
    {23, L"Casual Dropshot", true, false, 29},
    {24, L"Local Match", true, false, 0, false},
    {26, L"External Match", true, false, 0, false},
    {31, L"Ghost Hunt", true, false, 0},
    {32, L"Beach Ball", true, false, 0},
    {33, L"Spike Rush", true, false, 0},
    {35, L"Rocket Labs", true, false, 0},
    {37, L"Dropshot Rumble", true, false, 0},
    {38, L"Heatseeker", true, false, 63},
    {41, L"Boomer Ball", true, false, 0},
    {43, L"Heatseeker Doubles", true, false, 63},
    {44, L"Winter Breakaway", true, false, 0},
    {46, L"Gridiron", true, false, 0},
    {47, L"Super Cube", true, false, 0},
    {48, L"Tactical Rumble", true, false, 0},
    {49, L"Spring Loaded", true, false, 0},
    {50, L"Speed Demon", true, false, 0},
    {52, L"Gotham City Rumble", true, false, 0},
    {54, L"Knockout", true, false, 0},
    {62, L"Magnus Futball", true, false, 0},
    {68, L"G-Force Frenzy", true, false, 0},
    {72, L"Territory", true, false, 0},
    {73, L"Online Freeplay", false, false, 0, false},
    {74, L"Territory Doubles", true, false, 0},
    {80, L"Run It Back", true, false, 0},
    {81, L"Car Wars", true, false, 0},
    {83, L"Push the Puck", true, false, 0},
    {84, L"Possession", true, false, 0},
    {86, L"FC Showdown", true, false, 0},
    {87, L"Sacrifice", true, false, 0},
    {88, L"Jump Jam", true, false, 0},
};

inline constexpr int kOnlineFreePlay = 73;

inline const PlaylistInfo* FindPlaylist(int id) {
  for (const auto& playlist : kPlaylists)
    if (playlist.id == id) return &playlist;
  return nullptr;
}

inline std::wstring PlaylistName(int id) {
  if (const auto* playlist = FindPlaylist(id)) return playlist->name;
  return id > 0 ? L"Playlist " + std::to_wstring(id) : L"Unknown playlist";
}

// Unknown ids are assumed to be matches so a new mode never hides a real roster problem.
inline bool PlaylistHasOpponents(int id) {
  const auto* playlist = FindPlaylist(id);
  return !playlist || playlist->hasOpponents;
}

// Unknown ids are new limited-time modes, which are matchmade; 0 means not reported yet.
inline bool PlaylistIsMatchmade(int id) {
  const auto* playlist = FindPlaylist(id);
  return playlist ? playlist->matchmade : id > 0;
}

inline int RankPlaylist(int id) {
  const auto* playlist = FindPlaylist(id);
  return playlist ? playlist->rankPlaylist : 0;
}

}  // namespace chatter::game
