// Chatter - small retained-state immediate-mode widget toolkit over Direct2D.
//
// Why immediate mode: the widget tree is described by code every frame, but a frame only
// happens when something actually changed (input message, timer tick that the app asked
// for, or an explicit RequestRepaint). Per-widget state that must survive frames (text
// caret, scroll offset, open dropdown) is kept in the Context, keyed by a stable Id, so
// nothing is rebuilt or reallocated for a small state change.
#pragma once

#include <cstdint>
#include <functional>
#include <string>
#include <string_view>
#include <unordered_map>
#include <vector>

#include "ui/ControllerArt.h"
#include "ui/Motion.h"
#include "ui/Renderer.h"
#include "ui/WheelArt.h"

namespace chatter::ui {

// ---------------------------------------------------------------- ids ------
using Id = uint64_t;

constexpr Id Hash(std::string_view s, uint64_t salt = 0) {
  uint64_t h = 1469598103934665603ull ^ salt * 1099511628211ull;
  for (char c : s) {
    h ^= static_cast<uint64_t>(static_cast<unsigned char>(c));
    h *= 1099511628211ull;
  }
  return h ? h : 1;
}
// Stable id for the n-th instance of a widget kind, e.g. Id2("slot.bind", slotId).
constexpr Id Id2(std::string_view s, uint64_t index) { return Hash(s, index + 1); }

// ---------------------------------------------------------------- rect -----
struct Rect {
  float x = 0, y = 0, w = 0, h = 0;
  constexpr Rect() = default;
  constexpr Rect(float x_, float y_, float w_, float h_) : x(x_), y(y_), w(w_), h(h_) {}

  float right() const { return x + w; }
  float bottom() const { return y + h; }
  float cx() const { return x + w * 0.5f; }
  float cy() const { return y + h * 0.5f; }
  bool  empty() const { return w <= 0.0f || h <= 0.0f; }
  bool  contains(float px, float py) const {
    return px >= x && px < x + w && py >= y && py < y + h;
  }
  Rect inset(float d) const { return {x + d, y + d, w - 2 * d, h - 2 * d}; }
  Rect inset(float dx, float dy) const { return {x + dx, y + dy, w - 2 * dx, h - 2 * dy}; }
  Rect insetLTRB(float l, float t, float r, float b) const {
    return {x + l, y + t, w - l - r, h - t - b};
  }
  Rect offset(float dx, float dy) const { return {x + dx, y + dy, w, h}; }
  Rect withW(float nw) const { return {x, y, nw, h}; }
  Rect withH(float nh) const { return {x, y, w, nh}; }
  Rect rightAligned(float nw) const { return {x + w - nw, y, nw, h}; }
  Rect centeredV(float nh) const { return {x, y + (h - nh) * 0.5f, w, nh}; }
  Rect intersect(const Rect& o) const;

  // Layout helpers: carve a strip off this rect and shrink it in place.
  Rect CutTop(float amount);
  Rect CutBottom(float amount);
  Rect CutLeft(float amount);
  Rect CutRight(float amount);

  D2D1_RECT_F d2d() const { return D2D1::RectF(x, y, x + w, y + h); }
};

// --------------------------------------------------------------- input -----
struct KeyPress {
  uint32_t vk = 0;
  uint32_t mods = 0;  // Mod:: mask
  constexpr KeyPress() = default;
  constexpr KeyPress(uint32_t v, uint32_t m) : vk(v), mods(m) {}
};

struct InputState {
  float mouseX = -1.0f, mouseY = -1.0f;
  bool  mouseInside = false;
  bool  leftDown = false;        // current physical state
  bool  leftPressed = false;     // went down during this frame's message batch
  bool  leftReleased = false;
  bool  leftDoubleClick = false;
  bool  rightPressed = false;
  float wheel = 0.0f;            // notches, positive = up
  std::wstring          chars;   // WM_CHAR text for the focused widget
  std::vector<KeyPress> keys;    // WM_KEYDOWN for the focused widget / shortcuts

