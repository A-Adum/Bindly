#include "ui/ControllerTextures.h"

#include <windows.h>
#include <bcrypt.h>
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
  // DualSense keeps the original PlayStation file, including its Community stamp.
  static constexpr const wchar_t* names[] = {
      L"\\controller-xbox.png", L"\\controller-playstation.png", L"\\controller-dualshock4.png"};
  static_assert(std::size(names) == kControllerModelCount);
  return directory + names[style];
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

// A private PNG chunk immediately before IEND keeps provenance and pixels in
// one atomic replacement. All incoming chunks of this type are stripped; only
// a local install writes one. Bind it to the image in case an editor copies it.
using Digest = std::array<uint8_t, 32>;
constexpr std::string_view kTagHeader("\0\0\0\x28" "biND", 8);  // 8-byte ID + SHA-256
constexpr size_t kTagBytes = kTagHeader.size() + sizeof(int64_t) + sizeof(Digest) + 4;
constexpr std::string_view kEnd("\0\0\0\0IEND\xae\x42\x60\x82", 12);

bool HashPrefix(std::string& png, size_t count, Digest& digest) {
  return BCryptHash(BCRYPT_SHA256_ALG_HANDLE, nullptr, 0, reinterpret_cast<PUCHAR>(png.data()),
                    static_cast<ULONG>(count), digest.data(), static_cast<ULONG>(digest.size())) == 0;
}

void Stamp(std::string& png, const ControllerTexture& image) {
  const size_t pos = png.size() - kEnd.size();
  char tag[kTagBytes];
  std::memcpy(tag, kTagHeader.data(), kTagHeader.size());
  std::memcpy(tag + 8, &image.marketId, sizeof(image.marketId));
  std::memcpy(tag + 16, image.marketDigest.data(), image.marketDigest.size());
  const auto crc = ChunkCrc({tag + 4, kTagBytes - 8});
  for (int i = 0; i < 4; ++i) tag[kTagBytes - 4 + i] = static_cast<char>(crc >> (24 - 8 * i));
  png.insert(pos, tag, kTagBytes);
}

int64_t Unstamp(std::string& png, Digest& digest) {
  if (png.size() < kTagBytes + kEnd.size() || !png.ends_with(kEnd)) return 0;
  const size_t pos = png.size() - kEnd.size() - kTagBytes;
  const char* tag = png.data() + pos;
  if (std::string_view(tag, kTagHeader.size()) != kTagHeader ||
      ChunkCrc({tag + 4, kTagBytes - 8}) != BigEndian(tag + kTagBytes - 4)) return 0;
  int64_t id;
  std::memcpy(&id, tag + 8, sizeof(id));
  if (id <= 0 || !HashPrefix(png, pos, digest) || std::memcmp(tag + 16, digest.data(), digest.size())) return 0;
  png.erase(pos, kTagBytes);
  return id;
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
    } else if (type == "IHDR" || type == "acTL" || type == "fcTL" || type == "fdAT") return false;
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

void LoadInstalled(const std::wstring& path, ControllerTexture& image) {
  if (!FileExists(path)) return;
  std::string png;
  Digest digest{};
  if (ReadBinaryFile(path, png, kMaxBytes + kTagBytes)) {
    const auto id = Unstamp(png, digest);
    if (ControllerTextures::Preview(png, image)) {
      if (id) {
        image.marketId = id;
        image.marketDigest = digest;
      }
      return;
    }
  }
  image.unreadable = true;
}

enum class Removal { Removed, Changed, Failed };

Removal RemoveInstalled(const std::wstring& path, int64_t id, const Digest& expected) {
  if (!id) {
    if (DeleteFileW(path.c_str())) return Removal::Removed;
  } else {
    // Check and delete through the same exclusive handle. A replacement made
    // after startup must not be removed on behalf of the old Community item.
    HANDLE raw = CreateFileW(path.c_str(), GENERIC_READ | DELETE, 0, nullptr, OPEN_EXISTING,
                             FILE_FLAG_OPEN_REPARSE_POINT, nullptr);
    if (raw != INVALID_HANDLE_VALUE) {
      std::unique_ptr<void, decltype(&CloseHandle)> file(raw, CloseHandle);
      LARGE_INTEGER size{};
      if (GetFileType(raw) != FILE_TYPE_DISK || !GetFileSizeEx(raw, &size)) return Removal::Failed;
      if (size.QuadPart < 0 || static_cast<uint64_t>(size.QuadPart) > kMaxBytes + kTagBytes) return Removal::Changed;
      std::string png(static_cast<size_t>(size.QuadPart), '\0');
      DWORD read = 0;
      if (!ReadFile(raw, png.data(), static_cast<DWORD>(png.size()), &read, nullptr) || read != png.size())
        return Removal::Failed;
      Digest digest{};
      if (Unstamp(png, digest) != id || digest != expected) return Removal::Changed;
      FILE_DISPOSITION_INFO disposition{TRUE};
      return SetFileInformationByHandle(raw, FileDispositionInfo, &disposition, sizeof(disposition))
          ? Removal::Removed : Removal::Failed;
    }
  }
  const DWORD code = GetLastError();
  return code == ERROR_FILE_NOT_FOUND || code == ERROR_PATH_NOT_FOUND ? Removal::Removed : Removal::Failed;
}
}  // namespace

