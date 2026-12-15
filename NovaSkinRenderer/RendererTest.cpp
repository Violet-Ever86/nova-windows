#include <NovaPlugins.h>
#include "Api.h"

#include <wincodec.h>
#include <wrl/client.h>
#include <iostream>
#include <memory>
#include <stdexcept>

#pragma comment(lib, "windowscodecs.lib")
#pragma comment(lib, "ole32.lib")
#pragma comment(lib, "d2d1.lib")

namespace {
namespace fs = std::filesystem;
using Microsoft::WRL::ComPtr;
using namespace nova_skin;

void Check(bool ok, const char* message) {
  if (!ok)
    throw std::runtime_error(message);
}

std::string Read(const fs::path& path) {
  std::string bytes;
  Check(nova_plugins::read_file(path, &bytes), "read fixture");
  return bytes;
}

void Write(const fs::path& path, const std::string& bytes) {
  std::ofstream file(path, std::ios::binary);
  file << bytes;
  file.close();
  Check(file.good(), "write temporary fixture");
}

void Replace(std::string& text,
             const std::string& from,
             const std::string& to) {
  const auto at = text.find(from);
  Check(at != std::string::npos, "fixture field");
  text.replace(at, from.size(), to);
}

struct Scratch {
  fs::path dir = fs::current_path() /
                 (L"renderer-test-" + std::to_wstring(GetCurrentProcessId()));
  Scratch() { Check(fs::create_directory(dir), "unique scratch directory"); }
  ~Scratch() {
    std::error_code ec;
    fs::remove_all(dir, ec);
  }
  void Update(const char* name, const std::string& bytes) const {
    auto manifest = Read(dir / "manifest.yaml");
    Replace(manifest, nova_plugins::sha256(Read(dir / name)),
            nova_plugins::sha256(bytes));
    Write(dir / name, bytes);
    Write(dir / "manifest.yaml", manifest);
  }
};

using Handle = std::unique_ptr<void, decltype(Api::close)>;
Handle Open(const Api& api, const fs::path& dir) {
  return Handle(api.open((dir / "theme.yaml").c_str()), api.close);
}

struct Surface {
  static constexpr UINT width = 400, height = 220;
  ComPtr<IWICBitmap> bitmap;
  ComPtr<ID2D1RenderTarget> target;

  Surface() {
    ComPtr<IWICImagingFactory> imaging;
    ComPtr<ID2D1Factory> d2d;
    Check(SUCCEEDED(CoCreateInstance(CLSID_WICImagingFactory, nullptr,
                                     CLSCTX_INPROC_SERVER,
                                     IID_PPV_ARGS(&imaging))) &&
              SUCCEEDED(imaging->CreateBitmap(width, height,
                                              GUID_WICPixelFormat32bppPBGRA,
                                              WICBitmapCacheOnLoad, &bitmap)) &&
              SUCCEEDED(D2D1CreateFactory(D2D1_FACTORY_TYPE_SINGLE_THREADED,
                                          d2d.GetAddressOf())),
          "initialize WIC and D2D");
    const auto props = D2D1::RenderTargetProperties(
        D2D1_RENDER_TARGET_TYPE_SOFTWARE,
        D2D1::PixelFormat(DXGI_FORMAT_B8G8R8A8_UNORM,
                          D2D1_ALPHA_MODE_PREMULTIPLIED),
        96, 96);
    Check(SUCCEEDED(
              d2d->CreateWicBitmapRenderTarget(bitmap.Get(), props, &target)),
          "WIC target");
  }

