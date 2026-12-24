#pragma once

#include <array>
#include <string>
#include <vector>

#include "ui/Ui.h"

namespace chatter::ui {

// Reset before replacing the immutable preview, even if both images have the same revision.
class CommunityPreview {
 public:
  void Reset();
  void DrawPack(Context& ui, Rect area, const Profile& profile);
  void DrawSkin(Context& ui, Rect area, const ControllerTexture& image);
  // Use the install destination when the host already provides a style picker.
  void DrawSkin(Context& ui, Rect area, const ControllerTexture& image, int style);

 private:
  // Only generated captions are owned here. Authored text stays in the profile.
  struct Row {
    enum class Kind { Name, Channel, Detail, Rule, Message };
    Kind kind;
    size_t sector;
    std::wstring caption;
    size_t rule = 0, variant = 0;
    float top = 0, height = 0;

    FontRole Font() const;
    std::wstring_view Text(const QuickChatWheel& wheel) const;
  };

  void SelectWheel(const Profile& profile, size_t index);
  void Layout(Context& ui, const QuickChatWheel& wheel, float width);
  size_t DrawMessages(Context& ui, Rect view, const QuickChatWheel& wheel);
  void DrawWheel(Context& ui, Rect area, const QuickChatWheel& wheel, size_t hovered);
  void DrawImage(Context& ui, Rect area, Rect toolbar, const ControllerTexture& image, int style);
  void Jump(Context& ui, size_t sector);

  size_t wheel_ = 0, selected_ = 0;
  std::wstring page_, messageCount_;
  std::vector<Row> rows_;
  std::array<float, kRadialSectorCount> slotTops_{};
  float width_ = 0, contentHeight_ = 0, scroll_ = 0;
  ControllerArt skin_;
  Context::ImageCache fullImage_;
  int view_ = 0, zoom_ = 100;
  float panX_ = 0, panY_ = 0, grabX_ = 0, grabY_ = 0;
  bool dragging_ = false;
};

}  // namespace chatter::ui