  void ClearTransient();
};

// ---------------------------------------------------------------- text -----
enum class FontRole {
  Body,         // Default text and control labels
  BodyStrong,   // Row titles and button labels
  Small,        // Descriptions and secondary text
  SmallStrong,  // Badges and compact labels
  Caption,      // Short section labels
  Title,        // Page and dialog titles
  Heading,      // Section headings
  Large,        // 26 semibold — big numbers
  Mono,         // 12.5 monospace
  MonoSmall,    // 11 monospace
  Icon,         // 14 icon font
  IconSmall,    // 11 icon font
  IconLarge,    // 22 icon font
  Nav,          // 14 semibold — sidebar navigation items
};

enum class Align { Left, Center, Right };

struct TextStyle {
  FontRole     font = FontRole::Body;
  D2D1_COLOR_F color = theme::kText;
  Align        align = Align::Left;
  bool         vcenter = true;   // vertically center inside the rect
  bool         wrap = false;
  bool         ellipsis = true;  // trim overflow with an ellipsis
};

// ------------------------------------------------------------- widgets -----
// Primary: filled accent. Secondary: quiet filled control. Outline: rounded pill with a
// border (toolbar/footer actions). Ghost: no chrome until hovered. Danger/Success: tinted.
enum class ButtonVariant { Primary, Secondary, Ghost, Danger, Success, Outline };

struct ButtonOpts {
  ButtonVariant  variant = ButtonVariant::Secondary;
  bool           enabled = true;
  bool           active = false;          // "currently selected" look
  const wchar_t* icon = nullptr;          // icon-font glyph drawn before the label
  Align          align = Align::Center;
  float          radius = theme::kRadiusControl;
  const wchar_t* tooltip = nullptr;       // shown after a short hover
};

struct TextBoxOpts {
  std::wstring   placeholder;
  bool           multiline = false;
  bool           enabled = true;
  size_t         maxLength = 256;
  FontRole       font = FontRole::Body;
  bool           selectAllOnFocus = false;
  bool           password = false;      // mask rendering and block clipboard copy/cut
  const wchar_t* tooltip = nullptr;
  const wchar_t* icon = nullptr;        // leading glyph, e.g. icon::kSearch
};

class Context {
 public:
  // ---- frame ----
  void  BeginFrame(Renderer& renderer, const InputState& input);
  void  EndFrame();
  Rect  bounds() const { return bounds_; }
  float scale() const { return scale_; }
  // Raw pointer and button state, for surfaces that hit-test themselves instead of using
  // the rect-based widgets (the radial wheel editor). Read-only on purpose: the widget
  // layer still owns hot/active/focus arbitration.
  const InputState& input() const {
    static const InputState blocked{};
    return inert_ ? blocked : in_;
  }
  bool interactive() const { return !inert_ && !openDropdown_; }
  bool ConsumeKey(uint32_t vk, uint32_t mods = 0);
  bool keyboardFocus() const { return focus_ && tabFocus_; }

  // Repaint bookkeeping. The window asks these after EndFrame().
  void RequestRepaint() { repaint_ = true; }
  bool repaintRequested() const { return repaint_; }
  bool wantsCaretTimer() const { return focus_ != 0 && focusIsText_; }
  // A widget consumed the click, so the window must not start a caption drag etc.
  bool mouseConsumed() const { return mouseConsumed_; }

  // ---- motion ----
  // State is keyed by id and advances once per frame, repainting until it settles. An id
  // that was not drawn in the previous frame starts over: at `from` when given, otherwise
  // at the target, so widgets scrolled into view never replay a transition.
  float Animate(Id id, float target, float ms, float from = -1.0f);
  // Exponential follow for positions; settles within `epsilon` of the target.
  float Glide(Id id, float target, float epsilon);
  // Draws everything up to the matching EndFx() faded, shifted and scaled about a point.
  // Returns the depth to hand to EndFx(). Hit testing keeps using untransformed rects.
  size_t BeginFx(float opacity, float dx, float dy, float zoom = 1.0f, float cx = 0, float cy = 0);
  void   EndFx(size_t depth = 0);
  // BeginFx() that eases content in from an offset the first time `id` is drawn.
  size_t Enter(Id id, float dx, float dy);

  // Cursor the window should set for the current pointer position.
  enum class Cursor { Arrow, Hand, Text, SizeWE, SizeNS };
  Cursor cursor() const { return cursor_; }

