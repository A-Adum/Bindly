#include <windows.h>
#include <wincodec.h>

#include <cassert>
#include <chrono>
#include <filesystem>
#include <string>
#include <vector>

#include "core/PathUtil.h"
#include "ui/ControllerArt.h"
#include "ui/ControllerTextures.h"
#include "ui/Renderer.h"

namespace {
using namespace chatter;
using namespace chatter::ui;
namespace fs = std::filesystem;

void SavePng(IWICImagingFactory* wic, IWICBitmapSource* bitmap, const fs::path& path) {
  ComPtr<IWICStream> stream;
  ComPtr<IWICBitmapEncoder> encoder;
  ComPtr<IWICBitmapFrameEncode> frame;
  assert(SUCCEEDED(wic->CreateStream(stream.put())));
  assert(SUCCEEDED(stream->InitializeFromFilename(path.c_str(), GENERIC_WRITE)));
  assert(SUCCEEDED(wic->CreateEncoder(GUID_ContainerFormatPng, nullptr, encoder.put())));
  assert(SUCCEEDED(encoder->Initialize(stream.get(), WICBitmapEncoderNoCache)));
  assert(SUCCEEDED(encoder->CreateNewFrame(frame.put(), nullptr)));
  assert(SUCCEEDED(frame->Initialize(nullptr)));
  assert(SUCCEEDED(frame->WriteSource(bitmap, nullptr)));
  assert(SUCCEEDED(frame->Commit()));
  assert(SUCCEEDED(encoder->Commit()));
}

void MakeSkin(IWICImagingFactory* wic, const fs::path& path, bool alpha, UINT width = 4) {
  // Distinct pixels across the shell; one translucent pixel catches straight-alpha uploads.
  const uint32_t colors[] = {0xffff3010, 0xffffcc00, 0xff0088ff, 0xffff0099,
                             0x80ff4000, 0xffff1066, 0xff8020ff, 0xff00ffff};
  const UINT bpp = alpha ? 4 : 3;
  std::vector<BYTE> data(width * 2 * bpp);
  for (UINT i = 0; i < width * 2; ++i) {
    const auto color = colors[alpha ? i % 8 : 7 - i % 8];
    for (UINT channel = 0; channel < bpp; ++channel)
      data[i * bpp + channel] = static_cast<BYTE>(color >> (8 * channel));
  }
  ComPtr<IWICBitmap> bitmap;
  const auto& format = alpha ? GUID_WICPixelFormat32bppBGRA : GUID_WICPixelFormat24bppBGR;
  assert(SUCCEEDED(wic->CreateBitmapFromMemory(width, 2, format, width * bpp,
                                             static_cast<UINT>(data.size()), data.data(), bitmap.put())));
  SavePng(wic, bitmap.get(), path);
}

void Finish(ControllerTextures& textures, bool success = true) {
  std::wstring error;
  assert(textures.Poll(error, std::chrono::seconds(5)));
  assert(error.empty() == success);
}

void Render(IWICImagingFactory* wic, ControllerTextures& textures, const char* proof) {
  ComPtr<IWICBitmap> canvas;
  ComPtr<ID2D1Factory> factory;
  ComPtr<IDWriteFactory> write;
  ComPtr<ID2D1RenderTarget> target;
  assert(SUCCEEDED(wic->CreateBitmap(800, 600, GUID_WICPixelFormat32bppPBGRA, WICBitmapCacheOnLoad, canvas.put())));
  assert(SUCCEEDED(D2D1CreateFactory(D2D1_FACTORY_TYPE_SINGLE_THREADED, factory.put())));
  assert(SUCCEEDED(DWriteCreateFactory(DWRITE_FACTORY_TYPE_SHARED, __uuidof(IDWriteFactory),
                                      reinterpret_cast<IUnknown**>(write.put()))));
  assert(SUCCEEDED(factory->CreateWicBitmapRenderTarget(canvas.get(), D2D1::RenderTargetProperties(), target.put())));
  target->SetTextAntialiasMode(D2D1_TEXT_ANTIALIAS_MODE_GRAYSCALE);
  ControllerArt editor, overlay;
  ControllerDiagnostics input;
  input.buttons = Pad::A | Pad::LB;
  input.rightX = .65f;
  auto draw = [&](bool textured) {
    target->BeginDraw();
    target->Clear(D2D1::ColorF(0, 0.f));
    for (int style : {0, 1}) {
      const auto& colors = style ? kPlayStationColors : kXboxColors;
      const float y = 300.f * style;
      const ControllerTexture none;
      const auto& image = textured ? textures.Get(style) : none;
      assert(editor.Draw(target.get(), write.get(), {0, y, 460, y + 300}, style, colors, image, input, Pad::X));
      assert(overlay.Draw(target.get(), write.get(), {470, y + 45, 790, y + 255}, style, colors, image, input));
    }
    assert(SUCCEEDED(target->EndDraw()));
  };
  auto pixel = [&](int x, int y) {
    const WICRect rect{x, y, 1, 1};
    uint32_t color;
    assert(SUCCEEDED(canvas->CopyPixels(&rect, 4, 4, reinterpret_cast<BYTE*>(&color))));
    return color;
  };
  draw(false);
  const auto xbox = pixel(105, 75), ps = pixel(105, 375);
  const auto live = pixel(363, 156), selected = pixel(339, 424);
  draw(true);
  assert(pixel(105, 75) != xbox && pixel(105, 375) != ps);
  assert(pixel(363, 156) == live && pixel(339, 424) == selected);
  for (int y : {0, 300}) {
    assert(pixel(230, y + 259) == 0 && pixel(15, y + 80) == 0);  // shell cutout and outside
    assert(pixel(630, y + 230) == 0 && pixel(543, y + 98) != 0);  // scaled overlay
  }
  if (proof) SavePng(wic, canvas.get(), proof);
  textures.Remove(0);
  Finish(textures);
  draw(true);
  assert(pixel(105, 75) == xbox && pixel(105, 375) != ps);
}

void TestCommunitySkins(IWICImagingFactory* wic, const fs::path& root) {
  const auto folder = root / L"community";
  const auto source = root / L"manual.png";
  MakeSkin(wic, source, true);
  std::string png;
  assert(ReadBinaryFile(source.wstring(), png, 4096));
  ControllerTexture preview;
  assert(ControllerTextures::Preview(png, preview));
  assert(preview.pixels[18] == 128 && preview.pixels[19] == 128);
  constexpr int64_t marketId = 9000000001LL;
  ControllerTextures textures(folder.wstring());
  Finish(textures);
  textures.ImportBytes(0, png, marketId);
  Finish(textures);
  assert(textures.Get(0).marketId == marketId && !textures.Get(1).marketId);
  const auto installed = fs::directory_iterator(folder)->path();
  std::string local;
  assert(ReadBinaryFile(installed.wstring(), local, 4096));
  assert(ControllerTextures::Preview(local, preview) && local == png && !preview.marketId);

  textures.ImportBytes(0, png.substr(0, png.size() - 1), marketId + 1);
  Finish(textures, false);
  assert(textures.Get(0).marketId == marketId && textures.Get(0).pixels[19] == 128);
  ControllerTextures restored(folder.wstring());
  Finish(restored);
  assert(restored.Get(0).marketId == marketId && restored.Get(0).pixels[19] == 128);
  restored.Import(1, installed.wstring());  // a local copy must not inherit provenance
  Finish(restored);
  assert(restored.Get(1).pixels && !restored.Get(1).marketId);
  restored.Remove(0);
  Finish(restored);
  assert(!restored.Get(0).marketId && !fs::exists(installed));

  restored.ImportBytes(0, png, marketId);
  Finish(restored);
  MakeSkin(wic, source, false);
  std::string replacement;
  assert(ReadBinaryFile(source.wstring(), replacement, 4096));
  assert(WriteBinaryFileAtomic(installed.wstring(), replacement));
  restored.Remove(0);
  Finish(restored, false);
  assert(!restored.Get(0).marketId && restored.Get(0).pixels[19] == 255);
  assert(ReadBinaryFile(installed.wstring(), local, 4096) && local == replacement);

  restored.ImportBytes(0, png, marketId);
  Finish(restored);
  restored.Import(0, source.wstring());
  Finish(restored);
  ControllerTextures manual(folder.wstring());
  Finish(manual);
  assert(!manual.Get(0).marketId && manual.Get(0).pixels[19] == 255);
  assert(!manual.Get(1).marketId && manual.Get(1).pixels[19] == 128);
}

void Run(const char* proof) {
  ComPtr<IWICImagingFactory> wic;
  assert(SUCCEEDED(CoCreateInstance(CLSID_WICImagingFactory, nullptr, CLSCTX_INPROC_SERVER, IID_PPV_ARGS(wic.put()))));
  const auto root = fs::temp_directory_path() / (L"BindlySkinTest-" + std::to_wstring(GetCurrentProcessId()));
  assert(fs::create_directory(root));
  TestCommunitySkins(wic.get(), root);
  const auto folder = root / L"local";
  const auto source = root / L"download.png";
  {
    ControllerTextures textures(folder.wstring());
    Finish(textures);
    assert(!textures.Get(0).pixels && !textures.Get(1).pixels);
    MakeSkin(wic.get(), source, true);
    textures.Import(0, source.wstring());
    Finish(textures);
    const auto* pixels = textures.Get(0).pixels.get();
    assert(pixels && pixels[18] == 128 && pixels[19] == 128 && !textures.Get(1).pixels);
    std::string png;
    assert(ReadBinaryFile(source.wstring(), png, 4096));
    png.pop_back();
    assert(WriteBinaryFileAtomic(source.wstring(), png));
    textures.Import(0, source.wstring());
    Finish(textures, false);
    MakeSkin(wic.get(), source, false, 2049);
    textures.Import(0, source.wstring());
    Finish(textures, false);
    assert(WriteBinaryFileAtomic(source.wstring(), std::string(4 * 1024 * 1024 + 1, 'x')));
    textures.Import(0, source.wstring());
    Finish(textures, false);
    assert(textures.Get(0).pixels.get() == pixels);
    MakeSkin(wic.get(), source, false, 2048);
    textures.Import(1, source.wstring());
    Finish(textures);
    assert(textures.Get(1).width == 2048);
    MakeSkin(wic.get(), source, false);
    textures.Import(1, source.wstring());
    Finish(textures);
    assert(fs::remove(source));
  }
  ControllerTextures restored(folder.wstring());
  Finish(restored);
  assert(restored.Get(0).pixels && restored.Get(0).pixels[18] == 128);
  assert(restored.Get(1).pixels && restored.Get(1).pixels[0] == 255 && restored.Get(1).width == 4);
  Render(wic.get(), restored, proof);
  const auto remaining = fs::directory_iterator(folder)->path();
  assert(WriteBinaryFileAtomic(remaining.wstring(), "not a PNG"));
  ControllerTextures damaged(folder.wstring());
  Finish(damaged);
  assert(!damaged.Get(0).pixels && !damaged.Get(0).unreadable);
  assert(!damaged.Get(1).pixels && damaged.Get(1).unreadable);
  assert(fs::remove(remaining));
  damaged.Remove(1);
  Finish(damaged);
  assert(!damaged.Get(1).unreadable);
  fs::remove_all(root);
}
}  // namespace

int main(int argc, char** argv) {
  assert(SUCCEEDED(CoInitializeEx(nullptr, COINIT_APARTMENTTHREADED)));
  Run(argc > 1 ? argv[1] : nullptr);
  CoUninitialize();
}
