#include "ui/ControllerTextures.h"

#include <windows.h>
#include <wincodec.h>

#include <chrono>
#include <cstring>
#include <string_view>
#include <utility>

#include "core/PathUtil.h"
#include "ui/Renderer.h"

namespace chatter::ui {
namespace {
constexpr size_t kMaxBytes = 4 * 1024 * 1024;
constexpr unsigned kMaxSide = 2048;

std::wstring FileName(const std::wstring& directory, int style) {
  return directory + (style == 1 ? L"\\controller-playstation.png" : L"\\controller-xbox.png");
}

uint32_t BigEndian(const char* data) {
  const auto* p = reinterpret_cast<const uint8_t*>(data);
  return (uint32_t{p[0]} << 24) | (p[1] << 16) | (p[2] << 8) | p[3];
}

uint32_t ChunkCrc(std::string_view data) {
  static constexpr auto table = [] {
    std::array<uint32_t, 256> t{};
    for (unsigned i = 0; i < t.size(); ++i) {
      uint32_t c = i;
      for (int bit = 0; bit < 8; ++bit) c = (c >> 1) ^ ((c & 1) ? 0xedb88320u : 0);
      t[i] = c;
    }
    return t;
  }();
  uint32_t crc = 0xffffffffu;
  for (unsigned char c : data) crc = table[(crc ^ c) & 255] ^ (crc >> 8);
  return ~crc;
}

// Do not hand arbitrary codecs, compressed metadata or huge dimensions to WIC.
// Keep only the chunks needed for a single image, in the original bounded buffer.
bool PreparePng(std::string& png) {
  if (!png.starts_with("\x89PNG\r\n\x1a\n")) return false;
  size_t output = 8;
  bool hasData = false;
  for (size_t pos = 8, chunks = 0; png.size() - pos >= 12 && chunks < 8192; ++chunks) {
    const char* chunk = png.data() + pos;
    const size_t n = BigEndian(chunk);
    if (n > png.size() - pos - 12) return false;
    const std::string_view type(chunk + 4, 4);
    if (pos == 8) {
      if (type != "IHDR" || n != 13) return false;
      const auto w = BigEndian(chunk + 8), h = BigEndian(chunk + 12);
      if (!w || !h || w > kMaxSide || h > kMaxSide) return false;
    } else if (type == "IHDR" || type == "acTL") return false;
    if (ChunkCrc({chunk + 4, n + 4}) != BigEndian(chunk + 8 + n)) return false;
    const bool end = type == "IEND";
    if (type == "IDAT") hasData = true;
    if (type == "IHDR" || type == "IDAT" || type == "PLTE" || type == "tRNS" || end) {
      if (output != pos) std::memmove(png.data() + output, chunk, n + 12);
      output += n + 12;
    } else if (!(type[0] & 0x20)) return false;  // unknown critical chunk
    pos += n + 12;
    if (end) {
      if (!hasData || n || pos != png.size()) return false;
      png.resize(output);
      return true;
    }
  }
  return false;
}

bool Decode(std::string& png, ControllerTexture& image) {
  ComPtr<IWICImagingFactory> factory;
  ComPtr<IWICStream> stream;
  ComPtr<IWICBitmapDecoder> decoder;
  ComPtr<IWICBitmapFrameDecode> frame;
  ComPtr<IWICFormatConverter> converter;
  if (FAILED(CoCreateInstance(CLSID_WICImagingFactory, nullptr, CLSCTX_INPROC_SERVER, IID_PPV_ARGS(factory.put()))) ||
      FAILED(factory->CreateStream(stream.put())) ||
      FAILED(stream->InitializeFromMemory(reinterpret_cast<BYTE*>(png.data()), static_cast<DWORD>(png.size()))) ||
      FAILED(CoCreateInstance(CLSID_WICPngDecoder, nullptr, CLSCTX_INPROC_SERVER, IID_PPV_ARGS(decoder.put()))) ||
      FAILED(decoder->Initialize(stream.get(), WICDecodeMetadataCacheOnDemand)) ||
      FAILED(decoder->GetFrame(0, frame.put())) || FAILED(frame->GetSize(&image.width, &image.height)) ||
      !image.width || !image.height || image.width > kMaxSide || image.height > kMaxSide ||
      FAILED(factory->CreateFormatConverter(converter.put())) ||
      FAILED(converter->Initialize(frame.get(), GUID_WICPixelFormat32bppPBGRA, WICBitmapDitherTypeNone,
                                   nullptr, 0, WICBitmapPaletteTypeCustom))) return false;
  const UINT stride = image.width * 4, size = stride * image.height;
  auto pixels = std::make_unique_for_overwrite<uint8_t[]>(size);
  if (FAILED(converter->CopyPixels(nullptr, stride, size, pixels.get()))) return false;
  image.pixels = std::move(pixels);
  return true;
}

bool ReadImage(const std::wstring& path, ControllerTexture& image, std::string& png) {
  if (!ReadBinaryFile(path, png, kMaxBytes) || !PreparePng(png)) return false;
  if (FAILED(CoInitializeEx(nullptr, COINIT_MULTITHREADED))) return false;
  const bool ok = Decode(png, image);
  CoUninitialize();
  return ok;
}
}  // namespace

ControllerTextures::ControllerTextures(std::wstring directory) : directory_(std::move(directory)) {
  if (directory_.empty()) return;
  worker_ = std::async(std::launch::async, [directory = directory_] {
    Result result;
    for (int style : {0, 1}) {
      const auto path = FileName(directory, style);
      if (!FileExists(path)) continue;
      std::string png;
      auto& image = result.images[style];
      image.unreadable = !ReadImage(path, image, png);
    }
    return result;
  });
}

void ControllerTextures::Import(int style, std::wstring source) {
  if (busy()) return;
  worker_ = std::async(std::launch::async, [directory = directory_, style, source = std::move(source)] {
    Result result;
    result.style = style;
    std::string png;
    if (!ReadImage(source, result.images[style], png))
      result.error = L"Choose a readable, still PNG up to 2048 × 2048 pixels and 4 MiB.";
    else if (!EnsureDirectory(directory) || !WriteBinaryFileAtomic(FileName(directory, style), png))
      result.error = L"Could not save this skin in local app data. Your previous skin is unchanged.";
    return result;
  });
}

void ControllerTextures::Remove(int style) {
  if (busy() || directory_.empty()) return;
  worker_ = std::async(std::launch::async, [directory = directory_, style] {
    Result result;
    result.style = style;
    const auto path = FileName(directory, style);
    if (!DeleteFileW(path.c_str())) {
      const DWORD code = GetLastError();
      if (code != ERROR_FILE_NOT_FOUND && code != ERROR_PATH_NOT_FOUND)
        result.error = L"Could not remove the local skin. Check its file permissions.";
    }
    return result;
  });
}

bool ControllerTextures::Poll(std::wstring& error, std::chrono::milliseconds wait) {
  if (!busy() || worker_.wait_for(wait) != std::future_status::ready) return false;
  auto result = worker_.get();
  error = std::move(result.error);
  if (error.empty()) {
    for (int style : {0, 1}) {
      if (result.style != -1 && result.style != style) continue;
      result.images[style].revision = images_[style].revision + 1;
      images_[style] = std::move(result.images[style]);
    }
  }
  return true;
}

}  // namespace chatter::ui
