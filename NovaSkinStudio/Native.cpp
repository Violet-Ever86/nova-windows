// Preview is isolated. Only an explicit selection changes the current theme.
#include <NovaPlugins.h>
#include <NovaTheme.h>
#include "NovaRenderer.h"
#include "NovaSkin.h"
#include <wincodec.h>
#include <cmath>

namespace np = nova_plugins;
using Microsoft::WRL::ComPtr;
using Field = void (*)(const char*, const char*);
using RectSink = void (*)(int, float, float, float, float);
using ImageSink = void (*)(int, int, const BYTE*);

namespace {
struct Examples {
  std::unique_ptr<NovaUITree, decltype(&nova_ui_tree_free)> tree{
      nova_ui_tree_parse("0\t0\t4\twomf\t我们\n0c\t4\t8\tmktm\t明天\n"
                         "0u\t8\t10\tqu\t去\n1\t10\t14\tgsyr\t公园\n"
                         "0f\t14\t18\tsjbu\t散步\x1f" "71\t散布\x1f" "20\t三步\n"),
      nova_ui_tree_free};
  NovaUICandidate list[5] = {{"1", "星语", ""}, {"2", "星雨", ""},
                             {"3", "星宇", ""}, {"4", "星域", ""}, {"5", "星", ""}};
  NovaUIContent content{};
  explicit Examples(int mode) {
    content.sel_location = -1;
    content.preedit = content.letters = "";
    if (mode == 0) {
      content.letters = "x";
      content.cursor = 1;
    } else if (mode == 1) {
      content.preedit = "xingyu";
      content.candidates = list;
      content.candidate_count = 5;
    } else {
      content.letters = "womfmktmqugsyrsjbu";
      content.cursor = 18;
      content.blocks = nova_ui_tree_blocks(tree.get(), &content.block_count);
    }
  }
};

struct PreviewSession {
  Examples example;
  weasel::NovaRenderer r;
  ComPtr<IDWriteFactory> dw;
  ComPtr<IWICBitmap> bitmap;
  ComPtr<ID2D1RenderTarget> rt;
  std::vector<BYTE> pixels;
  int w = 0, h = 0, mode;
  float scale;

  PreviewSession(int mode, float scale) : example(mode), mode(mode), scale(scale) {}

  bool Init(weasel::NovaRenderer::Style& style, int width, RectSink rect) {
    style.linear = mode == 1;
    ComPtr<IWICImagingFactory> wic;
    ComPtr<ID2D1Factory> factory;
    if (FAILED(DWriteCreateFactory(DWRITE_FACTORY_TYPE_SHARED, __uuidof(IDWriteFactory),
                                   reinterpret_cast<IUnknown**>(dw.GetAddressOf()))) ||
        FAILED(CoCreateInstance(CLSID_WICImagingFactory, nullptr, CLSCTX_INPROC_SERVER,
                                IID_PPV_ARGS(&wic))) ||
        FAILED(D2D1CreateFactory(D2D1_FACTORY_TYPE_SINGLE_THREADED, factory.GetAddressOf())))
      return false;
    if (!r.BuildContent(dw.Get(), &example.content, style, width, mode == 3) ||
        !r.motion_valid() || scale < 1 || scale > 2)
      return false;
    w = int(std::ceil(r.width() * scale));
    h = int(std::ceil(r.height() * scale));
    if (w <= 0 || h <= 0 || w > 8192 || h > 8192 || w * h > 16777216)
      return false;
    if (FAILED(wic->CreateBitmap(w, h, GUID_WICPixelFormat32bppPBGRA,
                                 WICBitmapCacheOnLoad, &bitmap)) ||
        FAILED(factory->CreateWicBitmapRenderTarget(
            bitmap.Get(), D2D1::RenderTargetProperties(), &rt)))
      return false;
    pixels.resize(w * h * 4);
    const float x = float(r.content_left()), y = float(r.content_top());
    const auto& frame = r.skin_layout()->frame;
    rect(-2, x + frame.left, y + frame.top, frame.right - frame.left, frame.bottom - frame.top);
    rect(-1, x, y, float(r.content_width()), float(r.content_height()));
    for (const auto& layer : r.skin_layout()->layers) {
      const auto& d = layer.dest;
      if (layer.decoration >= 0)
        rect(layer.decoration, x + d.left, y + d.top, d.right - d.left, d.bottom - d.top);
    }
    return true;
  }

