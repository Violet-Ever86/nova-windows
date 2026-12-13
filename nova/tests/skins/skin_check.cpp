// Offline integration test: no IME registration or user profile writes.
#include <NovaPlugins.h>
#include <NovaStudioPolicy.h>
#include "NovaRenderer.h"
#include "NovaSkin.h"
#include <cassert>
#include <iostream>
#include <wincodec.h>

using weasel::NovaRenderer;
using weasel::skin::Skin;
using Microsoft::WRL::ComPtr;
namespace fs = std::filesystem;

// One solid 9x9 RGB tile, shared by the frame and all decorations.
const unsigned char png[] = {
    137,80,78,71,13,10,26,10,0,0,0,13,73,72,68,82,0,0,0,9,0,0,0,9,8,2,0,0,0,
    111,243,145,71,0,0,0,21,73,68,65,84,120,156,99,124,117,242,50,3,14,192,
    132,75,98,152,200,1,0,128,233,2,152,199,251,141,14,0,0,0,0,73,69,78,68,
    174,66,96,130};
const std::string tile(reinterpret_cast<const char*>(png), sizeof png);
const std::string config =
    "version: 1\nlayout: layered\nframe: tile.png\nslice: [3, 3, 3, 3]\n"
    "decorations:\n"
    "  - {image: tile.png, side: left, mode: start, x: -8, y: -6}\n"
    "  - {image: tile.png, side: right, x: 7}\n"
    "  - {image: tile.png, side: top, mode: center}\n"
    "  - {image: tile.png, side: bottom, mode: repeat, spacing: 30}\n";

void fixture(const fs::path& dir, const std::string& spec,
             const std::string& image = tile) {
  std::ofstream(dir / "skin.yaml", std::ios::binary) << spec;
  std::ofstream(dir / "tile.png", std::ios::binary) << image;
  std::ofstream(dir / "theme.yaml") << "name: Test\n";
  std::ofstream(dir / "manifest.yaml") << "type: theme\nfiles:\n  skin.yaml: "
      << nova_plugins::sha256(spec) << "\n  tile.png: "
      << nova_plugins::sha256(image) << "\n";
}

void check_studio_dependencies() {
  using namespace nova_studio;
  Plugin studio, importer;
  studio.id = "nova-skin-studio";
  studio.type = "studio";
  studio.version = "1.1.0";
  importer.id = "ssf-static";
  importer.name = "SSF";
  importer.type = "importer";
  importer.min_studio = "1.1.0";
  importer.version = "1.0.0";
  const Enabled on = [](const Plugin&) { return true; };
  const Enabled off = [](const Plugin&) { return false; };
  nova_plugins::Manifest host, tool;
  host.scalars = {{"id", studio.id}, {"type", studio.type}, {"version", studio.version}};
  tool.scalars = {{"id", importer.id}, {"type", importer.type}, {"version", "1.1.0"},
                  {"min_studio", importer.min_studio}};
  assert(check_install(host, {}, off).empty());
  assert(requirement({}, importer.min_studio, on) == Action::Install);
  assert(!check_install(tool, {}, on).empty());
  assert(requirement({studio}, importer.min_studio, off) == Action::Enable);
  assert(!blocker(importer, {studio}, true, false, off).empty());
  assert(!check_install(tool, {studio}, off).empty());
  Plugin older = studio;
  older.version = "1.0.9";
  assert(requirement({older}, importer.min_studio, on) == Action::Update);
  assert(!check_install(tool, {older, importer}, on).empty());
  assert(requirement({studio}, importer.min_studio, on) == Action::Ready);
  assert(compatible("1.10", "1.9.0") && compatible("1.1", "1.1.0"));
  assert(check_install(tool, {studio}, on).empty());
  assert(check_install(tool, {studio, importer}, on).empty());
  assert(blocker(importer, {studio}, true, false, on).empty());
  assert(!blocker(studio, {studio, importer}, false, false, on).empty());
  assert(blocker(studio, {studio, importer}, false, false, off).empty());
  assert(!blocker(studio, {studio, importer}, false, true, off).empty());
  assert(blocker(studio, {studio}, false, true, off).empty());
  host.scalars["version"] = older.version;
  assert(!check_install(host, {studio, importer}, off).empty());
  host.scalars["type"] = "theme";
  assert(!check_install(host, {studio}, on).empty());
  studio.problems.push_back("invalid");
  assert(requirement({studio}, importer.min_studio, on) == Action::Install);
}

