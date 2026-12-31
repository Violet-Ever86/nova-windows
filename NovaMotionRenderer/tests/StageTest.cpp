// Exercise the published DLL ABI using a 160 x 96 software target. No HWND,
// desktop, registry, IME, network or third-party artwork is involved.
#include "../Api.h"
#include <NovaPlugins.h>
#include <wincodec.h>
#include <wrl/client.h>
#include <iostream>
#include <memory>
#include <stdexcept>

using Microsoft::WRL::ComPtr;
namespace nm = nova_motion;
namespace fs = std::filesystem;
using Files = nova_plugins::Files;
using Pixels = std::vector<BYTE>;
#define CHECK(test) do { if (!(test)) throw std::runtime_error( \
  std::to_string(__LINE__) + ": " #test); } while (false)

namespace {
// Four pixels square, green on the left and magenta on the right. This
// doubles as a two-frame atlas and a small non-character gather sprite.
const BYTE tile[] = {
    137, 80, 78, 71, 13, 10, 26, 10, 0, 0, 0, 13, 73, 72, 68, 82, 0, 0,
      0, 4, 0, 0, 0, 4, 8, 2, 0, 0, 0, 38, 147, 9, 41, 0, 0, 0, 63, 73, 68,
      65, 84, 120, 1, 1, 52, 0, 203, 255, 0, 0, 255, 25, 0, 255, 25, 255,
      0, 155, 255, 0, 155, 0, 0, 255, 25, 0, 255, 25, 255, 0, 155, 255, 0,
      155, 0, 0, 255, 25, 0, 255, 25, 255, 0, 155, 255, 0, 155, 0, 0, 255,
      25, 0, 255, 25, 255, 0, 155, 255, 0, 155, 39, 26, 21, 145, 126, 40,
      180, 180, 0, 0, 0, 0, 73, 69, 78, 68, 174, 66, 96, 130};
const std::string png(reinterpret_cast<const char*>(tile), sizeof(tile));
const Files minimal = {
    {"theme.yaml", "name: Beacon\n"},
    {"frame.png", png}, {"layer-7.png", png},
    {"skin.yaml", "version: 2\nframe: frame.png\nslice: [1,1,1,1]\n"
                  "frame_padding: [0,64,0,0]\ndecorations:\n"
                  "  - {image: layer-7.png, side: top, mode: center, width: 32}\n"},
    {"stage.novafx", "NOVASTAGE 1\nheight 64\npulse 20 22 9 240\n"
                     "gather 7 1 0 9 32 24 3 400 64\nmeter 0 51 96 8 4 0\n"}};
const std::string motion =
    "NOVAFX 1\nanchor=background\ncolumns=2\ndurations=100,100\nband_height=32\n\n" + png;
const std::string focus = "NOVAFX 1\nanchor=stamp\ncolumns=1\ndurations=100\n\n" + png;

fs::path Fixture(const Files& files, const std::string& corrupt = {}) {
  static unsigned serial = 0;
  auto path = fs::current_path() / ("sample-" + std::to_string(GetCurrentProcessId()) +
                                   "-" + std::to_string(++serial)) / "beacon";
  CHECK(fs::create_directories(path));
  std::string manifest = "type: theme\nid: beacon\nname: Beacon\nversion: 1.0.0\n"
                         "author: Test\nlicense: MIT\nfiles:\n";
  for (const auto& entry : files) {
    CHECK(std::ofstream(path / entry.first, std::ios::binary) << entry.second);
    const auto hash = entry.first == corrupt ? std::string(64, '0')
                                             : nova_plugins::sha256(entry.second);
    if (corrupt != "omit:" + entry.first)
      manifest += "  " + entry.first + ": " + hash + "\n";
  }
  CHECK(std::ofstream(path / "manifest.yaml", std::ios::binary) << manifest);
  return path / "theme.yaml";
}

template<typename Getter>
auto Load(HMODULE dll, const char* name) {
  auto get = reinterpret_cast<Getter>(GetProcAddress(dll, name));
  CHECK(get && get(1) && !get(0) && !get(2));
  return get(1);
}

int Visible(const Pixels& pixels, int x1 = 0, int y1 = 0, int x2 = 160, int y2 = 96) {
  int n = 0;
  for (int y = y1; y < y2; ++y)
    for (int x = x1; x < x2; ++x)
      n += pixels[4 * (x + 160 * y) + 3] > 32;
  return n;
}

struct Test {
  const nm::Api* api;
  const nm::StageApi* stage;
  const nm::FocusApi* decoration;
  const nm::TargetApi* targets;
  ComPtr<IWICBitmap> bitmap;
  ComPtr<ID2D1RenderTarget> rt;
  UINT delay = 0;
  explicit Test(HMODULE dll)
      : api(Load<nm::GetApi>(dll, "NovaMotionGetApi")),
        stage(Load<nm::GetStageApi>(dll, "NovaMotionGetStageApi")),
        decoration(Load<nm::GetFocusApi>(dll, "NovaMotionGetFocusApi")),
        targets(Load<nm::GetTargetApi>(dll, "NovaMotionGetTargetApi")) {
    ComPtr<IWICImagingFactory> wic;
    ComPtr<ID2D1Factory> factory;
    CHECK(SUCCEEDED(CoCreateInstance(CLSID_WICImagingFactory, nullptr,
                                     CLSCTX_INPROC_SERVER, IID_PPV_ARGS(&wic))));
    CHECK(SUCCEEDED(D2D1CreateFactory(D2D1_FACTORY_TYPE_SINGLE_THREADED, factory.GetAddressOf())));
    CHECK(SUCCEEDED(wic->CreateBitmap(160, 96, GUID_WICPixelFormat32bppPBGRA,
                                      WICBitmapCacheOnLoad, &bitmap)));
    CHECK(SUCCEEDED(factory->CreateWicBitmapRenderTarget(
        bitmap.Get(), D2D1::RenderTargetProperties(), &rt)));
    rt->SetDpi(96, 96);
    rt->SetTransform(D2D1::Matrix3x2F::Translation(0, 64));
  }
  auto Open(const Files& files, const std::string& corrupt = {}) {
    auto path = Fixture(files, corrupt);
    std::unique_ptr<void, decltype(api->close)> player(api->open(path.c_str()), api->close);
    if (player) {
      NovaUIRegions regions{};
      regions.panel_rect = regions.main_row_rect = {0, 0, 160, 32};
      nova_skin::Insets margin{};
      CHECK(api->arrange(player.get(), &regions, &margin));
      CHECK(!margin.left && !margin.right && !margin.top && !margin.bottom);
      CHECK(!targets->select(player.get(), &regions, nullptr));
    }
    return player;
  }
  template<class Paint>
  Pixels Draw(Paint paint) {
    rt->BeginDraw();
    rt->Clear(D2D1::ColorF(0, 0.f));
    delay = 99999;
    paint();
    CHECK(SUCCEEDED(rt->EndDraw()));
    D2D1_MATRIX_3X2_F transform{};
    rt->GetTransform(&transform);
    CHECK(transform._31 == 0 && transform._32 == 64);
    Pixels pixels(160 * 96 * 4);
    CHECK(SUCCEEDED(bitmap->CopyPixels(nullptr, 160 * 4, UINT(pixels.size()), pixels.data())));
    return pixels;
  }
  Pixels Stage(void* p, UINT seq, UINT last, UINT now, UINT epoch = 1, int top = 64) {
    nm::Input input{epoch, 1000, last, seq};
    auto frame = D2D1::RectF(0, -float(top), 160, 32);
    const bool active = epoch != 0 && top >= 64;
    auto pixels = Draw([&] {
      CHECK(!!stage->paint(p, rt.Get(), &frame, &input, now, &delay) == active);
    });
    CHECK(!Visible(pixels, 0, 64, 160, 96));
    if (!active) CHECK(!Visible(pixels) && !delay);
    return pixels;
  }
  Pixels Legacy(void* p, UINT ms) {
    nm::Clock clock{ms, 0, 0};
    return Draw([&] { CHECK(api->paint(p, rt.Get(), &clock, &delay)); });
  }
  void Threshold() {
    auto owner = Open(minimal);
    void* p = owner.get();
    CHECK(p && stage->height(p) == 64);
    CHECK(!Visible(Legacy(p, 0)) && !delay);
    auto start = Stage(p, 0, 1000, 1000);
    CHECK(!delay && !Visible(start, 0, 0, 160, 40));
    auto pulse = Stage(p, 1, 1100, 1120);
    CHECK(delay && Visible(pulse, 0, 0, 40, 40) > 15);
    auto one = Stage(p, 1, 1100, 1700);
    CHECK(!delay && !Visible(one, 0, 0, 40, 40) && one != start);
    auto two = Stage(p, 2, 1800, 2400);
    CHECK(!delay && !Visible(two, 50, 0, 110, 40) && two != one);
    auto assembling = Stage(p, 3, 2500, 2680);
    CHECK(delay && Visible(assembling, 50, 0, 110, 40));
    auto three = Stage(p, 3, 2500, 3100);
    CHECK(Visible(three, 64, 9, 96, 33) > 680);
    CHECK(three == Stage(p, 3, 2500, 3100));
    CHECK(Visible(Stage(p, 4, 3110, 3110), 64, 9, 96, 33) > 680);
    Stage(p, 0, 3200, 3200, 0);
    Stage(p, 4, 3200, 3200, 1, 63);
    stage->reset(p);  // Window hide. A re-used epoch must not retain particles.
    CHECK(Stage(p, 0, 3300, 3300) == start);
    CHECK(Visible(Stage(p, 6, 3400, 4000), 64, 9, 96, 33) > 680);
    CHECK(Stage(p, 0, 4100, 4100, 2) == start); // Coalesced hide and show.
    std::cout << "PASS stage only, pulse decay, 3-key threshold, repeat, jump, reset, clip\n";
  }
  void Ambient() {
    // A stage with no external sprites must schedule itself even at count 0.
    auto ambient = minimal;
    ambient.erase("layer-7.png");
    auto& skin = ambient["skin.yaml"];
    skin.erase(skin.find("decorations:"));
    ambient["stage.novafx"] = "NOVASTAGE 1\nheight 64\nwave 12 12 28 12 36\n";
    auto owner = Open(ambient);
    CHECK(owner && stage->height(owner.get()) == 64);
    const auto first = Stage(owner.get(), 0, 1000, 1000);
    CHECK(delay && Visible(first) > 70);
    const auto later = Stage(owner.get(), 0, 1000, 1250);
    CHECK(delay && first != later);
    CHECK(Stage(owner.get(), 8, 1250, 1250) == later);
    std::cout << "PASS sprite-free ambient playback and input-independent timing\n";
  }
  void Fallback() {
    auto old = Open({{"theme.yaml", "name: Test\n"}, {"motion.novafx", motion},
                     {"focus.novafx", focus}});
    CHECK(old && stage->height(old.get()) == 0);
    auto first = Legacy(old.get(), 0);
    CHECK(delay && Visible(first) > 3000 && first != Legacy(old.get(), 100));
    NovaUIRect box{20, 4, 18, 18};
    decoration->reset(old.get());
    CHECK(Visible(Draw([&] {
      CHECK(decoration->paint(old.get(), rt.Get(), &box, FALSE, &delay));
    })) > 80);
    auto mixed = minimal;
    mixed["motion.novafx"] = motion;
    auto good = Open(mixed);
    CHECK(good && stage->height(good.get()) && Legacy(good.get(), 0) == first);
    for (auto file : {"stage.novafx", "layer-7.png", "skin.yaml"}) {
      CHECK(!Open(minimal, file));
      CHECK(!Open(minimal, std::string("omit:") + file));
      auto bad = Open(mixed, file);
      CHECK(bad && !stage->height(bad.get()) && Legacy(bad.get(), 0) == first);
      auto missing = minimal;
      missing.erase(file);
      CHECK(!Open(missing));
    }
    auto invalid = minimal;
    invalid["layer-7.png"] = "not png";
    CHECK(!Open(invalid));
    invalid = minimal;
    auto& fake = invalid["skin.yaml"];
    fake.replace(fake.find("layer-7.png"), 11, "layer-17.png");
    fake += "# layer-7.png\n";
    CHECK(!Open(invalid));
    invalid = minimal;
    invalid["stage.novafx"] += "unknown 1\n";
    CHECK(!Open(invalid));
    invalid = minimal;
    invalid["stage.novafx"] = std::string(16385, 'x');
    CHECK(!Open(invalid));
    invalid = minimal;
    invalid["skin.yaml"] = "version: 2\nframe: frame.png\nslice: [1,1,1,1]\n";
    CHECK(!Open(invalid));
    std::cout << "PASS v1 background and focus, mixed tracks, rejected invalid attachments\n";
  }
};
} // namespace

int wmain(int argc, wchar_t** argv) {
  if (argc != 2 || FAILED(CoInitializeEx(nullptr, COINIT_APARTMENTTHREADED))) return 2;
  auto module = LoadLibraryExW(fs::absolute(argv[1]).c_str(), nullptr,
      LOAD_LIBRARY_SEARCH_DLL_LOAD_DIR | LOAD_LIBRARY_SEARCH_SYSTEM32);
  int result = 0;
  try {
    CHECK(module);
    Test test(module);
    test.Threshold();
    test.Ambient();
    test.Fallback();
  } catch (const std::exception& e) {
    std::cerr << "FAIL " << e.what() << '\n';
    result = 1;
  }
  if (module) FreeLibrary(module);
  CoUninitialize();
  return result;
}