  bool Draw(ULONGLONG ms, ImageSink image) {
    rt->BeginDraw();
    rt->Clear(D2D1::ColorF(0u, 0.f));
    r.Paint(rt.Get(), scale, mode == 1 ? 1 : -1, ms);
    if (FAILED(rt->EndDraw()) ||
        FAILED(bitmap->CopyPixels(nullptr, w * 4, UINT(pixels.size()), pixels.data())))
      return false;
    image(w, h, pixels.data());
    return true;
  }
};
}  // namespace

extern "C" __declspec(dllexport) int __stdcall StudioSelectTheme(
    const wchar_t* id, const wchar_t* path) noexcept {
  try {
    if (!id || !path)
      return 0;
    const std::wstring key(id);
    if (key == nova_theme::kAuto)
      return !*path && nova_theme::apply_selection(key);
    return nova_theme::studio_id(key) && nova_theme::apply_selection(key, path);
  } catch (...) {
    return 0;
  }
}

extern "C" __declspec(dllexport) int StudioFrame(PreviewSession* session,
    ULONGLONG ms, ImageSink image) noexcept {
  try {
    if (session && session->Draw(ms, image)) return int(session->r.NextFrame(ms));
  } catch (...) {}
  return -1;
}

extern "C" __declspec(dllexport) void StudioClosePreview(PreviewSession* session) noexcept {
  delete session;
}

// Synchronous callbacks borrow buffers only for the duration of each call.
// mode -1 reads an existing package, -2 validates a newly sealed one.
extern "C" __declspec(dllexport) int StudioOpenPreview(
    const wchar_t* folder, int mode, int width, float scale, Field field,
    RectSink rect, ImageSink image, PreviewSession** handle) noexcept {
  auto fail = [&](const std::string& msg) {
    field("error", msg.c_str());
    return 0;
  };
  try {
    namespace fs = std::filesystem;
    const fs::path dir(folder);
    const auto data = np::read_folder(dir);
    if (!data.errors.empty() || !data.manifest || !data.files.count("skin.yaml") ||
        !data.files.count("theme.yaml"))
      return fail("请选择带 skin.yaml、theme.yaml 和清单的原生图片皮肤。");
    const np::Check check(data.files, *data.manifest, nullptr, nullptr, nullptr, "1.0.6");
    if (!check.errors.empty())
      return fail(check.errors.front());
    if (check.manifest.str("type") != "theme" || check.manifest.has("settings"))
      return fail("只支持无额外设置的图片主题。");
    weasel::NovaRenderer::Style style;
    style.theme_path = dir / L"theme.yaml";
    style.theme.reset(nova_ui_theme_parse(data.files.at("theme.yaml").c_str()),
                      nova_ui_theme_free);
    if (!style.theme)
      return fail("主题解析失败。");
    const auto problems = nova_ui_theme_problems(style.theme.get());
    if (problems && *problems)
      return fail(problems);
    *handle = nullptr;
    if (mode >= 0) {
      auto session = std::make_unique<PreviewSession>(mode, scale);
      if (!session->Init(style, width, rect) || !session->Draw(0, image))
        return fail("原生预览失败，请检查切片、装饰尺寸或图像预算。");
      int delay = int(session->r.NextFrame(0));
      if (delay) *handle = session.release();
      return 1 + delay;
    }
    auto skinData = weasel::skin::Skin::Load(style.theme_path);
    if (skinData && !skinData->motion_valid())
      return fail("动效数据无效或图集总量超过 12 Mi 像素，请缩小 GIF 或减少帧数。");
    if (!skinData)
      return fail("原生皮肤校验失败，请检查图片、切片和装饰参数。");
    if (mode == -2)
      return 1;
    for (const auto& [k, v] : check.manifest.scalars)
      field(("meta/" + k).c_str(), v.c_str());
    int count = 0;
    auto fields = nova_ui_theme_fields(&count);
    for (int i = 0; i < count; ++i) {
      const auto key = fields[i].key;
      field(("theme/" + std::string(key)).c_str(), nova_ui_theme_get(style.theme.get(), key));
    }
    std::vector<std::string> errors;
    auto skin = np::parse_manifest(data.files.at("skin.yaml"), &errors);
    for (const auto& [k, v] : skin.scalars)
      field(k.c_str(), v.c_str());
    for (const auto& [k, items] : skin.lists) {
      for (size_t i = 0; i < items.size(); ++i) {
        auto key = k + "/" + std::to_string(i);
        if (k == "decorations") {
          const auto map = np::detail::inline_map(items[i]);
          if (!map)
            return fail("装饰格式错误。");
          for (auto& [name, value] : *map)
            field((key + "/" + name).c_str(), value.c_str());
        } else {
          field(key.c_str(), items[i].c_str());
        }
      }
    }
    return 1;
  } catch (...) {
    return fail("无法读取皮肤数据。");
  }
}
