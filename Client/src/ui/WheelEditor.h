// Chatter - visual eight-sector wheel editor: geometry and interaction state.
//
// The wheel editor is a radial layout the user clicks and drags in, which means hit
// testing and drop resolution are real logic, not drawing. Both live here so the page
// only paints and so the rules are testable: "drop onto an occupied sector swaps, drop
// onto an empty sector moves" is exactly the kind of thing that silently regresses.
//
// Deliberately free of Direct2D and of ui::Rect, so this compiles into the test binary.
// UI-only state: nothing here is persisted.
#pragma once

#include <cstddef>
#include <cstdint>
#include <optional>
#include <vector>

#include "config/Model.h"

namespace chatter::ui {

// Below this many DIPs of pointer travel a press is still a click, not a drag. Without a
// threshold every click on a sector would start a drag and end as a no-op drop.
constexpr float kWheelDragThreshold = 6.0f;
constexpr int   kWheelNoSector = -1;
constexpr size_t kWheelNone = static_cast<size_t>(-1);

struct WheelBox {
  float x = 0.0f, y = 0.0f, w = 0.0f, h = 0.0f;
};

struct WheelGeometry {
  float cx = 0.0f, cy = 0.0f;
  float hubRadius = 0.0f;    // centre disc: clicking it selects nothing
  float outerRadius = 0.0f;  // beyond this, clicks miss the wheel
  float cardRadius = 0.0f;   // centre-to-sector-card distance
  float cardW = 0.0f, cardH = 0.0f;
};

// Fits the largest sensible wheel inside `box`, centred.
WheelGeometry ComputeWheelGeometry(const WheelBox& box);

// Card centre for a sector. Sector 0 is up, clockwise, matching the overlay.
void SectorCardCenter(const WheelGeometry& g, int sector, float* outX, float* outY);
WheelBox SectorCardBox(const WheelGeometry& g, int sector);

// Sector under a point, or kWheelNoSector for the hub and for anything outside the wheel.
// Angular, not per-card: the gaps between cards are still part of their sector, which is
// what makes the wheel feel like a wheel rather than eight buttons.
int SectorAtPoint(const WheelGeometry& g, float px, float py);

// Drag-and-drop interaction state for one wheel editor instance.
struct WheelEditorState {
  size_t   dragWheel = kWheelNone;
  int      dragSector = kWheelNoSector;
  uint32_t dragSlotId = 0;  // 0 while nothing is held
  bool     dragging = false;  // true once the drag threshold was passed
  float    grabX = 0.0f, grabY = 0.0f;
  float    pointerX = 0.0f, pointerY = 0.0f;

  void Begin(size_t wheel, int sector, uint32_t slotId, float x, float y);
  // Returns true once this press has become a real drag.
  bool Update(float x, float y);
  void Clear();
  bool held() const { return dragSlotId != 0; }
};

enum class WheelDropAction {
  None,  // dropped where it started, or onto an invalid target
  Move,  // target sector is free
  Swap,  // target sector is occupied
};

struct WheelDrop {
  WheelDropAction action = WheelDropAction::None;
  size_t          fromWheel = 0;
  size_t          fromSector = 0;
  size_t          toWheel = 0;
  size_t          toSector = 0;
};

// `toSector` may be kWheelNoSector (dropped on the hub or outside), which is a no-op.
WheelDrop ResolveWheelDrop(size_t fromWheel, int fromSector, size_t toWheel, int toSector,
                           bool targetOccupied);

struct WheelSelection {
  size_t wheel = 0;
  size_t sector = 0;
  size_t variant = 0;
};

// History only owns wheel data. A transfer is one edit affecting two profiles.
// Leave the id allocator moving forward: a new slot after Undo must never inherit
// a removed slot's cooldown. Replaying swaps data instead of copying it again.
class WheelHistory {
 public:
  void Prepare(const Profile& profile, WheelSelection selection, const Profile* destination = nullptr);
  void Commit();
  bool Step(bool redo, Config& config, WheelSelection& selection);
  bool canUndo() const { return cursor_ != 0; }
  bool canRedo() const { return cursor_ < changes_.size(); }

 private:
  struct Change {
    WheelSelection selection;
    std::wstring profileId;
    std::vector<QuickChatWheel> wheels;
    std::wstring destinationId;
    std::vector<QuickChatWheel> destination;
  };
  std::optional<Change> pending_;
  std::vector<Change> changes_;
  size_t cursor_ = 0;
};

}  // namespace chatter::ui
