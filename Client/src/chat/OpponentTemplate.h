// Chatter - pure dynamic opponent message template expansion.
#pragma once

#include <string>
#include <string_view>

#include "game/OpponentContext.h"

namespace chatter {

struct OpponentTemplateResult {
  bool valid = false;
  std::wstring text;
  std::wstring error;
};

bool HasOpponentPlaceholders(std::wstring_view text);
OpponentTemplateResult ResolveOpponentTemplate(std::wstring_view text,
                                               const game::OpponentPlayer* opponent,
                                               int playlistId);

}  // namespace chatter