  // ---- primitives ----
  void FillRect(const Rect& r, const D2D1_COLOR_F& c);
  void FillRound(const Rect& r, float radius, const D2D1_COLOR_F& c);
  void StrokeRound(const Rect& r, float radius, const D2D1_COLOR_F& c, float width = 1.0f);
  void FillCircle(float cx, float cy, float radius, const D2D1_COLOR_F& c);
  void Line(float x0, float y0, float x1, float y1, const D2D1_COLOR_F& c, float width = 1.0f);
  void Wheel(float x, float y, float radius, WheelArt::Sectors sectors);
  // A non-null selection turns the live preview into an editable chord.
  void Controller(const Rect& area, int style, const ControllerSkin& skin, const ControllerTexture& texture,
                  const ControllerDiagnostics& input, uint32_t* selection = nullptr);
  // A preview owns its artwork: its texture revisions are unrelated to the live controller.
  bool ControllerPreview(ControllerArt& art, const Rect& area, int style, const ControllerTexture& texture) {
    return rt_ && !area.empty() && art.Draw(rt_, renderer_->dwrite(), area.d2d(), style,
        style == 1 ? kPlayStationColors : kXboxColors, texture, {});
  }
  // One cache per immutable image. Discard it when the preview changes.
  struct ImageCache {
    ComPtr<ID2D1Bitmap> bitmap;
    uint64_t generation = 0;
  };
  bool ImagePreview(ImageCache& cache, const Rect& destination, const ControllerTexture& image);
  // Ring progress indicator, t in [0,1]; used for the cooldown badge.
  void Ring(float cx, float cy, float radius, float thickness, float t,
            const D2D1_COLOR_F& track, const D2D1_COLOR_F& fill);
  void Text(const Rect& r, std::wstring_view text, const TextStyle& style);
  D2D1_SIZE_F Measure(std::wstring_view text, FontRole font, float maxWidth = 1e6f,
                      bool wrap = false);
  void PushClip(const Rect& r);
  void PopClip();

  // ---- composite widgets ----
  bool Button(Id id, const Rect& r, std::wstring_view label, const ButtonOpts& opts = {});
  bool IconButton(Id id, const Rect& r, const wchar_t* glyph, const ButtonOpts& opts = {});
  // Card background with hover/press feedback; returns true when clicked.
  bool Card(Id id, const Rect& r, bool clickable, bool selected = false,
            const D2D1_COLOR_F* tint = nullptr);
  bool Toggle(Id id, const Rect& r, bool* value, bool enabled = true);
  bool Slider(Id id, const Rect& r, int* value, int minV, int maxV,
              std::wstring_view suffix = L"", bool enabled = true);
  // Returns true when `text` was modified this frame.
  bool TextBox(Id id, const Rect& r, std::wstring* text, const TextBoxOpts& opts = {});
  bool Dropdown(Id id, const Rect& r, int* index, const std::vector<std::wstring>& items,
                bool enabled = true);
  bool Stepper(Id id, const Rect& r, int* value, int minV, int maxV, int step,
               std::wstring_view suffix, bool enabled = true);
  bool Checkbox(Id id, const Rect& r, bool* value, std::wstring_view label,
                bool enabled = true);
  void Badge(const Rect& r, std::wstring_view text, const D2D1_COLOR_F& bg,
             const D2D1_COLOR_F& fg, FontRole font = FontRole::SmallStrong);
  // Segmented control: one choice out of a few short options. Returns true on change.
  bool Segmented(Id id, const Rect& r, int* index, const std::vector<std::wstring>& items,
                 bool enabled = true);
  // Measures the pill a Badge with this text needs.
  float BadgeWidth(std::wstring_view text, FontRole font = FontRole::SmallStrong) const;
  void ProgressBar(const Rect& r, float t, const D2D1_COLOR_F& fill);
  // Sidebar item. `glyph` may be null for a text-only item.
  bool NavItem(Id id, const Rect& r, const wchar_t* glyph, std::wstring_view label,
               bool active, std::wstring_view trailingBadge = L"");
  // The active item's pill, which slides between items. Draw before the NavItems.
  void NavHighlight();
  // Small dim label above a group of rows or nav items ("Application", "Gameplay").
  void SectionLabel(const Rect& r, std::wstring_view text);
  // Bold in-page section heading ("Display mode"). Draw it in a ~26 DIP strip.
  void SectionHeading(const Rect& r, std::wstring_view text);
  // Flat setting row: title + optional description on the left, a control on the right,
  // and a hairline below when `divider`. No background. Returns the control rect,
  // `controlWidth` wide and kControlHeight tall, vertically centred.
  Rect FieldRow(const Rect& r, std::wstring_view title, std::wstring_view description,
                float controlWidth, bool divider = true);
  // Same as FieldRow but inside its own bordered panel; for a lone row outside a list.
  Rect SettingRow(const Rect& r, std::wstring_view title, std::wstring_view description,
                  float controlWidth);
  // Bordered flat surface for a distinct object (wheel canvas, preview, summary).
  void Panel(const Rect& r, bool raised = false);
  void HLine(float x0, float x1, float y, const D2D1_COLOR_F& c = theme::kDivider);
  void VLine(float x, float y0, float y1, const D2D1_COLOR_F& c = theme::kDivider);
  // Soft drop shadow under a rounded rect (stacked translucent layers).
  void Shadow(const Rect& r, float radius, float spread = 14.0f, float alpha = 0.32f);
  void StatusDot(float cx, float cy, const D2D1_COLOR_F& color, float radius = 4.0f);
  void Icon(const Rect& r, const wchar_t* glyph, const D2D1_COLOR_F& color,
            FontRole font = FontRole::Icon);
  // Centred icon + title + one line of guidance, for lists with nothing in them.
  void EmptyState(const Rect& r, const wchar_t* glyph, std::wstring_view title,
                  std::wstring_view body);
  // Dims the page and draws a raised modal card of the given size, centred in `bounds`.
  // Returns the card's content rect (padding applied). Call from a Defer()ed callback.
  Rect Modal(const Rect& bounds, float width, float height, std::wstring_view title = L"",
             std::wstring_view subtitle = L"");

