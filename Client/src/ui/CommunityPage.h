#pragma once

#include <array>
#include <future>
#include <map>
#include <string>
#include <vector>

#include "net/Community.h"
#include "ui/CommunityPreview.h"
#include "ui/ControllerTextures.h"
#include "ui/Host.h"
#include "ui/Ui.h"

namespace chatter::ui {

class CommunityPage {
 public:
  void Draw(Context& ui, Rect body, PageContext& ctx);
  void Browse(bool skins);
  void Leave();
  void SkinSaved(PageContext& ctx, bool success);
  bool modalOpen() const { return confirm_ != Confirm::None; }
  bool busy() const { return worker_.valid(); }
  uint64_t view() const { return static_cast<uint64_t>(screen_) << 2 | static_cast<uint64_t>(tab_); }

 private:
  using Item = net::MarketItem;
  using Digest = std::array<uint8_t, 32>;
  enum class Screen { Library, Detail, Local, SignIn, Publish, Report };
  enum class Confirm { None, ReplaceSkin, Remove };
  enum class State { Available, Installed, Current, Update, Unversioned };
  enum class Job { Catalog, Preview, Install, Request, Verify, Logout, ReadSkin, Publish, Report };
  struct Result {
    net::CommunityResult response;
    Profile pack;
    ControllerTexture image;
    Digest source{};
  };
  template<class Work> void Start(Job job, Work work);
  void Poll(Context& ui, PageContext& ctx);
  void Go(Context& ui, Screen screen);
  void ClearPreview();
  void Refresh();
  void Filter(const Config& config);
  void Fetch(const Item& item, bool preview, PageContext& ctx);
  void Favorite(const Item& item, PageContext& ctx);
  void RecordInstall(int64_t id, Config& config);
  State Status(int64_t id, int style, PageContext& ctx) const;
  void Install(Context& ui, const Item& item, PageContext& ctx);
  void DrawConfirmation(Context& ui, PageContext& ctx);
  void DrawLocal(Context& ui, Rect area, PageContext& ctx);
  void DrawLibrary(Context& ui, Rect area, PageContext& ctx);
  void DrawInstalled(Context& ui, Rect area, PageContext& ctx);
  void DrawDetail(Context& ui, Rect area, PageContext& ctx);
  void DrawSignIn(Context& ui, Rect area);
  void DrawSubmission(Context& ui, Rect area, PageContext& ctx);
  void DrawReport(Context& ui, Rect area);

  std::future<Result> worker_;
  Job job_ = Job::Catalog;
  Screen screen_ = Screen::Library;
  bool initialized_ = false, dirty_ = true;
  int tab_ = 0, kind_ = 0, order_ = 0, controller_ = 0, style_ = 0;
  std::wstring query_, catalogError_, error_;
  std::vector<Item> catalog_;
  std::vector<size_t> matches_;
  uint64_t configRevision_ = 0;
  Item selected_{};
  Confirm confirm_ = Confirm::None;
  std::wstring localProfile_;
  bool discardDownload_ = false;
  int pendingStyle_ = -1;
  uint64_t targetRevision_ = 0, localRevision_ = 0;
  Digest previewSource_{};
  std::map<int64_t, Digest> checkedSkins_;
  std::map<int64_t, std::wstring> checkedPacks_;

  CommunityPreview preview_;
  Profile pack_;
  ControllerTexture image_;
  std::string upload_, cookie_;
  std::wstring email_, code_, title_, reason_;
  bool codeSent_ = false, uploadSkin_ = false, consent_ = false;
};

}  // namespace chatter::ui