void check_market_profiles(const fs::path& dir) {
  namespace np = nova_plugins;
  auto manifest_for = [](const std::string& type, const std::string& id,
                         const std::string& profile, const std::string& dependency) {
    return "id: " + id + "\ntype: " + type +
        "\nname: Test\nversion: 1.0.0\napi_version: 1\nauthor: Test\nlicense: GPL-3.0\n" +
        dependency + "files:\n  " + type + ".yaml: " + np::sha256(profile) + "\n";
  };
  auto valid = [&](std::string type, std::string id, std::string profile,
                   std::string dependency = "") {
    const auto manifest = manifest_for(type, id, profile, dependency);
    const np::Files files = {{type + ".yaml", profile}};
    const np::Check check(files, manifest, nullptr, nullptr, nullptr);
    return check.errors.empty();
  };
  const std::string studio =
      "title: Test\nfont: A\nmono: B\nlayout: layered\nframe_fill: \"#FFFFFF\"\n"
      "frame_line: \"#EEEEEE\"\nspark: \"#FFAABB\"\nfocus: \"#AAAAAA\"\n"
      "text: \"#000000\"\npinyin: \"#FFFFFF\"\ndivider: \"#FFFFFF\"\n";
  const std::string importer =
      "suffix: abc\nconfig: skin.ini\norder: RGB\nframe: View/image\n"
      "horizontal: View/x\nvertical: View/y\n";
  const std::string dep = "requires: nova-skin-studio\nmin_studio: 1.0.0\n";
  assert(valid("studio", "nova-skin-studio", studio));
  assert(!valid("studio", "other", studio));
  assert(!valid("studio", "nova-skin-studio", studio + "command: tool\n"));
  assert(valid("importer", "test-format", importer, dep));
  const std::string h1 = "suffix: ssf\nconfig: skin.ini\norder: RGB\nframe: Scheme_H1/pic\n"
      "horizontal: Scheme_H1/layout_horizontal\nvertical: Scheme_H1/layout_vertical\n"
      "candidate_margins: Scheme_H1/zhongwen_marge\nanchor: Scheme_H1/anchor\n";
  assert(valid("importer", "test-format", h1 + "custom_count: Scheme_H1/custom_cnt\n", dep));
  assert(!valid("importer", "test-format", h1 + "custom_count: StatusBar/custom_cnt\n", dep));
  assert(!valid("importer", "test-format", importer + "custom_count: Scheme_H1/custom_cnt\n", dep));
  assert(!valid("importer", "test-format", importer));
  assert(!valid("importer", "test-format", importer + "script: bad\n", dep));

  // Hit the disk cache before there is any in-process entry for these paths.
  auto cached = [&](std::string type, std::string id, std::string profile,
                    std::string dependency = "") {
    const auto root = dir / id;
    fs::create_directories(root);
    np::write_file(root / (type + ".yaml"), profile);
    np::write_file(root / "manifest.yaml", manifest_for(type, id, profile, dependency));
    const auto stamp = np::folder_stamp(root);
    assert(!stamp.empty());
    std::map<std::string, std::string> disk = {{"u:" + root.u8string(), np::sha256(stamp)}};
    auto plugin = np::load_plugin(root, false, &disk);
    assert(plugin && plugin->usable());
    return *plugin;
  };
  const auto editor = cached("studio", "nova-skin-studio", studio);
  assert(editor.tool_profile.at("layout") == "layered");
  const auto tool = cached("importer", "test-format", importer, dep);
  assert(tool.min_studio == "1.0.0" && tool.tool_profile.at("suffix") == "abc");
}

