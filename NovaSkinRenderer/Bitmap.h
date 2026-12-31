#pragma once
// Shared by the two optional renderers. Do not trust files after installation.
#include <windows.h>
#include <wincodec.h>
#include <wrl/client.h>
#include <filesystem>
#include <fstream>
#include <string>
#include <vector>

namespace nova_bitmap {
namespace fs = std::filesystem;
using Microsoft::WRL::ComPtr;

struct Image {
  UINT width, height;
  std::vector<BYTE> pixels;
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
                   size_t& remaining) {
  if (bytes.compare(0, 8, "\x89PNG\r\n\x1a\n") != 0)
    return false;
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
  const size_t pixels = image.width * image.height;
  if (pixels > remaining ||
      FAILED(factory->CreateFormatConverter(&converter)) ||
      FAILED(converter->Initialize(frame.Get(), GUID_WICPixelFormat32bppPBGRA,
                                   WICBitmapDitherTypeNone, nullptr, 0,
                                   WICBitmapPaletteTypeCustom)))
    return false;
  image.pixels.resize(image.width * image.height * 4);
  if (FAILED(converter->CopyPixels(nullptr, image.width * 4,
                                   static_cast<UINT>(image.pixels.size()),
                                   image.pixels.data())))
    return false;
  remaining -= pixels;
  return true;
}

}  // namespace nova_bitmap
