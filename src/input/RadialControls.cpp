#include "input/RadialControls.h"

namespace chatter {

const wchar_t* RadialControlIssueText(RadialControlIssue issue) {
  switch (issue) {
    case RadialControlIssue::NextPrevOverlap:
      return L"Next and previous wheel share a button; one direction would be unreachable.";
    case RadialControlIssue::NextIsActivation:
      return L"Next wheel uses a button from the activation chord, which is held the whole "
             L"time, so it can never flip the wheel.";
    case RadialControlIssue::PrevIsActivation:
      return L"Previous wheel uses a button from the activation chord, which is held the "
             L"whole time, so it can never flip the wheel.";
    case RadialControlIssue::ConfirmOverlapsNav:
      return L"Confirm shares a button with wheel navigation; confirming would also flip "
             L"the wheel.";
    case RadialControlIssue::ConfirmIsActivation:
      return L"Confirm uses a button from the activation chord; releasing the chord already "
             L"sends the selection.";
    case RadialControlIssue::NavUnavailable:
      return L"This profile has several wheels but no navigation buttons, so only the first "
             L"wheel is reachable.";
    case RadialControlIssue::None:
      break;
  }
  return L"";
}

}  // namespace chatter