  // ---- scrolling ----
  // Returns the current scroll offset in DIPs; content must be laid out at
  // (view.y - offset). Always pair with EndScroll().
  float BeginScroll(Id id, const Rect& view, float contentHeight);
  void  EndScroll();
  void  ScrollTo(Id id, float offset);

  // ---- focus ----
  void SetFocus(Id id, bool isTextField);
  void ClearFocus();
  bool HasFocus(Id id) const { return focus_ == id; }
  Id   focus() const { return focus_; }

  // ---- layers ----
  // Widgets drawn between BeginInert()/EndInert() ignore all input (used for the content
  // behind a modal). Nestable.
  void BeginInert();
  void EndInert();
  void DimBackground(float alpha = 0.66f);
  // Runs `fn` at EndFrame() so popups paint above everything else.
  void Defer(std::function<void()> fn);

  // Hover tooltips float under their control after a short delay. While one is waiting
  // to appear the window must keep a repaint timer running.
  bool tooltipPending() const { return tooltipPending_; }

 private:
  friend bool DrawColorPicker(Context&, Id, Rect, uint32_t&);
  friend class CalibrationPage;
  struct TabStop { Id id; bool text; };
  void RegisterTabStop(Id id, const Rect& r, bool text);
  void MoveFocus(bool backward);
  std::vector<TabStop> tabStops_;
  bool tabFocus_ = false;
  bool revealFocus_ = false;
  Rect focusRect_{};
  Rect focusClip_{};
  struct TextState {
    size_t caret = 0;
    size_t anchor = 0;
    float  scrollX = 0.0f;
    float  scrollY = 0.0f;
    float layoutWidth = 1.0f;
    bool dragging = false;
    wchar_t pendingHighSurrogate = 0;
  };
  struct ScrollState {
    float offset = 0.0f;
    float content = 0.0f;
    float view = 0.0f;
    bool  dragging = false;
    float dragStart = 0.0f;
    float dragOffset = 0.0f;
    float shown = 0.0f;       // eased position on screen; `offset` is where it is heading
    uint64_t frame = 0;
  };
  struct AnimState {
    float value = 0.0f;
    uint64_t frame = 0;
  };
  struct FxState {
    D2D1_MATRIX_3X2_F transform;
    bool layer;
    size_t clips;
  };
  struct ModalState {
    Id id = 0;
    Rect card{};
    Rect dim{};
  };