void check(const fs::path& dir) {
  check_market_profiles(dir);
  const auto entry = dir / "theme.yaml";
  assert(!Skin::Load(entry));
  fixture(dir, config, "not a PNG");
  assert(!Skin::Load(entry));
  fixture(dir, config + "  - {image: ../tile.png, side: left}\n");
  assert(!Skin::Load(entry));
  fixture(dir, config + "  - {image: tile.png, side: top, spacing: 0}\n");
  assert(!Skin::Load(entry));
  fixture(dir, "version: 1\nframe: tile.png\nslice: [6, 0, 3, 0]\n");
  assert(!Skin::Load(entry));
  fixture(dir, config);
  std::ofstream(dir / "skin.yaml", std::ios::app) << "# stale hash\n";
  assert(!Skin::Load(entry));
  fixture(dir, config);
  // A missing optional track must leave the v1 poster usable in the IME.
  std::ofstream(dir / "manifest.yaml", std::ios::app)
      << "  tile.png.motion.txt: " << nova_plugins::sha256("NOVA1 0 2 100 200") << "\n";
  auto fallback = Skin::Load(entry);
  assert(fallback && !fallback->motion_valid() && fallback->NextFrame(0) == 0);
  fixture(dir, config);
  auto skin = Skin::Load(entry);
  assert(skin);
  NovaUILayoutView v{};
  v.width = 100;
  v.height = 60;
  auto a = skin->Arrange(v, 10, 8, false);
  v.width += 30;
  auto b = skin->Arrange(v, 10, 8, false);
  assert(a.layers.size() == 16 && b.layers.size() == 17);
  assert(a.extra.left == 8 && a.extra.top == 6 && a.extra.right == 7);
  assert(a.layers[9].dest.left == b.layers[9].dest.left);
  assert(a.layers[10].dest.left + 30 == b.layers[10].dest.left);
  assert(a.layers[11].dest.left + 15 == b.layers[11].dest.left);
  for (size_t i = 12; i < a.layers.size(); ++i)
    assert(a.layers[i].dest.left == b.layers[i].dest.left);
  v.width = v.height = 4;
  const auto narrow = skin->Arrange(v, 1, 1, false);
  for (const auto& l : narrow.layers)
    assert(l.dest.left < l.dest.right && l.dest.top < l.dest.bottom);

  // A deeper or wider column of alternatives cannot drag the main frame.
  NovaUIHit hits[] = {{{10, 45, 70, 30}, NOVA_ACTION_FOCUS, 0},
                      {{20, 88, 110, 30}, NOVA_ACTION_PIN, 1}};
  v.hits = hits;
  v.hit_count = 2;
  v.width = 150;
  v.height = 128;
  auto down = skin->Arrange(v, 10, 8, false);
  v.height += 60;
  v.width += 60;
  auto deep = skin->Arrange(v, 10, 8, false);
  assert(down.layers[8].dest.bottom == deep.layers[8].dest.bottom);
  assert(down.layers[8].dest.right == deep.layers[8].dest.right);
  hits[0].rect.y = 110;
  hits[1].rect.y = 65;
  auto up = skin->Arrange(v, 10, 8, true);
  assert(up.layers[0].dest.top == 100 && up.layers[8].dest.bottom == 188);

  // Adjust the finished main frame without changing the content or the alternatives.
  auto height = [&](int value) {
    fixture(dir, "padding: [4, 10, 6, 6]\nframe_height: " + std::to_string(value) + "\n" + config);
    return Skin::Load(entry);
  };
  assert(!height(-1) && !height(2049));
  auto automatic = height(0)->Arrange(v, 10, 8, true);
  auto taller = height(124)->Arrange(v, 10, 8, true);
  auto shorter = height(94)->Arrange(v, 10, 8, true);
  auto tight = height(12)->Arrange(v, 10, 8, true);
  assert(automatic.frame.top == 90 && automatic.frame.bottom == 194);
  assert(taller.frame.top == 80 && taller.frame.bottom == 204);
  assert(shorter.frame.top == 95 && shorter.frame.bottom == 189);
  assert(tight.frame.top == 100 && tight.frame.bottom == 188);
  assert(taller.frame.right == shorter.frame.right && taller.divider_y == shorter.divider_y);
  assert(taller.layers[9].dest.top == automatic.layers[9].dest.top - 10);
  assert(taller.layers[10].dest.top == automatic.layers[10].dest.top);
  fixture(dir, config);

  ComPtr<IDWriteFactory> dw;
  assert(SUCCEEDED(DWriteCreateFactory(DWRITE_FACTORY_TYPE_SHARED,
      __uuidof(IDWriteFactory), reinterpret_cast<IUnknown**>(dw.GetAddressOf()))));
  NovaRenderer renderer;
  NovaRenderer::Style style;
  style.theme.reset(nova_ui_theme_new(), nova_ui_theme_free);
  NovaUICandidate candidates[] = {{"1","但是",""}, {"2","都是",""}};
  NovaUIContent list{};
  list.candidates = candidates;
  list.candidate_count = 2;
  list.preedit = "ds";
  list.sel_location = -1;
  auto build = [&] { assert(renderer.BuildContent(dw.Get(), &list, style, 600, false)); };
  build();
  assert(!renderer.has_skin());
  const double w = renderer.width(), h = renderer.height();
  NovaUIHit hit{};
  assert(renderer.GetHit(1, &hit));
  const double x = hit.rect.x + 1, y = hit.rect.y + 1;
  assert(renderer.HitTest(x, y) == 1);
  style.theme_path = entry;
  build();
  assert(renderer.has_skin() && renderer.width() == w + 15);
  assert(renderer.HitTest(0, 0) == -1 && renderer.HitTest(x + 8, y + 6) == 1);
  renderer.FitMargins(1, 2, 3, 4);
  assert(renderer.width() == w + 4 && renderer.height() == h + 2);
  assert(renderer.HitTest(x + 1, y + 2) == 1);

  ComPtr<IWICImagingFactory> wic;
  ComPtr<ID2D1Factory> factory;
  assert(SUCCEEDED(CoCreateInstance(CLSID_WICImagingFactory, nullptr,
      CLSCTX_INPROC_SERVER, IID_PPV_ARGS(&wic))));
  assert(SUCCEEDED(D2D1CreateFactory(D2D1_FACTORY_TYPE_SINGLE_THREADED,
                                     factory.GetAddressOf())));
  for (float scale : {1.f, 1.25f, 1.5f, 2.f}) {
    ComPtr<IWICBitmap> bitmap;
    ComPtr<ID2D1RenderTarget> target;
    assert(SUCCEEDED(wic->CreateBitmap(1024, 512, GUID_WICPixelFormat32bppPBGRA,
                                       WICBitmapCacheOnLoad, &bitmap)));
    assert(SUCCEEDED(factory->CreateWicBitmapRenderTarget(
        bitmap.Get(), D2D1::RenderTargetProperties(), &target)));
    target->BeginDraw();
    renderer.Paint(target.Get(), scale, 1);
    assert(SUCCEEDED(target->EndDraw()));
  }

  NovaUIContent single{};
  single.letters = "w";
  single.cursor = 1;
  assert(renderer.BuildContent(dw.Get(), &single, style, 300, false));
  assert(renderer.GetHit(0, &hit) && hit.action == NOVA_ACTION_CURSOR);
  assert(renderer.HitTest(hit.rect.x + renderer.content_left() + 1,
                          hit.rect.y + renderer.content_top() + 1) == 0);

  style.linear = true;
  assert(renderer.BuildContent(dw.Get(), &list, style, 600, false));
  const double one_row = renderer.content_height();
  assert(renderer.BuildContent(dw.Get(), &list, style, 80, false));
  assert(renderer.content_height() > one_row);
  assert(renderer.GetHit(1, &hit) && hit.action == NOVA_ACTION_SELECT);
  assert(renderer.HitTest(hit.rect.x + renderer.content_left() + 1,
                          hit.rect.y + renderer.content_top() + 1) == 1);
  style.linear = false;

  // The cached image survives file changes until the theme is reloaded.
  fs::remove(dir / "tile.png");
  build();
  assert(renderer.has_skin());
  style.theme.reset(nova_ui_theme_new(), nova_ui_theme_free);
  build();
  assert(!renderer.has_skin() && renderer.width() == w && renderer.height() == h);
  assert(renderer.HitTest(x, y) == 1);
}

int main() {
  check_studio_dependencies();
  assert(SUCCEEDED(CoInitializeEx(nullptr, COINIT_MULTITHREADED)));
  const auto dir = fs::temp_directory_path() /
                   ("nova-skin-test-" + std::to_string(GetCurrentProcessId()));
  if (!fs::create_directory(dir))
    return 1;
  check(dir);
  fs::remove_all(dir);
  CoUninitialize();
  std::cout << "Nova skin tests passed\n";
}
