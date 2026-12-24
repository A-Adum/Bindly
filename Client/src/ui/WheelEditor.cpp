#include "ui/WheelEditor.h"

#include <algorithm>
#include <cmath>

#include <utility>
#include "input/RadialSelection.h"

namespace chatter::ui {

WheelGeometry ComputeWheelGeometry(const WheelBox& box) {
  WheelGeometry g;
  g.cx = box.x + box.w * 0.5f;
  g.cy = box.y + box.h * 0.5f;
  const float extent = std::max(80.0f, std::min(box.w, box.h));
  g.outerRadius = extent * 0.5f;
  // Match the annular artwork: a non-interactive hub, then a ring of label centres.
  g.cardRadius = g.outerRadius * 0.71f;
  g.hubRadius = g.outerRadius * 0.44f;
  g.cardW = extent * 0.23f;
  g.cardH = extent * 0.11f;
  return g;
}

void SectorCardCenter(const WheelGeometry& g, int sector, float* outX, float* outY) {
  const float angle = RadialSectorCenterDeg(sector);
  // Screen space: angle 0 is up, so cos drives -Y and sin drives +X.
  const float rad = angle * 3.14159265358979323846f / 180.0f;
  if (outX) *outX = g.cx + std::sin(rad) * g.cardRadius;
  if (outY) *outY = g.cy - std::cos(rad) * g.cardRadius;
}

WheelBox SectorCardBox(const WheelGeometry& g, int sector) {
  float px = 0.0f, py = 0.0f;
  SectorCardCenter(g, sector, &px, &py);
  return {px - g.cardW * 0.5f, py - g.cardH * 0.5f, g.cardW, g.cardH};
}

int SectorAtPoint(const WheelGeometry& g, float px, float py) {
  const float dx = px - g.cx;
  const float dy = py - g.cy;
  const float dist = std::sqrt(dx * dx + dy * dy);
  if (dist < g.hubRadius || dist > g.outerRadius) return kWheelNoSector;
  // RadialAngleDeg takes Y as down-positive, which is exactly screen space.
  return RadialSectorForAngle(RadialAngleDeg(dx, dy));
}

void WheelEditorState::Begin(size_t wheel, int sector, uint32_t slotId, float x, float y) {
  dragWheel = wheel;
  dragSector = sector;
  dragSlotId = slotId;
  dragging = false;
  grabX = x;
  grabY = y;
  pointerX = x;
  pointerY = y;
}

bool WheelEditorState::Update(float x, float y) {
  pointerX = x;
  pointerY = y;
  if (!held()) return false;
  if (!dragging) {
    const float dx = x - grabX;
    const float dy = y - grabY;
    if (dx * dx + dy * dy >= kWheelDragThreshold * kWheelDragThreshold) dragging = true;
  }
  return dragging;
}

void WheelEditorState::Clear() {
  dragWheel = kWheelNone;
  dragSector = kWheelNoSector;
  dragSlotId = 0;
  dragging = false;
}

WheelDrop ResolveWheelDrop(size_t fromWheel, int fromSector, size_t toWheel, int toSector,
                           bool targetOccupied) {
  WheelDrop drop;
  const int sectors = static_cast<int>(kRadialSectorCount);
  if (fromSector < 0 || fromSector >= sectors) return drop;
  if (toSector < 0 || toSector >= sectors) return drop;
  if (fromWheel == kWheelNone || toWheel == kWheelNone) return drop;
  if (fromWheel == toWheel && fromSector == toSector) return drop;

  drop.fromWheel = fromWheel;
  drop.fromSector = static_cast<size_t>(fromSector);
  drop.toWheel = toWheel;
  drop.toSector = static_cast<size_t>(toSector);
  drop.action = targetOccupied ? WheelDropAction::Swap : WheelDropAction::Move;
  return drop;
}

void WheelHistory::Prepare(const Profile& profile, WheelSelection selection, const Profile* destination) {
  auto& change = pending_.emplace();
  change.profileId = profile.id;
  change.selection = selection;
  change.wheels = profile.wheels;
  if (destination) {
    change.destinationId = destination->id;
    change.destination = destination->wheels;
  }
}

void WheelHistory::Commit() {
  if (!pending_) return;
  constexpr size_t kLimit = 32;
  changes_.resize(cursor_);
  if (changes_.size() == kLimit) changes_.erase(changes_.begin());
  changes_.push_back(std::move(*pending_));
  pending_.reset();
  cursor_ = changes_.size();
}

bool WheelHistory::Step(bool redo, Config& config, WheelSelection& selection) {
  if (redo ? !canRedo() : !canUndo()) return false;
  auto& change = changes_[redo ? cursor_ : cursor_ - 1];
  if (config.activeProfileId != change.profileId) return false;
  auto find = [&](const std::wstring& id) {
    return std::find_if(config.profiles.begin(), config.profiles.end(),
                        [&](const Profile& p) { return p.id == id; });
  };
  auto source = find(change.profileId);
  if (source == config.profiles.end()) return false;
  if (!change.destinationId.empty()) {
    auto destination = find(change.destinationId);
    if (destination == config.profiles.end()) return false;
    destination->wheels.swap(change.destination);
  }
  source->wheels.swap(change.wheels);
  std::swap(selection, change.selection);
  cursor_ = redo ? cursor_ + 1 : cursor_ - 1;
  pending_.reset();
  return true;
}

}  // namespace chatter::ui
