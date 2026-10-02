#include "chat/OpponentTemplate.h"

#include <array>

#include "core/StringUtil.h"

namespace chatter {
namespace {

bool ReplaceAll(std::wstring& text, std::wstring_view token, std::wstring_view replacement) {
  bool changed = false;
  size_t pos = 0;
  while ((pos = text.find(token, pos)) != std::wstring::npos) {
    text.replace(pos, token.size(), replacement);
    pos += replacement.size();
    changed = true;
  }
  return changed;
}

bool Uses(std::wstring_view text, std::wstring_view token) {
  return text.find(token) != std::wstring_view::npos;
}

std::wstring PlatformFromId(std::wstring_view primaryId) {
  const size_t separator = primaryId.find(L'|');
  return separator == std::wstring_view::npos ? std::wstring{} : std::wstring(primaryId.substr(0, separator));
}

std::wstring DivisionText(int division) {
  static constexpr const wchar_t* kRoman[] = {L"I", L"II", L"III", L"IV"};
  if (division < 0 || division > 3) return {};
  return std::wstring(L"Division ") + kRoman[division];
}

}  // namespace

bool HasOpponentPlaceholders(std::wstring_view text) {
  static constexpr std::array<std::wstring_view, 9> kTokens{
      L"{name}", L"{player}", L"{rank}", L"{rank_short}", L"{rank_full}",
      L"{division}", L"{mmr}", L"{playlist}", L"{platform}"};
  for (auto token : kTokens) if (Uses(text, token)) return true;
  return false;
}

OpponentTemplateResult ResolveOpponentTemplate(std::wstring_view input,
                                               const game::OpponentPlayer* opponent,
                                               int playlistId) {
  OpponentTemplateResult out;
  if (!HasOpponentPlaceholders(input)) {
    out.valid = true;
    out.text.assign(input);
    return out;
  }
  if (!opponent) {
    // Playlist is match-level metadata and does not require an opponent target.
    std::wstring playlistOnly(input);
    ReplaceAll(playlistOnly, L"{playlist}", game::OpponentContext::PlaylistName(playlistId));
    if (!HasOpponentPlaceholders(playlistOnly)) {
      out.valid = true;
      out.text = std::move(playlistOnly);
    } else {
      out.error = L"No live opponent is available for this slot";
    }
    return out;
  }

  const bool needsRank = Uses(input, L"{rank}") || Uses(input, L"{rank_short}") ||
                         Uses(input, L"{rank_full}");
  const bool needsDivision = Uses(input, L"{division}") || Uses(input, L"{rank_full}");
  const bool needsMmr = Uses(input, L"{mmr}");
  std::wstring rank = opponent->rank;
  if (rank.empty() && opponent->tier >= 0) rank = game::OpponentContext::RankNameFromTier(opponent->tier);
  std::wstring rankShort = opponent->rankShort;
  if (rankShort.empty()) rankShort = game::OpponentContext::RankShortName(rank);
  const std::wstring division = DivisionText(opponent->division);

  if (needsRank && rank.empty()) {
    out.error = L"The selected opponent's rank is not available yet";
    return out;
  }
  if (needsDivision && division.empty()) {
    out.error = L"The selected opponent's division is not available yet";
    return out;
  }
  if (needsMmr && opponent->mmr < 0) {
    out.error = L"The selected opponent's MMR is not available yet";
    return out;
  }

  out.text.assign(input);
  ReplaceAll(out.text, L"{name}", opponent->name);
  ReplaceAll(out.text, L"{player}", opponent->name);
  ReplaceAll(out.text, L"{rank}", rank);
  ReplaceAll(out.text, L"{rank_short}", rankShort);
  ReplaceAll(out.text, L"{division}", division);
  ReplaceAll(out.text, L"{mmr}", opponent->mmr >= 0 ? std::to_wstring(opponent->mmr) : L"");
  ReplaceAll(out.text, L"{playlist}", game::OpponentContext::PlaylistName(playlistId));
  ReplaceAll(out.text, L"{platform}", PlatformFromId(opponent->primaryId));
  std::wstring fullRank = rank;
  if (!division.empty()) fullRank += L" " + division;
  ReplaceAll(out.text, L"{rank_full}", fullRank);
  out.valid = true;
  return out;
}

}  // namespace chatter