bool ControllerTextures::Preview(std::string& png, ControllerTexture& image, bool marketDigest) {
  if (png.size() > kMaxBytes || !PreparePng(png)) return false;
  const HRESULT init = CoInitializeEx(nullptr, COINIT_MULTITHREADED);
  if (FAILED(init) && init != RPC_E_CHANGED_MODE) return false;
  ControllerTexture decoded;
  const bool ok = Decode(png, decoded);
  if (SUCCEEDED(init)) CoUninitialize();
  if (!ok || (marketDigest && !HashPrefix(png, png.size() - kEnd.size(), decoded.marketDigest))) return false;
  image = std::move(decoded);
  return true;
}

ControllerTextures::ControllerTextures(std::wstring directory) : directory_(std::move(directory)) {
  if (directory_.empty()) return;
  worker_ = std::async(std::launch::async, [directory = directory_] {
    Result result;
    for (int style = 0; style < kControllerModelCount; ++style)
      LoadInstalled(FileName(directory, style), result.images[style]);
    return result;
  });
}

void ControllerTextures::Import(int style, std::wstring source) {
  StartImport(style, std::move(source), {}, 0);
}

void ControllerTextures::ImportBytes(int style, std::string png, int64_t marketId) {
  StartImport(style, {}, std::move(png), marketId);
}

void ControllerTextures::StartImport(int style, std::wstring source, std::string png, int64_t marketId) {
  if (busy() || style < 0 || style >= static_cast<int>(images_.size())) return;
  worker_ = std::async(std::launch::async,
      [directory = directory_, style, source = std::move(source), png = std::move(png), marketId]() mutable {
    Result result;
    result.style = style;
    auto& image = result.images[style];
    if ((!source.empty() && !ReadBinaryFile(source, png, kMaxBytes)) || !Preview(png, image, marketId > 0)) {
      result.error = L"Choose a readable, still PNG up to 2048 × 2048 pixels and 4 MiB.";
      return result;
    }
    image.marketId = marketId;
    if (marketId > 0) Stamp(png, image);
    if (marketId < 0 || !EnsureDirectory(directory) || !WriteBinaryFileAtomic(FileName(directory, style), png))
      result.error = L"Could not save this skin in local app data. Your previous skin is unchanged.";
    return result;
  });
}

void ControllerTextures::Remove(int style) {
  if (busy() || directory_.empty() || style < 0 || style >= static_cast<int>(images_.size())) return;
  worker_ = std::async(std::launch::async, [directory = directory_, style, id = images_[style].marketId,
                                          digest = images_[style].marketDigest] {
    Result result;
    result.style = style;
    const auto path = FileName(directory, style);
    const auto removal = RemoveInstalled(path, id, digest);
    if (removal == Removal::Changed) {
      LoadInstalled(path, result.images[style]);
      result.reloaded = true;
      result.error = L"The local skin changed outside Bindly. The replacement was not removed.";
    } else if (removal == Removal::Failed) {
      result.error = L"Could not remove the local skin. Check its file permissions.";
    }
    return result;
  });
}

bool ControllerTextures::Poll(std::wstring& error, std::chrono::milliseconds wait) {
  if (!busy() || worker_.wait_for(wait) != std::future_status::ready) return false;
  auto result = worker_.get();
  error = std::move(result.error);
  if (error.empty() || result.reloaded) {
    for (int style = 0; style < kControllerModelCount; ++style) {
      if (result.style != -1 && result.style != style) continue;
      result.images[style].revision = images_[style].revision + 1;
      images_[style] = std::move(result.images[style]);
    }
  }
  return true;
}

}  // namespace chatter::ui