  IDWriteTextFormat* Format(FontRole role);
  ID2D1Brush*        Brush(const D2D1_COLOR_F& c);
  bool  Hovered(const Rect& r) const;   // respects clip stack + inert layer
  void  SetTooltip(const Rect& anchor, const wchar_t* text);
  void  DrawTooltip();
  AnimState& Track(Id id, float initial, bool* advance);
  float Hover(Id id, bool hovered) { return Smooth(Animate(Id2("hover", id), hovered ? 1.0f : 0.0f, 110)); }
  // Popups are described by code that stops running once they close, so their exits replay
  // the last picture: a paint callback for dropdowns, a bitmap for modals.
  void  DrawDropdownExit();
  void  UpdateModalExit();
  void  CaptureModal(const Rect& card);
  bool  Clicked(Id id, const Rect& r, bool enabled);
  bool  Pressed(Id id) const { return active_ == id; }
  float CaretPhase() const;
  bool  EditText(Id id, std::wstring* text, const TextBoxOpts& opts, TextState& st);
  void  DrawScrollbar(const Rect& view, ScrollState& st, Id id);
  ComPtr<IDWriteTextLayout> Layout(std::wstring_view text, FontRole font,
                                  float width, float height, bool wrap);

  WheelArt    wheel_;
  ControllerArt controller_;
  Renderer*   renderer_ = nullptr;
  ID2D1RenderTarget* rt_ = nullptr;
  InputState  in_;
  Rect        bounds_{};
  float       scale_ = 1.0f;
  bool        repaint_ = false;
  bool        mouseConsumed_ = false;
  Cursor      cursor_ = Cursor::Arrow;
  Id          hot_ = 0;
  Id          active_ = 0;
  Id          focus_ = 0;
  bool        focusIsText_ = false;
  Id          openDropdown_ = 0;
  int         inert_ = 0;
  uint64_t    frameMs_ = 0;
  uint64_t    focusChangedMs_ = 0;
  uint64_t rendererGeneration_ = 0;
  uint64_t    frame_ = 1;
  double      frameTime_ = 0;
  float       dt_ = 0;             // animation time this frame advances, ms
  bool        motion_ = true;
  bool        moving_ = false;     // something is still in transition this frame
  bool        inputEvent_ = false; // click or key: widgets may stop drawing mid-frame
  Rect        navTarget_{};
  std::function<void()> dropdownPaint_;
  bool        dropdownPainted_ = false;
  float       dropdownShift_ = 0;
  std::vector<ModalState> modals_;
  ModalState  lastModal_;
  ComPtr<ID2D1Bitmap> modalShot_;
  Rect        modalShotRect_{};
  bool focusSeen_ = false;
  bool dropdownSeen_ = false;
  Id interactionOwner_ = 0;
  Rect dropdownAnchor_{};
  Rect dropdownPopup_{};
  float dropdownScroll_ = 0;  // rows, including fractional motion from precision wheels
  std::vector<Rect> scrollViews_;
  std::wstring hoverTooltip_;
  Rect         hoverTooltipAnchor_{};
  std::wstring shownTooltip_;           // tooltip whose delay is running / elapsed
  uint64_t     tooltipSinceMs_ = 0;
  bool         tooltipPending_ = false;

  std::vector<Rect>                      clipStack_;
  std::vector<Id>                        scrollStack_;
  std::vector<std::function<void()>>     deferred_;
  std::unordered_map<Id, TextState>      textStates_;
  std::unordered_map<Id, ScrollState>    scrollStates_;
  std::unordered_map<Id, AnimState>      anims_;
  std::vector<FxState>                   fx_;
  ComPtr<ID2D1LinearGradientBrush> pickerWhite_, pickerBlack_, pickerHue_;
  std::unordered_map<uint32_t, ComPtr<ID2D1SolidColorBrush>> brushes_;
  std::unordered_map<int, ComPtr<IDWriteTextFormat>>         formats_;
};

}  // namespace chatter::ui