  std::vector<UINT> Draw(const Api& api, void* skin, float scale) {
    target->BeginDraw();
    target->Clear(D2D1::ColorF(0, 0.f));
    target->SetTransform(D2D1::Matrix3x2F::Translation(16, 16) *
                         D2D1::Matrix3x2F::Scale(scale, scale));
    const BOOL ok = api.paint(skin, target.Get());
    Check(SUCCEEDED(target->EndDraw()) && ok, "component paint");
    std::vector<UINT> pixels(width * height);
    Check(SUCCEEDED(bitmap->CopyPixels(nullptr, width * 4, width * height * 4,
                                       reinterpret_cast<BYTE*>(pixels.data()))),
          "read surface");
    return pixels;
  }
};

// S1 grid-lamp/cases.json uses left/top/right/bottom in logical units.
void LayoutCase(const Api& api,
                void* skin,
                double width,
                double height,
                D2D1_RECT_F frame,
                Insets extra,
                bool upward = false) {
  Geometry view{float(width), float(height), 8, 0, 0, 0, FALSE, upward};
  if (height == 80) {
    view.first = upward ? 56.f : 8.f;
    view.last = view.first + 16;
    view.main_right = 112;
    view.has_blocks = TRUE;
  }
  Layout plan{};
  Check(api.arrange(skin, &view, &plan), "arrange");
  const auto& f = plan.frame;
  const auto& e = plan.extra;
  Check(f.left == frame.left && f.top == frame.top && f.right == frame.right &&
            f.bottom == frame.bottom,
        "frame bounds");
  Check(e.left == extra.left && e.top == extra.top && e.right == extra.right &&
            e.bottom == extra.bottom,
        "unclipped margins");
}

std::vector<UINT> Exercise(const Api& api, const fs::path& dir) {
  auto skin = Open(api, dir);
  Check(skin != nullptr, "open static theme");
  Surface a, b;
  Check(!api.paint(skin.get(), a.target.Get()), "skip paint before layout");
  LayoutCase(api, skin.get(), 160, 32, {-8, -8, 168, 40}, {8, 8, 20, 8});
  LayoutCase(api, skin.get(), 64, 32, {-8, -8, 112, 40}, {8, 8, 60, 8});
  const auto pixels = a.Draw(api, skin.get(), 1);
  auto pixel = [&](int x, int y) {
    return pixels[(y + 16) * Surface::width + (x + 16)];
  };
  Check(pixel(20, 16) == 0xff15263d && pixel(-8, -8) == 0,
        "frame fill and transparent corner");
  Check(pixel(110, 14) == 0xffdb8627 && pixel(112, 14) == 0xffffce54,
        "foreground lamp over frame");
  Check((pixel(120, 14) >> 24) == 40, "translucent glow");
  Check(pixel(124, 16) == 0, "outside decoration");
  std::vector<UINT> frames;
  for (float scale : {1.f, 1.25f, 1.5f, 2.f}) {
    const auto expected = a.Draw(api, skin.get(), scale);
    frames.insert(frames.end(), expected.begin(), expected.end());
    Check(a.Draw(api, skin.get(), scale) == expected, "stable cached paint");
    Check(b.Draw(api, skin.get(), scale) == expected,
          "recreate device resources");
  }
  Layout result{};
  Check(!api.arrange(skin.get(), nullptr, &result) &&
            !api.paint(skin.get(), a.target.Get()),
        "failed layout clears old geometry");
  return frames;
}

void Variants(const Api& api, const fs::path& source) {
  Scratch tmp;
  for (auto name : {"manifest.yaml", "skin.yaml", "theme.yaml", "frame.png",
                    "lamp.png", "glow.png"})
    fs::copy_file(source / name, tmp.dir / name);
  auto original = Read(tmp.dir / "skin.yaml");
  auto spec = original;
  Replace(spec, "classic", "layered");
  tmp.Update("skin.yaml", spec);
  auto handle = Open(api, tmp.dir);
  LayoutCase(api, handle.get(), 160, 80, {-8, -8, 128, 40}, {8, 8, 0, 0});
  LayoutCase(api, handle.get(), 160, 80, {-8, 40, 128, 88}, {8, 0, 0, 8}, true);
  tmp.Update("skin.yaml", original + "\nframe_height: 64\n");
  handle = Open(api, tmp.dir);
  LayoutCase(api, handle.get(), 64, 32, {-8, -16, 112, 48}, {8, 16, 60, 16});
  spec = original;
  Replace(spec, "padding: [8, 8, 8, 8]", "padding: [0, 0, 0, 0]");
  Replace(spec, "min_width: 120", "min_width: 0");
  tmp.Update("skin.yaml", spec);
  handle = Open(api, tmp.dir);
  LayoutCase(api, handle.get(), 10, 12, {0, 0, 10, 12}, {0, 2, 12, 2});
  Surface surface;
  const auto tiny = surface.Draw(api, handle.get(), 1);
  Check(tiny[22 * Surface::width + 20] != 0, "tiny nine-patch");
  tmp.Update("skin.yaml",
             original + "\npinyin: '#FF0000'\ndivider: '#0000FF'\n");
  handle = Open(api, tmp.dir);
  Geometry view{160, 48, 8, 24, 40, 40, FALSE, FALSE};
  Layout plan{};
  Check(api.arrange(handle.get(), &view, &plan) && plan.has_pinyin &&
            plan.pinyin.r == 1 && plan.has_divider && plan.divider.b == 1 &&
            plan.divider_y == 21 && plan.divider_end == 152,
        "optional pinyin and divider instructions");
  view.last = 49;
  Check(!api.arrange(handle.get(), &view, &plan) && !plan.has_pinyin &&
            !plan.has_divider,
        "invalid geometry clears output");
  tmp.Update("skin.yaml", original);
  for (auto name : {"frame.png", "lamp.png", "glow.png", "skin.yaml",
                    "manifest.yaml", "theme.yaml"}) {
    fs::remove(tmp.dir / name);
    Check(!Open(api, tmp.dir), "missing file must fall back");
    fs::copy_file(source / name, tmp.dir / name);
  }
  Write(tmp.dir / "frame.png", Read(tmp.dir / "lamp.png"));
  Check(!Open(api, tmp.dir), "valid PNG with wrong hash");
  Write(tmp.dir / "frame.png", Read(source / "frame.png"));
  Write(tmp.dir / "skin.yaml", original + "\n");
  Check(!Open(api, tmp.dir), "skin digest mismatch");
  Write(tmp.dir / "skin.yaml", original);
  Write(tmp.dir / "theme.yaml", Read(source / "theme.yaml") + "\n");
  Check(!Open(api, tmp.dir), "base theme digest mismatch");
  Write(tmp.dir / "theme.yaml", Read(source / "theme.yaml"));
  tmp.Update("skin.yaml", original + "\nmin_width: 120\n");
  Check(!Open(api, tmp.dir), "duplicate field");
  auto reject = [&](const char* from, const char* to) {
    auto variant = original;
    Replace(variant, from, to);
    tmp.Update("skin.yaml", variant);
    Check(!Open(api, tmp.dir), to);
  };
  reject("version: 1", "version: 2");
  reject("min_width: 120", "min_width: 2049");
  reject("slice: [8", "slice: [9");
  reject("width: 16", "width: 16, width: 16");
  reject("side: right", "side: unknown");
  reject("x: 12", "x: 513");
  reject("x: 12", "unknown: 12");
  tmp.Update("skin.yaml", original);
  Check(Open(api, tmp.dir) != nullptr, "repaired theme");
  tmp.Update("lamp.png", "invalid PNG");
  Check(!Open(api, tmp.dir), "malformed PNG with correct digest");
}
}  // namespace

