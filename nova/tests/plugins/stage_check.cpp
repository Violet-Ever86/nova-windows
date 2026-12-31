// Standalone, no installed plugins or Windows SDK required.
// c++ -std=c++17 -Iinclude -Inova-ui/include nova/tests/plugins/stage_check.cpp
#include "NovaPlugins.h"

#include <cassert>
#include <iostream>

namespace np = nova_plugins;

// Like check_skin, this fixture only inspects the dimensions in the PNG header.
static std::string Header(unsigned width = 32) {
  unsigned char bytes[24] = {137, 80, 78, 71, 13, 10, 26, 10,
                              0, 0, 0, 13, 73, 72, 68, 82};
  bytes[18] = static_cast<unsigned char>(width >> 8);
  bytes[19] = static_cast<unsigned char>(width);
  bytes[23] = 32;
  return std::string(reinterpret_cast<const char*>(bytes), sizeof(bytes));
}

static std::string Manifest(const np::Files& files) {
  std::string data = "id: test-stage\ntype: theme\nname: Test\nversion: 1.0.0\n"
                     "author: Test\nlicense: MIT\nfiles:\n";
  for (const auto& file : files)
    data += "  " + file.first + ": " + np::sha256(file.second) + "\n";
  return data;
}

static np::Plugin Inspect(const np::Files& files, std::string manifest = {}) {
  if (manifest.empty()) manifest = Manifest(files);
  np::Check check(files, manifest, nullptr, nullptr, nullptr);
  return np::make_plugin("test-stage", {}, false, check, {}, &files);
}

int main() {
  np::Files basic = {{"theme.yaml", "name: Test\n"}};
  auto plugin = Inspect(basic);
  assert(plugin.usable() && !plugin.has_motion && !plugin.has_static_skin);
  auto fonts = basic;
  fonts["theme.yaml"] += "font:\n  mono: Consolas\n  preedit_face: Georgia\n";
  assert(Inspect(fonts).usable());
  fonts["theme.yaml"] += "  preedit_typo: Georgia\n";
  assert(!Inspect(fonts).usable());
  const std::string skin = "version: 2\nframe: frame.png\nslice: [1,1,1,1]\n";
  const std::string decoration = "decorations:\n  - {image: layer-16.png, side: top}\n";
  np::Files still = basic;
  still["skin.yaml"] = skin + "frame_padding: [1,107,2,3]\n" + decoration;
  still["frame.png"] = Header();
  still["layer-16.png"] = Header();
  plugin = Inspect(still);
  assert(plugin.usable() && !plugin.has_motion && plugin.has_static_skin);

  const std::string stage = "NOVASTAGE 1\nheight 107\nimage 16 0 0 0 32 32\n";
  auto animated = still;
  animated["stage.novafx"] = stage;
  plugin = Inspect(animated);
  assert(plugin.usable() && plugin.has_motion && !plugin.has_focus_decoration);
  const auto manifest = Manifest(animated);
  assert(!Inspect(animated, Manifest(still)).usable());
  auto bad = animated;
  bad["stage.novafx"] += "pulse 10 20 4 200\n";
  assert(!Inspect(bad, manifest).usable());
  assert(Inspect(bad).usable());
  bad["stage.novafx"] = stage + "blink 8 0 0 0 1 1 100 50\n";
  assert(!Inspect(bad).usable());
  bad["stage.novafx"] = stage + "exec 1";
  assert(!Inspect(bad).usable());
  bad["stage.novafx"] = std::string(16385, 'x');
  assert(!Inspect(bad).usable());
  bad = animated;
  bad["skin.yaml"] = skin + "frame_padding: [107,106,107,107]\n" + decoration;
  assert(!Inspect(bad).usable());
  bad["skin.yaml"] = "version: 2\nframe_padding: [0,107,0,0]\n"
                     "chip_skin: {image: frame.png, slice: [1,1,1,1]}\n" + decoration;
  assert(!Inspect(bad).usable());
  bad.erase("stage.novafx");
  assert(Inspect(bad).usable());
  bad = animated;
  bad.erase("layer-16.png");
  assert(!Inspect(bad).usable());
  bad["layer-16.png"] = Header(2049);
  assert(!Inspect(bad).usable());
  bad = basic;
  bad["stage.novafx"] = "NOVASTAGE 1\nheight 1\npulse 1 1 3 50";
  assert(!Inspect(bad).usable());
  bad["skin.yaml"] = skin + "padding: [0,1,0,0]\n";
  bad["frame.png"] = Header();
  assert(Inspect(bad).usable());
  for (auto legacy : {basic, animated}) {
    legacy["motion.novafx"] = "opaque legacy data";
    assert(Inspect(legacy).usable() && Inspect(legacy).has_motion);
    legacy.erase("motion.novafx");
    legacy["focus.novafx"] = "opaque legacy data";
    plugin = Inspect(legacy);
    assert(plugin.usable() && plugin.has_motion && plugin.has_focus_decoration);
  }
  std::cout << "PASS NOVASTAGE plugin validation and motion classification\n";
}
