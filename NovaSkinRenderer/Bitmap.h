#pragma once
// Shared by the two optional renderers. Do not trust files after installation.
#include <windows.h>
#include <wincodec.h>
#include <wrl/client.h>
#include <filesystem>
#include <fstream>
#include <memory>
#include <new>
#include <string>
#include <vector>

namespace nova_assets {
// ABI v1. Both modules are built /MT. Keep the allocation on the process
// heap so either DLL can drop the last reference after the other unloads.
// Packed PBGRA bytes immediately follow this header.
struct Block {
  LONG refs;
  UINT width, height, bytes;
};
static_assert(sizeof(Block) == 16);
struct Release {
  void operator()(Block* block) const noexcept {
    if (InterlockedDecrement(&block->refs) == 0)
      HeapFree(GetProcessHeap(), 0, block);
  }
};
}  // namespace nova_assets

namespace nova_bitmap {
namespace fs = std::filesystem;
using Microsoft::WRL::ComPtr;

struct Image {
  UINT width = 0, height = 0;
  std::unique_ptr<nova_assets::Block, nova_assets::Release> pixels;
  const BYTE* data() const {
    return reinterpret_cast<const BYTE*>(pixels.get() + 1);
  }
};
// The plugin centre already checks the archive. Bound reads and verify the
// actual bytes again here: installed data may have changed since import.
inline bool ReadFileBytes(const fs::path& path,
                          size_t limit,
                          std::string& out) {
  const DWORD attrs = GetFileAttributesW(path.c_str());
  if (attrs == INVALID_FILE_ATTRIBUTES ||
      (attrs & (FILE_ATTRIBUTE_REPARSE_POINT | FILE_ATTRIBUTE_DIRECTORY)))
    return false;
  std::ifstream file(path, std::ios::binary | std::ios::ate);
  const auto size = file.tellg();
  if (size <= 0 || static_cast<size_t>(size) > limit)
    return false;
  out.resize(static_cast<size_t>(size));
  return file.seekg(0) && file.read(out.data(), out.size());
}

inline bool Decode(IWICImagingFactory* factory,
                   std::string& bytes,
                   Image& image,
                   UINT edge,
                   size_t& remaining,
                   nova_assets::Block* shared = nullptr) {
  if (bytes.compare(0, 8, "\x89PNG\r\n\x1a\n") != 0)
    return false;
  // A hit skips only WIC. The caller still verifies the file contents and
  // the same dimensions and total pixel budget apply to both load paths.
  if (shared) {
    const size_t pixels = size_t(shared->width) * shared->height;
    if (!shared->width || !shared->height || shared->width > edge ||
        shared->height > edge || pixels > remaining ||
        pixels > UINT_MAX / 4 || shared->bytes != pixels * 4)
      return false;
    InterlockedIncrement(&shared->refs);
    image.pixels.reset(shared);
    image.width = shared->width;
    image.height = shared->height;
    remaining -= pixels;
    return true;
  }
  ComPtr<IWICStream> stream;
  ComPtr<IWICBitmapDecoder> decoder;
  ComPtr<IWICBitmapFrameDecode> frame;
  ComPtr<IWICFormatConverter> converter;
  if (FAILED(factory->CreateStream(&stream)) ||
      FAILED(stream->InitializeFromMemory(reinterpret_cast<BYTE*>(bytes.data()),
                                          static_cast<DWORD>(bytes.size()))) ||
      FAILED(CoCreateInstance(CLSID_WICPngDecoder, nullptr,
                              CLSCTX_INPROC_SERVER, IID_PPV_ARGS(&decoder))) ||
      FAILED(
          decoder->Initialize(stream.Get(), WICDecodeMetadataCacheOnDemand)) ||
      FAILED(decoder->GetFrame(0, &frame)) ||
      FAILED(frame->GetSize(&image.width, &image.height)) || !image.width ||
      !image.height || image.width > edge || image.height > edge)
    return false;
  const size_t pixels = size_t(image.width) * image.height;
  if (pixels > remaining || pixels > (UINT_MAX - sizeof(nova_assets::Block)) / 4 ||
      FAILED(factory->CreateFormatConverter(&converter)) ||
      FAILED(converter->Initialize(frame.Get(), GUID_WICPixelFormat32bppPBGRA,
                                   WICBitmapDitherTypeNone, nullptr, 0,
                                   WICBitmapPaletteTypeCustom)))
    return false;
  const UINT length = static_cast<UINT>(pixels * 4);
  void* storage = HeapAlloc(GetProcessHeap(), 0, sizeof(nova_assets::Block) + length);
  if (!storage)
    return false;
  image.pixels.reset(new (storage) nova_assets::Block{
      1, image.width, image.height, length});
  if (FAILED(converter->CopyPixels(nullptr, image.width * 4,
                                   length, reinterpret_cast<BYTE*>(image.pixels.get() + 1))))
    return false;
  remaining -= pixels;
  return true;
}

}  // namespace nova_bitmap