int wmain(int argc, wchar_t** argv) try {
  Check(argc >= 3,
        "usage: RendererTest DLL grid-lamp [unpacked grid-lamp export]");
  Check(SUCCEEDED(CoInitializeEx(nullptr, COINIT_APARTMENTTHREADED)), "COM");
  const auto dll = LoadLibraryExW(fs::absolute(argv[1]).c_str(), nullptr,
                                  LOAD_LIBRARY_SEARCH_SYSTEM32);
  Check(dll != nullptr, "load renderer DLL");
  const auto proc = GetProcAddress(dll, "NovaSkinGetApi");
  GetApi get = nullptr;
  static_assert(sizeof(get) == sizeof(proc));
  std::memcpy(&get, &proc, sizeof(get));
  Check(get && !get(0) && !get(kVersion - 1) && !get(kVersion + 1),
        "reject incompatible version");
  const auto* api = get(kVersion);
  Check(api && api->open && api->close && api->arrange && api->paint,
        "geometry-only API");
  api->close(nullptr);
  const fs::path root(argv[2]);
  Check(!api->open(nullptr) && !Open(*api, root / "grid-lamp-base"),
        "base palette only");
  const auto pixels = Exercise(*api, root / "grid-lamp-static");
  Variants(*api, root / "grid-lamp-static");
  if (argc >= 4 && *argv[3]) {
    Check(Exercise(*api, argv[3]) == pixels,
          "Studio export and static sample render identically");
    std::cout << "Studio grid-lamp export matches reference pixels.\n";
  }
  FreeLibrary(dll);
  CoUninitialize();
  std::cout
      << "Six static layouts, WIC/D2D drawing and fallback checks passed.\n";
  return 0;
} catch (const std::exception& e) {
  std::cerr << e.what() << '\n';
  return 1;
}
