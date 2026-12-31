// Exercise the published DLL ABI using a 160 x 96 software target. No HWND,
// desktop, registry, IME, network or third-party artwork is involved.
#include "../Api.h"
#include "../Lifecycle.h"
#include "../NotePlan.h"
#include <NovaPlugins.h>
#include <wincodec.h>
#include <wrl/client.h>
#include <cmath>
#include <cstring>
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
void CheckRegistry() {
  using namespace nova_motion;
  const auto base = Asset | Frame;
  const auto mixed = Environment | Session;
  constexpr struct {
    const char* op;
    Effect kind;
    unsigned flags;
  } cases[] = {
      {"image 1 0 0 0 20 20", Effect::Image, 0},
      {"blink 1 0 0 0 20 20 400 250", Effect::Blink, Environment},
      {"gather 1 1 0 0 20 20 4 200 10", Effect::Gather, Session},
      {"wave 2 2 10 4 20", Effect::Wave, Environment},
      {"wave 2 2 10 4 20 8 10 2", Effect::Wave, mixed},
      {"pulse 8 8 4 240", Effect::Pulse, Session},
      {"halo 8 8 4 420 16 92", Effect::Halo, mixed},
      {"meter 0 9 110 8 8 1", Effect::Meter, Session},
      {"emit 0 0 40 3 0 8 9", Effect::Emit, Environment},
      {"emit 0 0 40 3 1 8 9", Effect::Emit, mixed},
      {"sparkle 0 0 10 40 8", Effect::Sparkle, Environment},
      {"ripple 0 0 10 40 8", Effect::Ripple, Environment},
      {"wake 0 2 158 11 920 34 6549503 16758732", Effect::Wake, Session}};
  for (const auto& c : cases) {
    nova_stage::Spec spec;
    CHECK(nova_stage::Parse(std::string("NOVASTAGE 1\nheight 64\n") + c.op, spec));
    const auto r = RegisterStage(spec.ops.front());
    CHECK(r.effect == c.kind && r.lifetimes == (base | c.flags));
  }
  CHECK(!RegisterStage({"unknown", {}}).lifetimes && !RegisterAtlas(-1, {}));
  for (int anchor : {NOVA_FX_BACKGROUND, NOVA_FX_LEFT, NOVA_FX_RIGHT}) {
    CHECK(RegisterAtlas(anchor, {}) == (base | Environment));
    CHECK(RegisterAtlas(anchor, "\nplays=000\n") == (base | Environment));
    CHECK(RegisterAtlas(anchor, "\nplays=001\n") == (base | Session));
  }
  for (int anchor : {NOVA_FX_STAMP, NOVA_FX_GLIDE, NOVA_FX_FLIGHT})
    CHECK(RegisterAtlas(anchor, {}) == (base | Session));
  std::cout << "PASS lifetime registration of 11 commands, 6 anchors and mixed variants\n";
}

