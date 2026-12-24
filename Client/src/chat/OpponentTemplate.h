// Chatter - pure dynamic opponent message template expansion.
#pragma once

#include <string>
#include <string_view>

#include "game/OpponentContext.h"

namespace chatter {

struct OpponentTemplateResult {
  bool valid = false;
  bool dynamic = false;
  std::wstring text;
  std::wstring error;
};

OpponentTemplateResult ResolveOpponentTemplate(std::wstring_view text,
                                               const game::OpponentPlayer* opponent,
                                               const game::OpponentSnapshot& match);

}  // namespace chatter
