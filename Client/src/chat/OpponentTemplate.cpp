#include "chat/OpponentTemplate.h"

#include <cstdlib>

#include "game/Playlists.h"

namespace chatter {
namespace {

std::wstring DivisionText(int division) {
  static constexpr const wchar_t* kRoman[] = {L"I", L"II", L"III", L"IV"};
  if (division < 0 || division > 3) return {};
  return std::wstring(L"Division ") + kRoman[division];
}

// Expand only the original template. A player's name or car containing braces
// is data, not another template. Unknown tokens stay literal for custom chats.
enum class Expansion { Literal, Expanded, Missing };

Expansion AppendValue(std::wstring& text, std::wstring_view token,
                      const game::OpponentPlayer* player, const game::OpponentSnapshot& match) {
  const auto append = [&](std::wstring_view value) {
    if (value.empty()) return Expansion::Missing;
    text += value;
    return Expansion::Expanded;
  };
  const auto number = [&](int value) {
    return value < 0 ? Expansion::Missing : append(std::to_wstring(value));
  };
  if (token == L"playlist") return append(game::PlaylistName(match.playlistId));
  if (token == L"goal_speed") return number(match.goalSpeedKph);
  if (token == L"team_score") {
    if (match.ourScore < 0 || match.theirScore < 0) return Expansion::Missing;
    return append(std::to_wstring(match.ourScore) + L"-" + std::to_wstring(match.theirScore));
  }
  if (token == L"time_left") {
    if (match.timeSeconds < 0) return Expansion::Missing;
    if (match.overtime) text += L"OT ";
    text += std::to_wstring(match.timeSeconds / 60);
    text += match.timeSeconds % 60 < 10 ? L":0" : L":";
    return number(match.timeSeconds % 60);
  }

  if (token == L"name" || token == L"player") return player ? append(player->name) : Expansion::Missing;
  if (token == L"car") return player ? append(player->car) : Expansion::Missing;
  if (token == L"accuracy") return player ? number(player->accuracy()) : Expansion::Missing;
  if (token == L"mmr_gap") {
    if (!player || player->mmr < 0 || match.localMmr < 0) return Expansion::Missing;
    return number(std::abs(player->mmr - match.localMmr));
  }
  using Player = game::OpponentPlayer;
  static constexpr struct { std::wstring_view name; int Player::*field; } fields[] = {
      {L"score", &Player::score}, {L"goals", &Player::goals}, {L"shots", &Player::shots},
      {L"assists", &Player::assists}, {L"saves", &Player::saves}, {L"touches", &Player::touches},
      {L"demos", &Player::demos}, {L"crossbar_hits", &Player::crossbarHits}, {L"mmr", &Player::mmr}};
  for (const auto& field : fields)
    if (token == field.name) return player ? number(player->*field.field) : Expansion::Missing;

  if (token == L"platform") {
    if (!player) return Expansion::Missing;
    const auto separator = player->primaryId.find(L'|');
    if (separator == std::wstring::npos) return Expansion::Missing;
    return append(std::wstring_view(player->primaryId).substr(0, separator));
  }
  if (token == L"division") return player ? append(DivisionText(player->division)) : Expansion::Missing;
  if (token == L"rank" || token == L"rank_short" || token == L"rank_full") {
    if (!player) return Expansion::Missing;
    if (token == L"rank_short" && !player->rankShort.empty()) return append(player->rankShort);
    const auto rank = player->rank.empty() ? game::OpponentContext::RankNameFromTier(player->tier) : player->rank;
    if (rank.empty()) return Expansion::Missing;
    if (token == L"rank_short") return append(game::OpponentContext::RankShortName(rank));
    if (token == L"rank_full") {
      const auto division = DivisionText(player->division);
      if (division.empty()) return Expansion::Missing;
      return append(rank + L" " + division);
    }
    return append(rank);
  }
  return Expansion::Literal;
}

}  // namespace

OpponentTemplateResult ResolveOpponentTemplate(std::wstring_view input,
                                               const game::OpponentPlayer* opponent,
                                               const game::OpponentSnapshot& match) {
  OpponentTemplateResult out;
  out.text.reserve(input.size());
  size_t start = 0;
  while (true) {
    const size_t open = input.find(L'{', start);
    if (open == input.npos) break;
    const size_t close = input.find_first_of(L"{}", open + 1);
    if (close == input.npos) break;
    out.text += input.substr(start, open - start);
    if (input[close] == L'{') {
      out.text += input.substr(open, close - open);
      start = close;
      continue;
    }
    const auto token = input.substr(open + 1, close - open - 1);
    const auto result = AppendValue(out.text, token, opponent, match);
    if (result == Expansion::Literal) {
      out.text += input.substr(open, close - open + 1);
    } else {
      out.dynamic = true;
      if (result == Expansion::Missing) {
        out.text.clear();
        out.error = L"Waiting for live data: {" + std::wstring(token) + L"}";
        return out;
      }
    }
    start = close + 1;
  }
  out.text += input.substr(start);
  out.valid = true;
  return out;
}

}  // namespace chatter