void CheckNotePlans() {
  using nm::stage::NotePlan;
  unsigned forms = 0;
  bool example = false, other = false, compact = false;
  for (unsigned seed = 0; seed < 512; ++seed) {
    for (unsigned units : {1u, 2u, 7u, 8u, 127u, 128u}) {
      NotePlan plan, narrow;
      plan.Build(units, units * 24.f, 11, seed);
      narrow.Build(units, units * 12.f, 11, seed);
      CHECK(narrow.count <= plan.count);
      compact |= narrow.count < plan.count;
      for (const auto& score : {plan, narrow}) {
        std::string weights;
        unsigned used = 0;
        for (unsigned i = 0; i < score.count; ++i) {
          const auto& g = score.groups[i];
          CHECK(g.start == used && g.form < NotePlan::Count);
          forms |= 1u << g.form;
          used += g.pair() ? 2 : 1;
          weights += g.pair() ? '2' : '1';
        }
        CHECK(used == units);
        if (units == 8) {
          example |= weights == "112121";
          other |= weights != "112121";
        }
      }
    }
  }
  CHECK(example && other && compact && forms == (1u << NotePlan::Count) - 1);
  std::cout << "PASS note group budgets, random partitions and all six forms\n";
}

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
  const nm::TypingApi* typing;
  const nm::FocusApi* decoration;
  const nm::TargetApi* targets;
  const nm::LifecycleApi* life;
  const nm::CheckpointApi* checkpoint;
  ComPtr<IWICBitmap> bitmap;
  ComPtr<ID2D1RenderTarget> rt;
  UINT delay = 0;
  explicit Test(HMODULE dll)
      : api(Load<nm::GetApi>(dll, "NovaMotionGetApi")),
        stage(Load<nm::GetStageApi>(dll, "NovaMotionGetStageApi")),
        typing(Load<nm::GetTypingApi>(dll, "NovaMotionGetTypingApi")),
        decoration(Load<nm::GetFocusApi>(dll, "NovaMotionGetFocusApi")),
        targets(Load<nm::GetTargetApi>(dll, "NovaMotionGetTargetApi")),
        life(Load<nm::GetLifecycleApi>(dll, "NovaMotionGetLifecycleApi")),
        checkpoint(Load<nm::GetCheckpointApi>(dll, "NovaMotionGetCheckpointApi")) {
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
  void Arrange(void* p) {
    NovaUIRegions regions{};
    regions.panel_rect = regions.main_row_rect = {0, 0, 160, 32};
    nova_skin::Insets margin{};
    CHECK(api->arrange(p, &regions, &margin));
    CHECK(!margin.left && !margin.right && !margin.top && !margin.bottom);
    CHECK(!targets->select(p, &regions, nullptr));
  }
  auto Open(const Files& files, const std::string& corrupt = {}) {
    auto path = Fixture(files, corrupt);
    std::unique_ptr<void, decltype(api->close)> player(api->open(path.c_str()), api->close);
    if (player) Arrange(player.get());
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
  void ResumeScene() {
    auto files = minimal;
    files["stage.novafx"] =
        "NOVASTAGE 1\nheight 64\nwave 10 10 12 6 18\n"
        "ripple 5 5 48 15 14\nsparkle 8 8 1 37 12\n"
        "blink 7 1 0 12 22 18 800 300\nhalo 36 26 15 850 18 92\n"
        "emit 0 0 62 3 1 8 9\n";
    auto owner = Open(files);
    auto* p = owner.get();
    nm::Checkpoint snapshot{};
    CHECK(p && !life->prepare_device(nullptr, rt.Get()) && !life->prepare_device(p, nullptr));
    CHECK(!checkpoint->restore(p, &snapshot));
    CHECK(life->prepare_device(p, rt.Get()) && life->prepare_device(p, rt.Get()));
    life->resume(p, 1000);
    const auto idle = Stage(p, 0, 1000, 1000);
    life->resume(p, 1250);  // An extra notification must not restart the clock.
    const auto before = Stage(p, 5, 1250, 1450);
    CHECK(delay && idle != before && !checkpoint->save(p, &snapshot));
    // No catch-up. Even the last 42 ms between a paint and hide are excluded.
    life->suspend(p, 1492);
    life->suspend(p, 1550);
    stage->reset(p);
    CHECK(!Visible(Stage(p, 18, 1500, 1600)) && !delay);
    CHECK(checkpoint->save(p, &snapshot));
    auto invalid = snapshot;
    invalid.bytes[0] ^= 0xff;
    CHECK(!checkpoint->restore(p, &invalid));
    life->trim(p);
    life->trim(p);
    Arrange(p);
    life->resume(p, 601500);
    CHECK(before == Stage(p, 0, 601500, 601500, 2));
    // Saturated emitter budget follows the visible population across sessions.
    // A fresh key does not immediately add light until the attack starts.
    CHECK(before == Stage(p, 1, 601500, 601500, 2));
    CHECK(!checkpoint->restore(p, &snapshot));
    CHECK(before != Stage(p, 1, 601500, 601640, 2));
    owner.reset();
    auto restored = Open(files);
    p = restored.get();
    CHECK(p && checkpoint->restore(p, &snapshot));
    CHECK(life->prepare_device(p, rt.Get()));
    Arrange(p);
    life->resume(p, 981100);
    CHECK(before == Stage(p, 0, 981100, 981100, 3));
    CHECK(delay && before != Stage(p, 0, 981100, 982000, 3));
    std::cout << "PASS exact scene continuity, trim/rebind, checkpoint, no hidden ticks, emitter budget\n";
  }
  void ResetSession() {
    auto files = minimal;
    files["stage.novafx"] += "wave 9 9 48 4 14 8 10 2\n";
    auto owner = Open(files);
    auto* p = owner.get();
    CHECK(p);
    life->resume(p, 1000);
    const auto charged = Stage(p, 16, 1100, 2100);
    CHECK(Visible(charged, 64, 9, 96, 33));
    life->suspend(p, 2100);
    nm::Checkpoint snap{};
    CHECK(checkpoint->save(p, &snap));
    Arrange(p);
    life->resume(p, 801000);
    const auto fresh = Stage(p, 0, 801000, 801000);
    CHECK(!Visible(fresh, 64, 9, 96, 33));
    auto reference = Open(files);
    CHECK(reference && Stage(reference.get(), 0, 1000, 2100) == fresh);
    CHECK(checkpoint->restore(reference.get(), &snap));
    Arrange(reference.get());
    life->resume(reference.get(), 901000);
    CHECK(Stage(reference.get(), 0, 901000, 901000) == fresh);
    std::cout << "PASS counter, note plan and gather reset while retaining the wave phase\n";
  }
  void ResumeAtlas() {
    for (bool once : {true, false}) {
      std::string atlas = motion;
      if (once) atlas.insert(atlas.find("columns="), "plays=1\n");
      auto owner = Open({{"theme.yaml", "name: Beacon\n"}, {"motion.novafx", atlas},
                         {"focus.novafx", focus}});
      auto* p = owner.get();
      CHECK(p);
      life->resume(p, 1000);
      const auto first = Legacy(p, 0);
      const auto second = Legacy(p, 130);
      CHECK(first != second);
      life->suspend(p, 1130);
      CHECK(!Visible(Legacy(p, 130)) && !delay);
      life->trim(p);
      CHECK(life->prepare_device(p, rt.Get()));
      Arrange(p);
      CHECK(first == Legacy(p, 0) && !delay); // Reduced motion.
      life->resume(p, 601130);
      CHECK(Legacy(p, 130) == (once ? first : second));
      CHECK(Legacy(p, 230) == (once ? second : first));
    }
    std::cout << "PASS atlas loop resume, finite restart and reduced-motion pose\n";
  }
  void Emission() {
    auto files = minimal;
    files["stage.novafx"] = "NOVASTAGE 1\nheight 64\nemit 10 10 58 0 1 2 4\n";
    auto a = Open(files);
    auto b = Open(files);
    CHECK(a && b);
    life->resume(a.get(), 1000);
    life->resume(b.get(), 1000);
    Stage(a.get(), 2, 1100, 1100);
    auto on_time = Stage(a.get(), 2, 1100, 1450);
    CHECK(delay && Visible(on_time));
    CHECK(on_time == Stage(b.get(), 99, 1100, 1450));
    life->suspend(a.get(), 1500);
    Arrange(a.get());
    life->resume(a.get(), 512000);
    CHECK(on_time == Stage(a.get(), 1, 512000, 512000, 2));
    CHECK(Stage(a.get(), 2, 512649, 512649, 2) == Stage(b.get(), 99, 1100, 2099));
    CHECK(Stage(a.get(), 3, 512650, 512650, 2) != Stage(b.get(), 99, 1100, 2100));
    CHECK(!Visible(Stage(a.get(), 4, 512650, 520650, 2)) && !delay);
    std::cout << "PASS coalesced emit, pause-safe rolling budget and no stale particle replay\n";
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
  void Halo() {
    auto files = minimal;
    files["stage.novafx"] = "NOVASTAGE 1\nheight 64\nhalo 80 32 19 1400 32 92\n";
    auto owner = Open(files);
    CHECK(owner);
    auto p = owner.get();
    // Hold the contour phase constant while comparing key count and age.
    UINT epoch = 0;
    auto frame = [&](UINT keys, UINT age) {
      return Stage(p, keys, 3000 - age, 3000, ++epoch);
    };
    auto light = [](const Pixels& image) {
      unsigned sum = 0;
      for (size_t i = 3; i < image.size(); i += 4) sum += image[i];
      return sum;
    };
    const auto idle = frame(0, 0);
    CHECK(delay && Visible(idle));
    CHECK(frame(1, 0) == idle);
    const auto rising = light(frame(1, 70));
    const auto one = light(frame(1, 145));
    const auto three = light(frame(3, 145));
    const auto peak = frame(6, 145);
    CHECK(light(idle) < rising && rising < one && one < three && three < light(peak));
    CHECK(peak == frame(64, 145));
    CHECK(delay && !Visible(peak, 72, 24, 88, 40));
    // Each ray must cross a continuous bright band with translucent edges.
    // Separate radial bars leave gaps or hard opaque strokes.
    for (unsigned i = 0; i < 96; ++i) {
      const float angle = 6.2831853f * i / 96;
      int brightest = 0, soft = 0;
      for (int r = 10; r <= 30; ++r) {
        const int x = int(80 + r * std::cos(angle));
        const int y = int(32 + r * std::sin(angle));
        const int alpha = peak[4 * (x + 160 * y) + 3];
        brightest = (std::max)(brightest, alpha);
        if (alpha > 2 && alpha < 96) ++soft;
      }
      CHECK(brightest >= 100 && brightest < 236 && soft >= 3);
    }
    const auto fading = light(frame(3, 870));
    CHECK(light(idle) < fading && fading < three && frame(4, 1400) == idle);
    // A repeated snapshot must not charge the halo a second time.
    const auto live = frame(1, 145);
    CHECK(Stage(p, 1, 3000, 3000, epoch) == live);
    CHECK(frame(0, 0) == idle && delay);
    const auto later = Stage(p, 0, 3000, 3900, epoch);
    CHECK(delay && Visible(later));
    int changed = 0;
    for (size_t i = 3; i < later.size(); i += 4)
      changed += (later[i] > 30) != (idle[i] > 30);
    CHECK(changed > 40); // Contour motion, independent of the color shift.
    std::cout << "PASS flowing halo, soft contour, idle motion, attack, cap and release\n";
  }
  void Wake() {
    auto files = minimal;
    files["stage.novafx"] =
        "NOVASTAGE 1\nheight 64\nwake 0 2 136 8 720 28 65535 16752579\n";
    auto owner = Open(files);
    auto* p = owner.get();
    CHECK(p && stage->height(p) == 64);
    const D2D1_RECT_F rect{4, -64, 156, 29};
    const NovaUIRect left{10, 2, 36, 18}, right{94, 2, 52, 18};
    auto sample = [&](const NovaUIRect* chip, unsigned seq, UINT at, UINT now,
                      UINT session = 1) {
      nm::Input input{session, 1000, at, seq};
      return Draw([&] {
        CHECK(typing->paint(p, rt.Get(), &rect, chip, &input, now, &delay));
      });
    };
    CHECK(!Visible(Stage(p, 1, 1100, 1100)) && !delay);
    auto first = sample(&left, 1, 1100, 1210);
    CHECK(delay && Visible(first, 4, 78, 54, 93) && !Visible(first, 70, 64));
    CHECK(first == sample(&right, 1, 1100, 1210));  // selection alone
    auto both = sample(&right, 3, 1230, 1300);
    CHECK(Visible(both, 4, 77, 52, 93) && Visible(both, 90, 78, 156, 93));
    CHECK(!Visible(both, 0, 93) && !Visible(both, 0, 0, 160, 64));
    CHECK(!Visible(sample(&right, 3, 1230, 2100)) && !delay);
    CHECK(!Visible(sample(nullptr, 4, 2130, 2130)));
    CHECK(!Visible(sample(&left, 4, 2130, 2140)));
    CHECK(Visible(sample(&left, 5, 2150, 2200)));
    CHECK(!Visible(sample(&left, 0, 2210, 2210, 2)));
    stage->reset(p);
    CHECK(Visible(sample(&right, 1, 2300, 2300)));
    std::cout << "PASS typing wake, two chips, clipping, expiration and reset\n";
  }
  void RowMeter() {
    auto files = minimal;
    files["stage.novafx"] = "NOVASTAGE 1\nheight 64\nmeter 0 0 80 8 16 1 1\n";
    auto owner = Open(files);
    CHECK(owner && stage->height(owner.get()) == 64);
    const D2D1_RECT_F frame{0, -64, 160, 32};
    auto sample = [&](void* p, UINT count, UINT now) {
      nm::Input input{1, 1000, 1100, count};
      return Draw([&] {
        CHECK(typing->paint(p, rt.Get(), &frame, nullptr, &input, now, &delay));
      });
    };
    NovaUIRegions r{};
    r.panel_rect = r.main_row_rect = {0, 0, 160, 32};
    r.has_blocks = r.has_preedit = r.has_candidates = 1;
    auto arrange = [&](void* p) {
      nova_skin::Insets margin{};
      CHECK(api->arrange(p, &r, &margin));
      CHECK(!targets->select(p, &r, nullptr));
    };
    auto confined = [](const Pixels& pixels, int top, int bottom) {
      // The render target is translated by the 64-pixel stage inset.
      const int n = Visible(pixels);
      CHECK(n > 0 && n == Visible(pixels, 0, 64 + top, 160, 64 + bottom));
    };
    void* p = owner.get();
    r.preedit_rect = {4, 1, 100, 9};
    r.candidates_rect = {4, 16, 146, 16};
    arrange(p);
    CHECK(!Visible(Stage(p, 1, 1100, 1100)));
    confined(sample(p, 1, 1100), 10, 16);
    CHECK(delay);
    auto settled = sample(p, 1, 1700);
    CHECK(!delay && settled != sample(p, 8, 1700));

    r.upward = 1;
    r.candidates_rect = {4, 0, 146, 17};
    r.preedit_rect = {4, 23, 100, 9};
    arrange(p);
    confined(sample(p, 8, 1700), 17, 23);
    r.preedit_rect.y = 17;
    arrange(p);
    CHECK(!Visible(sample(p, 9, 1700)) && !delay);

    // Six arguments and explicit target 0 both stay on the original stage.
    r.preedit_rect.y = 23;
    Pixels legacy;
    for (auto suffix : {"\n", " 0\n"}) {
      files["stage.novafx"] = std::string("NOVASTAGE 1\nheight 64\nmeter 0 44 80 8 16 1") + suffix;
      auto old = Open(files);
      CHECK(old);
      arrange(old.get());
      auto top = Stage(old.get(), 8, 1100, 1700);
      CHECK(Visible(top) && (legacy.empty() || legacy == top));
      CHECK(!Visible(sample(old.get(), 8, 1700)));
      legacy = top;
    }
    std::cout << "PASS row meter, reversed rows, zero gap, legacy stage anchor\n";
  }
  void WaveNotes() {
    auto files = minimal;
    files["stage.novafx"] = "NOVASTAGE 1\nheight 64\nwave 15 15 28 7 32 12 10 2\n";
    auto owner = Open(files);
    CHECK(owner && stage->height(owner.get()) == 64);
    // Compare at the same wave phase, after the particles have settled.
    auto sample = [&](UINT count, UINT epoch = 1) {
      return Stage(owner.get(), count, 1300, 2400, epoch);
    };
    auto previous = sample(0);
    CHECK(delay && Visible(previous));
    const auto empty = previous;
    for (UINT note = 1; note <= 12; ++note) {
      CHECK(sample(2 * note - 1) == previous);
      auto next = sample(2 * note);
      int left = 0, right = 0;
      for (int y = 0; y < 64; ++y)
        for (int x = 0; x < 160; ++x) {
          const int i = 4 * (160 * y + x);
          if (std::memcmp(previous.data() + i, next.data() + i, 4)) {
            ++(x < 80 ? left : right);
            // On a transparent stage a dark contour would produce opaque,
            // low-luminance pixels around otherwise bright noteheads.
            if (next[i + 3] > 185)
              CHECK(next[i] + next[i + 1] + next[i + 2] > 1.3f * next[i + 3]);
          }
        }
      CHECK(delay && left + right > 0);
      if (note == 1) CHECK(left > right);
      if (note == 12) CHECK(right > left);
      previous.swap(next);
    }
    CHECK(sample(37) == previous);
    CHECK(sample(0, 2) == empty);
    const auto gathering = Stage(owner.get(), 2, 2200, 2400, 2);
    CHECK(gathering != empty);
    const auto other = sample(24, 3);
    CHECK(other != previous && sample(24, 3) == other);
    // Same seed and clock reproduce a settled arrangement even when
    // all of the intermediate input snapshots have been skipped.
    CHECK(sample(24, 1) == previous);
    CHECK(gathering != sample(2, 2));
    std::cout << "PASS wave notes, two-key steps, gathering, stable session variation, saturation and reset\n";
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
    CheckRegistry();
    test.ResumeScene();
    test.ResetSession();
    test.ResumeAtlas();
    test.Emission();
    test.Threshold();
    test.Halo();
    test.Wake();
    test.RowMeter();
    CheckNotePlans();
    test.WaveNotes();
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
