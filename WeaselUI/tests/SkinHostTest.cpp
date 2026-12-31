#include <NovaTheme.h>
#include <NovaPlugins.h>
#include <wincodec.h>

#include <cmath>
#include <cstring>
#include <iostream>
#include <stdexcept>

#include "../../NovaSkinRenderer/Api.h"
#include "../NovaRenderer.h"
#include "../TypingChip.h"
using Microsoft::WRL::ComPtr;
using weasel::NovaRenderer;
namespace fs = std::filesystem;
#define REQUIRE(test)                  \
  do {                                 \
    if (!(test))                       \
      throw std::runtime_error(#test); \
  } while (false)
namespace {

void test_typing_chip() {
  NovaUIBlock blocks[3]{};
  NovaUIChipRegion chips[3]{};
  for (int i = 0; i < 3; ++i) {
    blocks[i].from = 2 * i;
    blocks[i].to = 2 * i + 2;
    chips[i].rect = {10. + i * 50., 40., 42., 22.};
  }
  // Wrap the last chip above the other two. Raw screen position and the
  // first overview item must not override source order or the actual caret.
  chips[2].rect = {10., 8., 33., 22.};
  blocks[0].overview = 1;
  NovaUIContent c{};
  c.blocks = blocks;
  c.block_count = 3;
  c.cursor = 6;
  auto selected = [&] { return weasel::TypingChip(c, chips, 3); };
  REQUIRE(selected().y == 8.);
  chips[2].rect.width = 58.;
  REQUIRE(selected().width == 58.);
  c.cursor = 4;
  REQUIRE(selected().x == 60.);
  c.cursor = 2;
  REQUIRE(selected().x == 10. && selected().y == 40.);
  int map[] = {0, 1, 3, 4, 7, 8, 10};
  c.letter_map = map;
  c.letter_map_count = 7;
  c.has_letter_cursor = 1;
  c.letter_cursor = 5;
  REQUIRE(selected().x == 60.);
  chips[0].focused = 1;
  REQUIRE(selected().x == 10. && selected().y == 40.);
  chips[0].focused = 0;
  c.has_letter_cursor = 0;
  c.cursor = 9;  // unfinished letters beyond the current tree
  REQUIRE(selected().y == 8.);
  chips[2].rect.width = 0.;
  REQUIRE(selected().x == 60.);
  REQUIRE(weasel::TypingChip(c, nullptr, 0).width == 0.);
}

NovaRenderer::Style style(const fs::path& path) {
  NovaRenderer::Style s;
  s.theme_path = fs::absolute(path / "theme.yaml");
  s.theme.reset(nova_ui_theme_load(s.theme_path.u8string().c_str()),
                nova_ui_theme_free);
  REQUIRE(s.theme);
  std::string parse = nova_ui_theme_problems(s.theme.get());
  std::string check = nova_ui_theme_check(s.theme.get());
  std::cout << path.filename() << " parse=" << parse << " contrast=" << check
            << '\n';
  // Contrast advice is reported separately from invalid theme syntax.
  REQUIRE(parse.empty());
  return s;
}

struct Graphics {
  ComPtr<IDWriteFactory> dw;
  ComPtr<IWICImagingFactory> wic;
  ComPtr<ID2D1Factory> d2d;
  int draws = 0;
  Graphics() {
    REQUIRE(SUCCEEDED(DWriteCreateFactory(
        DWRITE_FACTORY_TYPE_SHARED, __uuidof(IDWriteFactory),
        reinterpret_cast<IUnknown**>(dw.GetAddressOf()))));
    REQUIRE(
        SUCCEEDED(CoCreateInstance(CLSID_WICImagingFactory, nullptr,
                                   CLSCTX_INPROC_SERVER, IID_PPV_ARGS(&wic))));
    REQUIRE(SUCCEEDED(D2D1CreateFactory(D2D1_FACTORY_TYPE_SINGLE_THREADED,
                                        d2d.GetAddressOf())));
  }
  std::vector<BYTE> draw(NovaRenderer& r, float scale, bool checkLamp = true,
                         ULONGLONG now = 1000, bool animate = true, int hover = -1) {
    const UINT w = UINT(std::ceil(scale * r.width())),
               h = UINT(std::ceil(scale * r.height()));
    ComPtr<IWICBitmap> bitmap;
    ComPtr<ID2D1RenderTarget> target;
    REQUIRE(SUCCEEDED(wic->CreateBitmap(w, h, GUID_WICPixelFormat32bppPBGRA,
                                        WICBitmapCacheOnLoad, &bitmap)));
    REQUIRE(SUCCEEDED(d2d->CreateWicBitmapRenderTarget(
        bitmap.Get(), D2D1::RenderTargetProperties(), &target)));
    target->BeginDraw();
    target->Clear(D2D1::ColorF(0, 0.0f));
    REQUIRE(r.Paint(target.Get(), scale, hover, animate, now));
    REQUIRE(SUCCEEDED(target->EndDraw()));
    std::vector<BYTE> pix(w * h * 4);
    REQUIRE(SUCCEEDED(
        bitmap->CopyPixels(nullptr, w * 4, UINT(pix.size()), pix.data())));
    int visible = 0, outside = 0;
    for (UINT i = 0; i < w * h; ++i)
      if (pix[i * 4 + 3] > 16) {
        ++visible;
        if (r.has_skin() &&
            i % w >= std::ceil(scale * (r.content_left() +
                                        r.skin_layout()->frame.right)))
          ++outside;
      }
    REQUIRE(visible > 50);
    if (r.has_skin() && checkLamp)
      REQUIRE(outside > 0);
    ++draws;
    return pix;
  }
};

void compare(NovaRenderer& plain, NovaRenderer& image) {
  REQUIRE(plain.content_width() == image.content_width() &&
          plain.content_height() == image.content_height());
  NovaUIHit p{}, q{};
  int n = 0;
  for (; plain.GetHit(n, &p); ++n) {
    REQUIRE(image.GetHit(n, &q) && p.action == q.action && p.value == q.value);
    auto a = p.rect, b = q.rect;
    REQUIRE(a.x == b.x && a.y == b.y && a.width == b.width &&
            a.height == b.height);
    double x = a.x + a.width * .5, y = a.y + a.height * .5;
    REQUIRE(plain.HitTest(x, y) == n);
    REQUIRE(image.HitTest(x + image.content_left(), y + image.content_top()) ==
            n);
  }
  REQUIRE(n >= 2 && !image.GetHit(n, &q));
  if (image.has_skin()) {
    REQUIRE(image.HitTest(0, 0) == -1);
    REQUIRE(image.HitTest(image.width() - 1, image.height() / 2) == -1);
  } else
    REQUIRE(image.width() == plain.width() && image.height() == plain.height());
}

void test_async(Graphics& g,
                const fs::path& dll,
                NovaRenderer::Style base,
                NovaRenderer::Style full,
                const NovaUIContent& list) {
  using nova_theme::kTimeout;
  using nova_theme::lookups;
  using nova_theme::Request;
  using nova_theme::submissions;
  const auto build = [&](NovaRenderer& host, const NovaRenderer::Style& s) {
    REQUIRE(host.BuildContent(g.dw.Get(), &list, s, 600, false));
  };
  NovaRenderer plain;
  build(plain, base);
  const auto fallback = g.draw(plain, 1.f);
  std::vector<BYTE> skinned;
  {
    NovaRenderer image;
    build(image, full);
    REQUIRE(image.has_skin());
    skinned = g.draw(image, 1.f);
  }
  const auto window = CreateWindowExW(0, L"STATIC", L"", 0, 0, 0, 0, 0,
                                      HWND_MESSAGE, nullptr, nullptr, nullptr);
  REQUIRE(window);
  base.skin_window = full.skin_window = window;
  const auto message = [&](bool expected) {
    MSG msg{};
    const auto id = NovaRenderer::kSkinReady;
    if (expected) {
      REQUIRE(PeekMessageW(&msg, window, id, id, PM_REMOVE));
      REQUIRE(msg.message == id && msg.wParam == 0 && msg.lParam == 0);
    }
    REQUIRE(!PeekMessageW(&msg, window, id, id, PM_REMOVE));
  };
  const auto start = [&](NovaRenderer& host, const NovaRenderer::Style& s,
                         const fs::path& file) {
    const unsigned attempts = lookups, jobs = submissions;
    auto request = std::make_shared<Request>(file);
    REQUIRE(request->entered && request->proceed && request->finished);
    nova_theme::next = request;
    build(host, s);
    REQUIRE(submissions == jobs + 1);
    REQUIRE(WaitForSingleObject(request->entered, kTimeout) == WAIT_OBJECT_0);
    REQUIRE(lookups == attempts + 1 && !request->timed_out);
    REQUIRE(!host.SkinReady() && !host.has_skin());
    return request;
  };
  const auto resume = [](const std::shared_ptr<Request>& request) {
    REQUIRE(SetEvent(request->proceed));
    REQUIRE(WaitForSingleObject(request->finished, kTimeout) == WAIT_OBJECT_0);
    REQUIRE(!request->timed_out);
  };
  const auto finish = [&](const std::shared_ptr<Request>& request, bool ready) {
    resume(request);
    message(ready);
  };
  {
    NovaRenderer host;
    const NovaUIContent empty{};
    auto gap = [&](const NovaRenderer::Style& style, bool retained) {
      REQUIRE(!host.BuildContent(g.dw.Get(), &empty, style, 600, false));
      REQUIRE(host.WaitingForContent() == retained);
      REQUIRE(!host.has_skin() && !host.skin_layout());
      REQUIRE(host.width() == 0 && host.height() == 0);
      REQUIRE(host.HitTest(0, 0) == -1 && host.BlockEnd(0) == -1);
    };
    gap(full, false);
    auto request = start(host, full, dll);
    const unsigned jobs = submissions, attempts = lookups;
    compare(plain, host);
    REQUIRE(g.draw(host, 1.f) == fallback);
    build(host, full);
    REQUIRE(!host.has_skin() && !host.SkinReady());
    message(false);
    gap(full, true);
    finish(request, true);
    REQUIRE(host.SkinReady() && !host.has_skin());
    build(host, full);
    REQUIRE(!host.SkinReady() && host.has_skin());
    compare(plain, host);
    REQUIRE(g.draw(host, 1.f) == skinned);
    gap(full, true);
    gap(full, true);
    build(host, full);
    REQUIRE(host.has_skin() && submissions == jobs && lookups == attempts);
    REQUIRE(!host.WaitingForContent() && g.draw(host, 1.f) == skinned);
    // Device loss can happen while a composition is still visible.
    host.TrimDeviceResources();
    REQUIRE(host.has_skin() && submissions == jobs && lookups == attempts);
    compare(plain, host);
    REQUIRE(g.draw(host, 1.f) == skinned);
    gap(base, false);
    build(host, base);
    REQUIRE(!host.has_skin());
  }
  {
    // With no test request staged, Submit returns FALSE without dispatching.
    NovaRenderer host;
    const unsigned jobs = submissions, attempts = lookups;
    nova_theme::next.reset();
    build(host, full);
    build(host, full);
    REQUIRE(submissions == jobs + 1 && lookups == attempts);
    REQUIRE(!host.has_skin() && !host.SkinReady());
    REQUIRE(g.draw(host, 1.f) == fallback);
    message(false);
  }
  for (auto file : {fs::current_path() / L"missing" / L"missing.dll",
                    fs::current_path() / L"Incompatible.dll"}) {
    NovaRenderer host;
    auto request = start(host, full, file);
    const unsigned jobs = submissions, attempts = lookups;
    host.ClearContent(full);
    REQUIRE(host.WaitingForContent());
    finish(request, false);
    REQUIRE(!host.SkinReady() && !host.WaitingForContent());
    build(host, full);
    build(host, full);
    REQUIRE(!host.has_skin() && submissions == jobs && lookups == attempts);
    REQUIRE(g.draw(host, 1.f) == fallback);
    // Component installation resets the host even if the theme is unchanged.
    host.Reset();
    finish(start(host, full, dll), true);
    build(host, full);
    REQUIRE(host.has_skin() && g.draw(host, 1.f) == skinned);
  }
  {
    NovaRenderer host;
    auto obsolete = start(host, full, dll);
    const unsigned attempts = lookups;
    auto regular = std::make_shared<Request>(dll);
    nova_theme::next = regular;
    build(host, base);
    finish(regular, false);
    REQUIRE(lookups == attempts);
    finish(obsolete, false);
    REQUIRE(!host.SkinReady() && !host.has_skin());
    REQUIRE(g.draw(host, 1.f) == fallback);
  }
  {
    NovaRenderer host;
    auto obsolete = start(host, full, dll);
    host.Reset();
    finish(obsolete, false);
    REQUIRE(!host.SkinReady() && !host.has_skin());
  }
  // A fresh metadata object at the same path replaces the previous job.
  auto updated = style(full.theme_path.parent_path());
  updated.skin_window = window;
  enum class Order { PostedBeforeSwitch, ObsoleteFirst, CurrentFirst };
  for (auto order :
       {Order::PostedBeforeSwitch, Order::ObsoleteFirst, Order::CurrentFirst}) {
    NovaRenderer host;
    auto obsolete = start(host, full, dll);
    if (order == Order::PostedBeforeSwitch) {
      // Leave the notification queued until the new theme is active.
      resume(obsolete);
      REQUIRE(host.SkinReady());
    }
    auto current = start(host, updated, dll);
    if (order == Order::PostedBeforeSwitch)
      message(true);
    if (order == Order::ObsoleteFirst)
      finish(obsolete, false);
    REQUIRE(!host.SkinReady() && !host.has_skin());
    build(host, updated);
    REQUIRE(g.draw(host, 1.f) == fallback);
    finish(current, true);
    REQUIRE(host.SkinReady());
    build(host, updated);
    if (order == Order::CurrentFirst)
      finish(obsolete, false);
    REQUIRE(!host.SkinReady() && host.has_skin());
    REQUIRE(g.draw(host, 1.f) == skinned);
  }
  {
    // Two callbacks are blocked. Only the latest queued revision should run
    // when the first callback becomes available, with no further submission.
    auto third = style(full.theme_path.parent_path());
    auto latest = style(full.theme_path.parent_path());
    third.skin_window = latest.skin_window = window;
    NovaRenderer host;
    const unsigned jobs = submissions, attempts = lookups;
    auto first = start(host, full, dll);
    auto second = start(host, updated, dll);
    build(host, third);
    build(host, latest);
    REQUIRE(submissions == jobs + 2 && lookups == attempts + 2);
    REQUIRE(!host.SkinReady() && !host.has_skin());
    REQUIRE(g.draw(host, 1.f) == fallback);
    message(false);
    finish(first, true);
    REQUIRE(WaitForSingleObject(second->finished, 0) == WAIT_TIMEOUT);
    REQUIRE(submissions == jobs + 2 && lookups == attempts + 3);
    REQUIRE(host.SkinReady());
    build(host, latest);
    finish(second, false);
    REQUIRE(submissions == jobs + 2 && lookups == attempts + 3);
    REQUIRE(!host.SkinReady() && host.has_skin());
    REQUIRE(g.draw(host, 1.f) == skinned);
  }
  REQUIRE(!GetModuleHandleW(dll.c_str()));
  {
    auto host = std::make_unique<NovaRenderer>();
    auto obsolete = start(*host, full, dll);
    host.reset();
    finish(obsolete, false);
  }
  REQUIRE(!GetModuleHandleW(dll.c_str()));
  REQUIRE(DestroyWindow(window));
  std::cout << "PASS async fallback, notification, cache, cancellation, "
               "coalescing and destruction\n";
}

// Exercise both DLLs in isolation. The atlas consists of three RGBA
// pixels (red, green, blue). Only the first two form the active loop.
void test_motion(Graphics& g, const fs::path& dll, const fs::path& root,
                 const NovaUIContent& list) {
  const auto component = dll.parent_path() / L"NovaMotionRenderer.dll";
  if (!fs::exists(component)) {
    std::cout << "Motion component not supplied, static-only host\n";
    return;
  }
  const auto dir = fs::current_path() /
                   ("effects-" + std::to_string(GetCurrentProcessId()) + "-" +
                    std::to_string(GetTickCount64()));
  REQUIRE(fs::create_directory(dir));
  const auto mixed = dir / "mixed";
  fs::copy(root / "grid-lamp-static", mixed, fs::copy_options::recursive);
  constexpr char png[] =
      "\x89\x50\x4e\x47\x0d\x0a\x1a\x0a\x00\x00\x00\x0d\x49\x48"
      "\x44\x52\x00\x00\x00\x03\x00\x00\x00\x01\x08\x06\x00\x00"
      "\x00\x1b\xe0\x14\xb4\x00\x00\x00\x12\x49\x44\x41\x54\x78"
      "\x9c\x63\xf8\xcf\xc0\xf0\x1f\x0c\x19\xfe\xff\x07\x00\x23"
      "\xe9\x05\xfb\x70\x95\x9d\x62\x00\x00\x00\x00\x49\x45\x4e"
      "\x44\xae\x42\x60\x82";
  const auto bytes = "NOVAFX 1\nanchor=right\nwidth=30\ncolumns=3\n"
                     "idle_ms=100\nidle_from=2\ndurations=40,60,90\n\n" +
                     std::string(png, sizeof(png) - 1);
  std::ofstream(mixed / "motion.novafx", std::ios::binary) << bytes;
  std::ofstream(mixed / "manifest.yaml", std::ios::app | std::ios::binary)
      << "\n  motion.novafx: " << nova_plugins::sha256(bytes) << "\n";
  const auto base = style(root / "grid-lamp-base");
  auto build = [&](NovaRenderer& host, const NovaRenderer::Style& s) {
    REQUIRE(host.BuildContent(g.dw.Get(), &list, s, 600, false));
  };
  NovaRenderer plain;
  build(plain, base);
  nova_theme::component = dir / dll.filename();
  {
    NovaRenderer missing;
    build(missing, style(mixed));
    REQUIRE(!missing.has_skin() && !missing.NextMotionFrame());
    compare(plain, missing);
  }
  fs::copy_file(component, dir / component.filename());
  {
    NovaRenderer live;
    const auto s = style(mixed);
    build(live, s);
    REQUIRE(live.has_motion() && live.content_left() == 0);
    REQUIRE(live.width() == plain.width() + 30);
    compare(plain, live);
    for (float scale : {1.f, 1.25f, 1.5f, 2.f}) {
      live.ResetMotion();
      const auto red = g.draw(live, scale, false, 1000);
      REQUIRE(live.NextMotionFrame() == 40);
      const auto green = g.draw(live, scale, false, 1040);
      REQUIRE(green != red && live.NextMotionFrame() == 60);
      build(live, s);
      const auto blue = g.draw(live, scale, false, 1100);
      REQUIRE(blue != green && blue != red && !live.NextMotionFrame());
      live.MotionActivity(1200);
      REQUIRE(g.draw(live, scale, false, 1200) == red && live.NextMotionFrame() == 40);
      REQUIRE(g.draw(live, scale, false, 1250, false) == red && !live.NextMotionFrame());
      live.ResetMotion();
      REQUIRE(!live.NextMotionFrame());
    }
    live.Reset();
    REQUIRE(!live.has_motion() && !live.NextMotionFrame());
  }
  const auto focus = dir / "focus-only";
  fs::copy(root / "grid-lamp-base", focus, fs::copy_options::recursive);
  const auto glass = "NOVAFX 1\nanchor=glide\ncolumns=1\ndurations=60\ntravel_ms=300\n\n" +
                     std::string(png, sizeof(png) - 1);
  for (const auto& folder : {mixed, focus}) {
    std::ofstream(folder / "focus.novafx", std::ios::binary) << glass;
    std::ofstream(folder / "manifest.yaml", std::ios::app | std::ios::binary)
        << "\n  focus.novafx: " << nova_plugins::sha256(glass) << "\n";
  }
  {
    NovaRenderer live;
    const auto s = style(focus);
    auto selection = list;
    auto select = [&](int i) {
      selection.highlighted = i;
      REQUIRE(live.BuildContent(g.dw.Get(), &selection, s, 600, false));
    };
    select(0);
    REQUIRE(live.has_motion() && live.width() == plain.width());
    compare(plain, live);
    auto first = g.draw(live, 1.f, false, 1000);
    REQUIRE(first != g.draw(plain, 1.f, false) && !live.NextMotionFrame());
    select(1);
    auto departure = g.draw(live, 1.f, false, 1200);
    REQUIRE(live.NextMotionFrame() == 34);
    auto mid = g.draw(live, 1.f, false, 1350);
    REQUIRE(departure != mid && live.NextMotionFrame() == 34);
    auto end = g.draw(live, 1.f, false, 1500);
    REQUIRE(mid != end && !live.NextMotionFrame());
    compare(plain, live);
    select(0);
    REQUIRE(g.draw(live, 1.f, false, 1530, false) == first && !live.NextMotionFrame());
    select(-1);
    g.draw(live, 1.f, false, 1560);
    REQUIRE(!live.NextMotionFrame());
  }
  fs::copy_file(dll, nova_theme::component);
  {
    // Exercise the optional component together with v2 slot replacements
    // (v5 Windows ABI), across both expansion directions and all layouts.
    const auto slots = dir / "slots";
    fs::copy(focus, slots, fs::copy_options::recursive);
    const std::string artwork(png, sizeof(png) - 1);
    auto add = [](const fs::path& folder, const char* file, const std::string& data) {
      std::ofstream(folder / file, std::ios::binary) << data;
      std::ofstream(folder / "manifest.yaml", std::ios::app | std::ios::binary)
          << "\n  " << file << ": " << nova_plugins::sha256(data) << "\n";
    };
    add(slots, "art.png", artwork);
    add(slots, "skin.yaml",
        "version: 2\npreedit_skin: {image: art.png, slice: [1,0,1,0]}\n"
        "chip_focus_skin: {image: art.png, slice: [1,0,1,0]}\n");
    // Multiple frames force a timer even with a stationary glide decoration.
    add(slots, "motion.novafx",
        "NOVAFX 1\nanchor=background\ncolumns=3\ndurations=80,80,80\n"
        "viewport=1\nband_height=1\n\n" + artwork);
    NovaUIChoice alts[] = {{"等"}, {"登"}};
    NovaUIBlock block{};
    block.word.text = "灯";
    block.to = 4;
    block.focused = 1;
    block.alts = alts;
    block.alt_count = 2;
    NovaUIContent tree{};
    tree.blocks = &block;
    tree.block_count = 1;
    tree.letters = "deng";
    tree.cursor = 4;
    auto s = style(slots);
    auto fallback = style(root / "grid-lamp-base");
    for (auto mode : {"segmented", "classic", "horizontal", "input_box"}) {
      REQUIRE(nova_ui_theme_set(s.theme.get(), "layout/mode", mode));
      REQUIRE(nova_ui_theme_set(fallback.theme.get(), "layout/mode", mode));
      for (bool up : {false, true}) {
        NovaRenderer live, original;
        REQUIRE(live.BuildContent(g.dw.Get(), &tree, s, 620, up));
        REQUIRE(original.BuildContent(g.dw.Get(), &tree, fallback, 620, up));
        REQUIRE(live.has_motion() && live.skin_layout() &&
                live.skin_layout()->replaces != 0);
        compare(original, live);
        g.draw(live, 1.5f, false);
        REQUIRE(live.NextMotionFrame() == 80);
      }
    }

    // Pixels outside the fixed band must be identical to the base theme.
    const auto band = dir / "band";
    fs::copy(root / "grid-lamp-base", band, fs::copy_options::recursive);
    add(band, "motion.novafx",
        "NOVAFX 1\nanchor=background\ncolumns=1\ndurations=80\n"
        "band_height=12\n\n" + artwork);
    const auto fixed = style(band);
    for (bool up : {false, true}) {
      NovaRenderer live, original;
      REQUIRE(live.BuildContent(g.dw.Get(), &tree, fixed, 620, up));
      REQUIRE(original.BuildContent(g.dw.Get(), &tree, base, 620, up));
      compare(original, live);
      REQUIRE(live.has_motion());
      auto actual = g.draw(live, 1.f, false);
      auto expected = g.draw(original, 1.f, false);
      REQUIRE(actual.size() == expected.size() && actual != expected);
      auto skip = std::size_t(std::ceil(live.width())) * 4 * 13;
      REQUIRE(actual.size() > skip * 2);
      auto start = up ? 0 : skip;
      REQUIRE(std::memcmp(actual.data() + start, expected.data() + start,
                          actual.size() - skip) == 0);
    }
    std::cout << "PASS v2 slots + viewport + focus, fixed band clipping and hit maps\n";

    // The exact same tree shifts in both axes. Compare changed pixels at
    // two instants, independently of theme colors and host font metrics.
    for (const std::string name : {"main_row", "candidate_list", "current"}) {
      const auto folder = dir / name;
      fs::copy(root / "grid-lamp-base", folder, fs::copy_options::recursive);
      const bool current = name == "current", main = name == "main_row";
      add(folder, current ? "focus.novafx" : "motion.novafx",
          std::string("NOVAFX 1\nanchor=") + (current ? "stamp" : "background") +
              "\ntarget=" + name + "\ncolumns=3\ndurations=80,80,80\n\n" + artwork);
      // An opaque slot image must not conceal list-targeted artwork.
      add(folder, "art.png", artwork);
      add(folder, "skin.yaml",
          "version: 2\ncandidates_skin: {image: art.png, slice: [1,0,1,0]}\n");
      const auto themed = style(folder);
      for (auto mode : {"segmented", "classic", "horizontal", "input_box"}) {
        REQUIRE(nova_ui_theme_set(themed.theme.get(), "layout/mode", mode));
        REQUIRE(nova_ui_theme_set(fallback.theme.get(), "layout/mode", mode));
        REQUIRE(nova_ui_theme_set(themed.theme.get(), "style/highlight", "text"));
        REQUIRE(nova_ui_theme_set(fallback.theme.get(), "style/highlight", "text"));
        for (bool up : {false, true}) {
          NovaRenderer live, original;
          auto rebuild = [&] {
            REQUIRE(live.BuildContent(g.dw.Get(), &tree, themed, 620, up));
            REQUIRE(original.BuildContent(g.dw.Get(), &tree, fallback, 620, up));
            REQUIRE(live.has_motion());
            compare(original, live);
          };
          block.alt_count = 0;
          block.has_current = 0;
          rebuild();
          g.draw(live, 1.f, false, 1000);
          REQUIRE(live.NextMotionFrame() == (main ? 80u : 0u));
          block.alt_count = 2;
          block.has_current = 1;
          for (int active : {1, 2}) {
            block.current = active;
            rebuild();
            NovaUIHit h{};
            NovaUIRect items[2]{};
            int pins = 0, first = -1;
            for (int i = 0; live.GetHit(i, &h); ++i) {
              if (h.action != NOVA_ACTION_PIN)
                continue;
              if (!pins)
                first = i;
              REQUIRE(pins < 2);
              items[pins++] = h.rect;
            }
            REQUIRE(pins == 2);
            const ULONGLONG now = 1000 + 240 * active;
            auto red = g.draw(live, 1.f, false, now);
            REQUIRE(live.NextMotionFrame() == 80);
            auto green = g.draw(live, 1.f, false, now + 80);
            REQUIRE(red != green);
            const size_t width = size_t(std::ceil(live.width()));
            int changed[2]{};
            for (size_t n = 0; n < red.size() / 4; ++n) {
              if (!std::memcmp(&red[4 * n], &green[4 * n], 4))
                continue;
              double x = double(n % width) - live.content_left() + .5;
              double y = double(n / width) - live.content_top() + .5;
              for (int p = 0; p < 2; ++p) {
                const auto& b = items[p];
                if (x > b.x + 3 && x < b.x + b.width - 3 &&
                    y > b.y + 5 && y < b.y + b.height - 5)
                  ++changed[p];
              }
            }
            for (int p = 0; p < 2; ++p)
              REQUIRE((changed[p] > 0) == (!main && (!current || p + 1 == active)));
            if (name == "candidate_list")
              REQUIRE(g.draw(live, 1.f, false, now + 80, true, first) != green);
            REQUIRE(g.draw(live, 1.f, false, now + 90, false) == red);
            REQUIRE(!live.NextMotionFrame());
          }
          block.has_current = 0;
          rebuild();
          g.draw(live, 1.f, false, 2000);
          REQUIRE(bool(live.NextMotionFrame()) == !current);
          block.alt_count = 0;
          rebuild();
          g.draw(live, 1.f, false, 2100);
          REQUIRE(bool(live.NextMotionFrame()) == main);
        }
      }
    }
    std::cout << "PASS targeted main row, list and current item: visible pixels, hover, timing and hit maps\n";
  }
  {
    NovaRenderer both;
    build(both, style(mixed));
    REQUIRE(both.has_motion() && both.content_left() > 0);
    compare(plain, both);
    g.draw(both, 1.f);
    REQUIRE(both.NextMotionFrame() == 40);
    // Keep the timer from the earlier of the two independent tracks.
    const auto s = style(mixed);
    build(both, s);
    g.draw(both, 1.f, false, 1000);
    auto selected = list;
    selected.highlighted = 1;
    REQUIRE(both.BuildContent(g.dw.Get(), &selected, s, 600, false));
    g.draw(both, 1.f, false, 1005);
    REQUIRE(both.NextMotionFrame() == 34);
    g.draw(both, 1.f, false, 1035);
    REQUIRE(both.NextMotionFrame() == 5);
    g.draw(both, 1.f, false, 1310);
    REQUIRE(!both.NextMotionFrame());
  }
  std::ofstream(mixed / "focus.novafx", std::ios::app | std::ios::binary) << "!";
  {
    NovaRenderer background;
    build(background, style(mixed));
    REQUIRE(background.has_motion());
    g.draw(background, 1.f);
    REQUIRE(background.NextMotionFrame() == 40);
  }
  std::ofstream(mixed / "motion.novafx", std::ios::app | std::ios::binary) << "!";
  {
    NovaRenderer corrupted;
    build(corrupted, style(mixed));
    REQUIRE(corrupted.has_skin() && !corrupted.has_motion());
    g.draw(corrupted, 1.f);
    REQUIRE(!corrupted.NextMotionFrame());
  }
  REQUIRE(!GetModuleHandleW((dir / component.filename()).c_str()));
  nova_theme::component = dll;
  fs::remove_all(dir);
  std::cout << "PASS motion-only, mixed, reduced motion, idle, damaged and missing component\n";
}

void test_letter_font(Graphics& g, const fs::path& fixture, NovaUIContent tree) {
  auto s = style(fixture);
  REQUIRE(nova_ui_theme_set(s.theme.get(), "font/mono", "Consolas"));
  tree.letters = "wiwi";
  NovaRenderer host;
  auto measure = [&](const char* face) {
    REQUIRE(nova_ui_theme_set(s.theme.get(), "font/preedit_face", face));
    REQUIRE(host.BuildContent(g.dw.Get(), &tree, s, 600, false));
    std::vector<double> widths;
    NovaUIHit h{};
    for (int i = 0; host.GetHit(i, &h); ++i) {
      if (h.action != NOVA_ACTION_LETTER)
        continue;
      const auto& r = h.rect;
      REQUIRE(host.HitTest(r.x + r.width * .5, r.y + r.height * .5) == i);
      widths.push_back(r.width);
    }
    REQUIRE(widths.size() == 4);
    return std::make_pair(widths, g.draw(host, 1.5f));
  };
  const auto fallback = measure("");
  const auto custom = measure("Georgia");
  REQUIRE(fallback.first[0] == fallback.first[1]);
  REQUIRE(custom.first[0] > custom.first[1]);
  REQUIRE(custom.second != fallback.second);
  REQUIRE(measure("") == fallback);
  std::cout << "PASS independent preedit font, glyph hit tests and cache reset\n";
}

void run(const fs::path& dll, const fs::path& root, const fs::path& exported) {
  const auto base = style(root / "grid-lamp-base"),
             full = style(root / "grid-lamp-static");
  NovaUICandidate items[] = {{"1", "灯", ""}, {"2", "等", ""}};
  NovaUIContent list{};
  list.candidates = items;
  list.candidate_count = 2;
  list.preedit = "deng";
  list.sel_location = -1;
  NovaUIChoice alts[] = {{"等"}, {"登"}};
  NovaUIBlock block{};
  block.word.text = "灯";
  block.to = 4;
  block.focused = 1;
  block.alts = alts;
  block.alt_count = 2;
  NovaUIContent tree{};
  tree.blocks = &block;
  tree.block_count = 1;
  tree.letters = "deng";
  tree.cursor = 4;
  Graphics g;
  test_letter_font(g, root / "grid-lamp-base", tree);
  {
    NovaRenderer host;
    auto state = [&](const NovaRenderer::Style& s, bool expected,
                     unsigned count) {
      REQUIRE(host.BuildContent(g.dw.Get(), &list, s, 600, false));
      REQUIRE(host.has_skin() == expected);
      REQUIRE((GetModuleHandleW(dll.c_str()) != nullptr) == expected);
      REQUIRE(nova_theme::lookups == count);
    };
    state(base, false, 0);
    nova_theme::component = fs::current_path() / L"missing" / L"missing.dll";
    state(full, false, 1);
    // Simulate an installation. Cache misses are retried only after the
    // theme metadata poll returns a fresh theme object.
    nova_theme::component = dll;
    state(full, false, 1);
    const auto updated = style(root / "grid-lamp-static");
    state(updated, true, 2);
    // Exercise the actual Windows content-assembly entry point as well.
    weasel::Context ctx;
    ctx.nova.on = true;
    ctx.nova.input = L"deng";
    ctx.preedit.str = ctx.nova.input;
    ctx.cinfo.candies = {weasel::Text(L"灯"), weasel::Text(L"等")};
    for (bool upward : {false, true}) {
      REQUIRE(host.Build(g.dw.Get(), ctx, updated, 600, upward));
      REQUIRE(host.has_skin() && nova_theme::lookups == 2);
      host.FitMargins(5, 7, 50, 50, 1.25);
      REQUIRE(host.content_left() * 1.25 == 6 &&
              host.content_top() * 1.25 == 9);
      g.draw(host, 1.25f);
    }
    state(updated, true, 2);
    state(base, false, 2);
    state(full, true, 3);
    host.DisableSkin();
    state(full, false, 3);
    host.Reset();
    state(full, true, 4);
    host.Reset();
    nova_theme::component = fs::current_path() / L"Incompatible.dll";
    state(full, false, 5);
    REQUIRE(!GetModuleHandleW(L"Incompatible.dll"));
    state(full, false, 5);
    nova_theme::component = dll;
    if (!exported.empty()) {
      state(style(exported), true, 6);
      for (float scale : {1.f, 1.25f, 1.5f, 2.f})
        g.draw(host, scale, false);
      std::cout << "PASS Studio export\n";
    }
    std::cout
        << "PASS optional component, incompatible ABI, cache and unload\n";
    host.Reset();
    REQUIRE(!host.has_skin() && !GetModuleHandleW(dll.c_str()));
  }
  for (auto c : {&list, &tree})
    for (bool up : {false, true}) {
      NovaRenderer plain, image;
      REQUIRE(plain.BuildContent(g.dw.Get(), c, base, 600, up) &&
              !plain.has_skin());
      REQUIRE(image.BuildContent(g.dw.Get(), c, full, 600, up) &&
              image.has_skin());
      compare(plain, image);
      if (c == &tree) {
        NovaUIHit a{};
        double focus = -1, pin = -1;
        for (int i = 0; image.GetHit(i, &a); ++i) {
          if (a.action == NOVA_ACTION_FOCUS)
            focus = a.rect.y;
          if (a.action == NOVA_ACTION_PIN)
            pin = a.rect.y;
        }
        REQUIRE(focus >= 0 && pin >= 0 && (focus > pin) == up);
      }
      std::cout << (c == &tree ? "tree" : "list") << (up ? " up " : " down ")
                << plain.width() << 'x' << plain.height() << " -> "
                << image.width() << 'x' << image.height();
      std::vector<BYTE> fullPixels;
      for (float scale : {1.f, 1.25f, 1.5f, 2.f}) {
        g.draw(plain, scale);
        fullPixels = g.draw(image, scale);
      }
      const double right =
          image.skin_layout()->frame.right - image.content_width() + 5;
      if (c == &tree && !up) {
        const UINT stride = UINT(2 * image.width()) * 4;
        image.FitMargins(8, 8, right, 8);
        REQUIRE(image.content_left() == 8 && image.content_top() == 8);
        REQUIRE(image.width() == plain.width() + right + 8 &&
                image.height() == plain.height() + 16);
        compare(plain, image);
        // At 192 DPI the retained pixels should be identical, not stretched.
        const auto crop = g.draw(image, 2.f);
        const UINT row = UINT(2 * image.width()) * 4;
        REQUIRE(stride == row + 14 * 4);
        for (UINT y = 0; y < image.height() * 2; ++y)
          REQUIRE(memcmp(&fullPixels[y * stride], &crop[y * row], row) == 0);
      }
      image.FitMargins(2, 3, right, 4);
      REQUIRE(image.content_left() == 2 && image.content_top() == 3);
      REQUIRE(image.width() == plain.width() + right + 2 &&
              image.height() == plain.height() + 7);
      compare(plain, image);
      for (float scale : {1.f, 1.25f, 1.5f, 2.f})
        g.draw(image, scale);
      std::cout << " -> clipped " << image.width() << 'x' << image.height()
                << '\n';
    }
  for (std::string missing : {"frame.png", "lamp.png", "glow.png"}) {
    auto tmp =
        fs::current_path() /
        ("missing-" + std::to_string(GetCurrentProcessId()) + "-" + missing);
    REQUIRE(fs::create_directory(tmp));
    for (std::string name : {"theme.yaml", "skin.yaml", "manifest.yaml",
                             "frame.png", "lamp.png", "glow.png"})
      if (name != missing)
        fs::copy_file(full.theme_path.parent_path() / name, tmp / name);
    auto bad = style(tmp);
    NovaRenderer plain, fallback;
    REQUIRE(plain.BuildContent(g.dw.Get(), &list, base, 600, false));
    REQUIRE(fallback.BuildContent(g.dw.Get(), &list, bad, 600, false) &&
            !fallback.has_skin());
    compare(plain, fallback);
    g.draw(fallback, 1.f);
    for (std::string name : {"theme.yaml", "skin.yaml", "manifest.yaml",
                             "frame.png", "lamp.png", "glow.png"})
      if (name != missing)
        REQUIRE(fs::remove(tmp / name));
    REQUIRE(fs::remove(tmp));
  }
  test_async(g, dll, base, full, list);
  test_motion(g, dll, root, list);
  std::cout << "PASS " << g.draws << " D2D/WIC draws\n";
}

}  // namespace

int wmain(int argc, wchar_t** argv) {
  if (argc != 4)
    return 2;
  if (FAILED(CoInitializeEx(nullptr, COINIT_MULTITHREADED)))
    return 2;
  int status = 0;
  try {
    test_typing_chip();
    run(argv[1], argv[2], argv[3]);
  } catch (const std::exception& e) {
    std::cerr << "FAILED " << e.what() << '\n';
    status = 1;
  }
  CoUninitialize();
  return status;
}
