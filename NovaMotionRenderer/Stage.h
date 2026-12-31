#pragma once
// v2-pre. Data-only scene playback for the optional motion component.
// Positions are logical pixels relative to the top inset of the static frame.
#include "Api.h"
#include "SharedAssets.h"
#include "Lifecycle.h"
#include "NoteGlyph.h"
#include "../NovaSkinRenderer/Bitmap.h"
#include <NovaPlugins.h>
#include <nova_stage.h>
#include <nova_skin.h>
#include <algorithm>
#include <array>
#include <cmath>
#include <cstring>
#include <memory>
#include <type_traits>
#include <vector>

namespace nova_motion::stage {
namespace np = nova_plugins;
using Microsoft::WRL::ComPtr;
using Tick = ULONGLONG;
using D2D1::ColorF;
using D2D1::Point2F;
using D2D1::RectF;
using Params = std::vector<int>;
constexpr float tau = 6.28318530718f;
inline float Clamp(float x) {
  return (std::clamp)(x, 0.f, 1.f);
}
inline float Ease(float x) {
  x = Clamp(x);
  return x * x * (3.f - 2.f * x);
}
inline float Age(Tick now, Tick t) {
  return now >= t ? float(now - t) * .001f : 0.f;
}

using Registry = std::array<Registration, nova_stage::kMaxOps>;

// Only displayed state crosses a pause. A particle's birth time is in
// visible milliseconds, unrelated to an input timestamp or session number.
struct EnvironmentState {
  static constexpr unsigned capacity = 256;
  // A private layout marker allows a future renderer to reject older state.
  unsigned version = 1;
  unsigned cursor = 0;
  Tick elapsed = 0;
  unsigned seed = 0;
  unsigned reserved = 0;
  std::array<unsigned, capacity> seeds{};
  std::array<Tick, capacity> births{};
  std::array<float, nova_stage::kMaxOps> light{};

  void Emit(unsigned budget, unsigned delta, Tick age) {
    // Snapshots can be coalesced. Date births to the visible input time so
    // a delayed repaint cannot replay an already expired group.
    if (age >= 8000) return;
    const Tick birth = elapsed - (std::min)(elapsed, age);
    for (unsigned j = 0; j < (std::min)(delta, budget); ++j) {
      const unsigned oldest = (cursor + capacity - budget) % capacity;
      if (seeds[oldest] && (birth < births[oldest] || birth - births[oldest] < 1000))
        break;
      // Fixed storage covers the maximum 32 per second for 8 visible seconds.
      births[cursor] = birth;
      seeds[cursor] = (seed + 673u * (cursor + 1) + unsigned(birth)) | 1u;
      cursor = (cursor + 1) % capacity;
    }
  }
};

// Once-only thresholds and bounded, sliding-window emission. Absolute input
// sequences survive skipped frames, coalesced layout snapshots and repeats.
struct Timeline {
  Tick session = 0, last = 0;
  unsigned count = 0;
  // Recent key times keep overlapping gathers independent. Older notes
  // are already settled. Coalesced snapshots share one arrival time.
  std::array<Tick, 16> key_times{};
  std::array<Tick, nova_stage::kMaxOps> marks{};
  std::array<NotePlan, nova_stage::kMaxOps> plans{};
  unsigned Seed() const { return unsigned(session ^ (session >> 32)); }
  void Update(const nova_stage::Spec& spec, const Registry& registry,
              const Input& input, Tick now, float width, EnvironmentState& environment) {
    if (session != input.session) {
      *this = {};
      session = input.session;
      for (size_t i = 0; i < spec.ops.size(); ++i) {
        const auto& op = spec.ops[i];
        const auto& a = op.args;
        if (registry[i].effect == Effect::Wave && registry[i].Uses(Session)) {
          const unsigned seed = Seed() * 541u + unsigned(input.first_ms) * 31u + unsigned(i);
          plans[i].Build(a[5], width - a[0] - a[1], float(a[6]), seed);
        }
      }
    }
    if (input.sequence <= count)
      return;
    last = input.last_ms;
    for (unsigned j = 0; j < key_times.size() && j < input.sequence - count; ++j)
      key_times[(input.sequence - j) % key_times.size()] = last;
    for (size_t i = 0; i < spec.ops.size(); i++) {
      if (!registry[i].Uses(Session)) continue;
      const auto& op = spec.ops[i];
      const auto& a = op.args;
      if (registry[i].effect == Effect::Gather && count < unsigned(a[6]) &&
          input.sequence >= unsigned(a[6]))
        marks[i] = last;
      if (registry[i].effect == Effect::Emit)
        environment.Emit(unsigned(a[5] - a[3]), input.sequence - count, now >= last ? now - last : 0);
    }
    count = input.sequence;
  }
};

struct PaintTools {
  ID2D1RenderTarget* t;
  ID2D1SolidColorBrush* b;
  ID2D1Bitmap* flare;
  void color(UINT c, float a) { b->SetColor(ColorF(c, Clamp(a))); }
  void line(float x, float y, float xx, float yy, float sw, UINT c, float a) {
    color(c, a);
    t->DrawLine(Point2F(x, y), Point2F(xx, yy), b, sw);
  }
  void box(float x, float y, float w, float h, UINT c, float a) {
    color(c, a);
    t->FillRectangle(RectF(x, y, x + w, y + h), b);
  }
  void glow(float x, float y, float w, float h, int tone, float a) {
    const float x0 = 64.f * tone;
    t->DrawBitmap(flare, RectF(x - w, y - h, x + w, y + h), Clamp(a),
                  D2D1_BITMAP_INTERPOLATION_MODE_LINEAR,
                  RectF(x0, 0, x0 + 64, 64));
  }
  void sparkle(float x, float y, float r, UINT c, float a) {
    line(x - r, y, x + r, y, .55f, c, a);
    line(x, y - 1.36f * r, x, y + 1.36f * r, .6f, c, a);
    box(x - .38f, y - .38f, .76f, .76f, 0xfffdea, a);
  }
};

// Each input leaves its own short-lived footprint. A repaint, a selection
// change or a wrap must not pick up and move a previously emitted wave.
struct WakeTrack {
  struct Mark {
    Tick at;
    unsigned seed;
    float x, y, width;
  };
  std::array<Mark, 4> marks{};
  Tick session = 0;
  unsigned count = 0;

  void Update(const Input& input, const NovaUIRect* chip) {
    if (!input.session || input.session != session) {
      *this = {};
      session = input.session;
    }
    if (!session || input.sequence <= count)
      return;
    count = input.sequence;
    if (!chip || !(chip->width > 0 && chip->height > 0))
      return;
    // A snapshot can represent more than one key. Only the newest one has
    // a known rectangle. Do not replay missed events on the same word.
    for (size_t i = marks.size() - 1; i > 0; --i)
      marks[i] = marks[i - 1];
    marks[0] = {input.last_ms, count, float(chip->x + chip->width * .5),
                float(chip->y + chip->height), float(chip->width)};
  }

  static void Draw(PaintTools p, const Mark& m, const Params& a, float t,
                   float gain) {
    const float x = m.x + a[0], y = m.y + a[1];
    const float rx = m.width * (.005f * a[2]), ry = a[3] * .5f;
    const float energy = gain * (1 - Ease(t));
    const float spread = 1 - (1 - t) * (1 - t);
    p.glow(x, y, rx * (.65f + .5f * spread), ry * 2.1f, 3, .8f * energy);
    p.glow(x, y, rx * .68f, ry * 1.05f, 4, .65f * energy);
    // Broken, foreshortened crests, fading independently on the two shores.
    for (int wave = 0; wave < 2; ++wave) {
      const float phase = t - .18f * wave;
      if (phase < 0) continue;
      const float r = .14f + .86f * (1 - powf(1 - phase, 2.6f));
      const float alpha = energy * (wave ? .68f : .98f);
      for (int i = 0; i < 48; ++i) {
        const float b = tau * i / 48, end = b + tau / 48;
        const float value = Clamp(.68f + .42f * sinf(5 * b + m.seed + 4 * t));
        const float cx = x + rx * r * cosf(b), cy = y + ry * r * sinf(b);
        p.line(cx, cy, x + rx * r * cosf(end), y + ry * r * sinf(end),
               .8f - .35f * t, a[6 + ((i / 24) ^ wave)], alpha * value);
      }
    }
    for (int i = 0; i < a[5]; ++i) {
      const unsigned k = 137 * m.seed + 19 * i;
      const float angle = tau * Rand(k), radius = (.2f + spread) * (.55f + Rand(k + 1) * .47f);
      const float px = x + rx * radius * cosf(angle);
      const float py = y + ry * (radius * sinf(angle) -
                  4 * t * (1 - t) * Rand(k + 2) * 1.52f);
      const float light = energy * (.6f + .4f * cosf(t * 17 + angle));
      const float size = .43f + 1.1f * Rand(k + 3);
      p.glow(px, py, size * 3.6f, size * 2.3f, 3 + i % 2, light);
      p.sparkle(px, py, size, a[6 + i % 2], light);
    }
  }
};

class Scene {
  static constexpr unsigned N = NOVA_SKIN_MAX_DECORATIONS;
  nova_stage::Spec spec;
  Registry registry{};
  EnvironmentState environment{};
  std::array<float, nova_stage::kMaxOps> fading{};
  Tick resumed_at = 0, offset = 0;
  bool managed = false, playing = false;
  Timeline time;
  const Params* wake = nullptr;
  WakeTrack trail;
  float gap_top = 0, gap_bottom = 0;
  bool has_row_meter = false;
  std::array<nova_bitmap::Image, N> images{};
  std::array<ComPtr<ID2D1Bitmap>, N + 1> maps;
  ComPtr<ID2D1LinearGradientBrush> gradient;
  ComPtr<ID2D1Bitmap> halo;
  std::array<NoteGlyph, NotePlan::Count> notes;
  ComPtr<ID2D1RenderTarget> cached;
  struct Point {
    float x, y;
    UINT tint;
  };
  std::array<std::vector<Point>, nova_stage::kMaxOps> scatter;

  void Sample(size_t index, const Params& a) {
    const auto& im = images[a[0] - 1];
    auto& points = scatter[index];
    const unsigned total = unsigned(a[8]);
    points.reserve(total);
    for (unsigned j = 0; j < total * 24 && points.size() < total; j++) {
      float u = Rand(j * 2 + 731), v = Rand(j * 2 + 732);
      unsigned x = unsigned(im.width * u), y = unsigned(im.height * v);
      const auto* p = im.data() + 4 * (y * im.width + x);
      if (p[3] < 96)
        continue;
      UINT tint = 0;
      for (int k = 0; k < 3; k++)
        tint |= UINT(96 + 159 * p[k] / p[3]) << (8 * k);
      points.push_back({u, v, tint});
    }
  }
  using Hashes = std::map<std::string, std::string>;
  bool Read(IWICImagingFactory* factory,
            const std::filesystem::path& dir,
            const Hashes& hashes,
            nova_assets::Source source) {
    std::string data, digest;
    auto read = [&](const std::string& file, size_t limit) {
      auto it = hashes.find(file);
      if (it == hashes.end() ||
          !nova_bitmap::ReadFileBytes(dir / file, limit, data))
        return false;
      digest = np::sha256(data);
      return digest.size() == 64 && np::lower(it->second) == digest;
    };
    if (!read("stage.novafx", nova_stage::kMaxBytes) ||
        !nova_stage::Parse(data, spec) ||
        !read("skin.yaml", NOVA_SKIN_MAX_BYTES) || !np::valid_utf8(data))
      return false;
    std::unique_ptr<NovaSkinSpec, decltype(&nova_skin_spec_free)> skin(
        nova_skin_spec_parse(data.c_str(), nullptr, 0), nova_skin_spec_free);
    if (!skin || nova_skin_spec_frame_padding(skin.get()).top < spec.height)
      return false;
    std::set<std::string> references;
    for (int i = 0; i < nova_skin_spec_image_count(skin.get()); ++i)
      references.emplace(nova_skin_spec_image_name(skin.get(), i));
    size_t remaining = NOVA_SKIN_MAX_TOTAL_PIXELS, bytes = 8 * 1024 * 1024;
    for (size_t index = 0; index < spec.ops.size(); ++index) {
      auto& op = spec.ops[index];
      registry[index] = RegisterStage(op);
      if (registry[index].effect == Effect::Unknown)
        return false;
      if (registry[index].effect == Effect::Wake)
        wake = &op.args;
      if (RowMeter(op))
        has_row_meter = true;
      if (!nova_stage::UsesLayer(op))
        continue;
      const int id = op.args[0];
      auto& im = images[id - 1];
      if (!im.width) {
        const auto file = nova_stage::LayerName(id);
        if (!references.count(file) || !read(file, bytes) ||
            !nova_bitmap::Decode(factory, data, im, NOVA_SKIN_MAX_EDGE,
                                 remaining, source.Find(digest.c_str())))
          return false;
        bytes -= data.size();
      }
      if (op.name == "gather")
        Sample(index, op.args);
    }
    return true;
  }
  bool Bind(ID2D1RenderTarget* rt) {
    if (cached.Get() == rt)
      return true;
    const auto props =
        D2D1::BitmapProperties(D2D1::PixelFormat(DXGI_FORMAT_B8G8R8A8_UNORM,
                                                 D2D1_ALPHA_MODE_PREMULTIPLIED),
                               96, 96);
    std::array<ComPtr<ID2D1Bitmap>, N + 1> fresh;
    for (int i = 0; i < N; ++i) {
      const auto& im = images[i];
      if (!im.width)
        continue;
      if (FAILED(rt->CreateBitmap(D2D1::SizeU(im.width, im.height),
                                  im.data(), im.width * 4, props,
                                  &fresh[i])))
        return false;
    }
    // Cache radial falloff once per render target, including a transparent
    // edge.
    constexpr int stride = 64 * 5;
    std::array<BYTE, 64 * stride * 4> pixels{};
    const UINT colors[] = {0xff873e, 0x68ebff, 0xff78bc,
                           wake ? UINT((*wake)[6]) : 0u,
                           wake ? UINT((*wake)[7]) : 0u};
    for (int y = 0; y < 64; y++)
      for (int x = 0; x < stride; x++) {
        const float u = (x % 64 - 31.5f) / 31.5f, v = (y - 31.5f) / 31.5f;
        const float f = Clamp(1 - sqrtf(u * u + v * v)), alpha = f * f;
        auto p = pixels.data() + (y * stride + x) * 4;
        for (int c = 0; c < 3; c++)
          p[c] = BYTE(((colors[x / 64] >> (8 * c)) & 255) * alpha);
        p[3] = BYTE(255 * alpha);
      }
    if (FAILED(rt->CreateBitmap(D2D1::SizeU(stride, 64), pixels.data(),
                                stride * 4, props, &fresh[N])))
      return false;
    constexpr UINT tints[] = {0xffe5af, 0xff90c4, 0xcd9aff, 0x85faff, 0xffdf9a};
    D2D1_GRADIENT_STOP stops[5];
    for (int i = 0; i < 5; i++)
      stops[i] = {i * .25f, ColorF(tints[i])};
    ComPtr<ID2D1GradientStopCollection> palette;
    ComPtr<ID2D1LinearGradientBrush> next;
    if (FAILED(rt->CreateGradientStopCollection(stops, 5, &palette)) ||
        FAILED(rt->CreateLinearGradientBrush(
            D2D1::LinearGradientBrushProperties(Point2F(0, 0), Point2F(1, 0)),
            palette.Get(), &next)))
      return false;
    gradient = next;
    halo.Reset();
    notes = {};
    maps.swap(fresh);
    cached = rt;
    return true;
  }

  // Evaluate in logical pixels. The two end tangents stay horizontal. Widening
  // adds new crests rather than stretching or repeating the middle section.
  static float Wave(float x, float span, float sec, const Params& args) {
    const float d = x - args[4] * sec;
    const float a = Ease(x / 19) * Ease((span - x) / 19);
    return args[2] + args[3] * (a / 6.75f) *
                         (2.f * sinf(.102f * d) +
                          1.5f * sinf(.211f * d + .4f * sinf(d * .19f)) +
                          3.25f * sinf(.307f * d) *
                              powf(.5f + .5f * cosf(.111f * d + sec), 5.f));
  }
  // Samples follow the actual glyph contours as the wave moves.
  static void GatherNote(PaintTools p, const NoteGlyph& shape, float cx, float cy,
                         float size, float t, unsigned pattern, int tint, UINT ink) {
    const float alpha = Ease(t * 7) * (1 - Ease((t - .7f) / .3f));
    for (unsigned j = 0; j < shape.points; ++j) {
      const unsigned seed = 739 * pattern + 13 * j;
      const float s = 1 - Ease((t - .15f * Rand(seed)) / .85f);
      const float angle = Rand(seed + 1) * tau + s * 1.7f;
      const float radius = (3 + Rand(seed + 2) * 10) * s;
      const float px = cx + size * (shape.targets[j].x + cosf(angle) * radius - 4 * s);
      const float py = cy + size * (shape.targets[j].y + sinf(angle) * radius);
      const float r = size * (.23f + .42f * Rand(seed + 3));
      if (j % 5 == 0) p.glow(px, py, 3 * r, 3 * r, tint, alpha);
      p.box(px - r, py - r, 2 * r, 2 * r, j % 3 ? ink : 0xfffce8, alpha);
    }
  }

  void NoteProgress(PaintTools p, ID2D1Factory* factory, float span, float sec,
                    Tick now, const Params& a, const NotePlan& plan) {
    const unsigned per_note = unsigned(a[7]);
    const unsigned units = time.count / per_note;
    if (!units || !plan.count) return;
    const float pitch = span / plan.count;
    if (pitch < 1.5f) return;
    const float scale = (std::min)(float(a[6]) * .1f, pitch * .077f);
    D2D1_MATRIX_3X2_F save;
    p.t->GetTransform(&save);
    for (unsigned i = 0; i < plan.count; ++i) {
      const auto& group = plan.groups[i];
      if (units <= group.start) break;
      const auto form = group.form;
      const float u = (i + .5f) / plan.count;
      const unsigned seed = time.Seed() * 541u + i * 19u;
      const unsigned first_key = (group.start + 1) * per_note;
      const float x = span * u, cx = a[0] + x, line = Wave(x, span, sec, a);
      const float drift = sinf(tau * Rand(seed + 2) + sec * (1.28f + Rand(seed + 3)));
      const float lift = (.54f - Rand(seed + 4)) * 7.6f;
      const float cy = line + scale * (lift + drift * (1.2f + Rand(seed + 5)));
      const int tint = u < .28f || u > .86f ? 0 : u < .56f ? 2 : 1;
      const UINT ink = tint == 0 ? 0xffe5b5 : tint == 1 ? 0xaefaff : 0xffbce5;
      const float angle = drift * tau / 72.f;
      auto progress = [&](unsigned key) {
        return time.count - key < time.key_times.size()
                 ? Age(now, time.key_times[key % time.key_times.size()]) / .45f : 2.f;
      };
      auto paint = [&](NotePlan::Form kind, float px, float py, float t, float fade) {
        auto& glyph = notes[kind];
        if (fade <= 0 || !glyph.Prepare(factory, kind)) return;
        if (t < 1) GatherNote(p, glyph, px, py, scale, t, seed, tint, ink);
        const float opacity = Ease((t - .53f) / .47f) * fade;
        if (opacity <= 0) return;
        const float flash = opacity * (1 - Ease((t - .9f) / .54f));
        const float size = scale * (1 + .06f * flash);
        // A translucent fill and diffuse light share the sky's palette.
        // Do not add an opaque keyline around the glyph.
        const float radius = kind >= NotePlan::OpenPair ? 10.f : 6.f;
        p.glow(px, py - 3 * size, radius * size, 8 * size, tint, .42f * opacity + .3f * flash);
        if (flash > 0)
          p.sparkle(px - 1.4f * size, py - 6 * size, 1.9f * size, 0xfffce4, flash);
        const float c = size * cosf(angle), s = size * sinf(angle);
        p.t->SetTransform(D2D1::Matrix3x2F(c, s, -s, c, px, py) * save);
        p.color(ink, .83f * opacity + .15f * flash);
        p.t->FillGeometry(glyph.path.Get(), p.b);
        p.t->SetTransform(save);
      };
      if (group.pair()) {
        const bool complete = time.count >= first_key + per_note;
        const float t = complete ? progress(first_key + per_note) : 0;
        paint(NotePlan::Quarter, cx - NoteGlyph::kHalfSpacing * scale, cy + NoteGlyph::Rise(form) * scale,
              progress(first_key), 1 - Ease((t - .53f) / .47f));
        if (complete) paint(form, cx, cy, t, 1);
      } else {
        paint(form, cx, cy, progress(first_key), 1);
      }
    }
  }
  void Signal(PaintTools p, float w, float sec, Tick now, const Params& args, const NotePlan& plan) {
    const float start = float(args[0]), span = w - start - args[1],
                baseline = float(args[2]);
    if (span <= 0)
      return;
    const int pieces = (std::min)(4096, int(ceilf(span / .88f)));
    ComPtr<ID2D1Factory> factory;
    ComPtr<ID2D1PathGeometry> path;
    ComPtr<ID2D1GeometrySink> sink;
    p.t->GetFactory(&factory);
    if (!factory || FAILED(factory->CreatePathGeometry(&path)) ||
        FAILED(path->Open(&sink)))
      return;
    sink->BeginFigure(Point2F(start, baseline), D2D1_FIGURE_BEGIN_HOLLOW);
    for (int j = 1; j <= pieces; j++) {
      const float x = float(j) / pieces * span;
      sink->AddLine(Point2F(start + x, Wave(x, span, sec, args)));
    }
    sink->EndFigure(D2D1_FIGURE_END_OPEN);
    if (FAILED(sink->Close()))
      return;
    gradient->SetStartPoint(Point2F(start, baseline));
    gradient->SetEndPoint(Point2F(start + span, baseline));
    gradient->SetOpacity(.08f);
    p.t->DrawGeometry(path.Get(), gradient.Get(), 5.8f);
    gradient->SetOpacity(.16f);
    p.t->DrawGeometry(path.Get(), gradient.Get(), 2.7f);
    gradient->SetOpacity(.99f);
    p.t->DrawGeometry(path.Get(), gradient.Get(), .97f);
    for (int j = 0; j < 3; j++) {
      float x = fmodf(sec * args[4] + span * j / 3, span);
      float y = Wave(x, span, sec, args);
      p.glow(start + x, y, 6, 4, j, .78f);
      p.sparkle(start + x, y, 1.12f, 0xfffad7, .94f);
    }
    for (float x : {start, start + span}) {
      p.glow(x, baseline, 7, 6, 0, .67f);
      p.sparkle(x, baseline, 1.5f, 0xffebae, 1);
    }
    if (args.size() == 8)
      NoteProgress(p, factory.Get(), span, sec, now, args, plan);
  }

  float Attenuation(float x, float y) const {
    float alpha = 1;
    for (auto& op : spec.ops) {
      if (op.name != "pulse" && op.name != "halo")
        continue;
      auto& a = op.args;
      alpha *= .18f + .82f * Ease((hypotf(x - a[0], y - a[1]) - a[2] * .84f) /
                                  (a[2] * .5f));
    }
    return alpha;
  }
  void Particle(PaintTools p,
                const Params& a,
                float w,
                unsigned seed,
                float age,
                bool key) const {
    const float origin = float(a[2]), span = w - a[0] - a[1];
    const float speed = a[6] * (.8f + .4f * Rand(seed + 1));
    const float y = origin - age * speed;
    if (y <= 0 || age < 0 || span <= 0)
      return;
    const float q = Rand(seed), phi = q * tau;
    const float x =
        a[0] + span * Rand(seed + 2) + 2.8f * sinf(age * 1.5f + phi);
    const float r =
        (1.25f + 1.15f * q + (key ? .45f : 0)) * (.58f + .42f * y / origin);
    const float opacity =
        Ease(age * 6 + .18f) * Ease(y / 12) * Attenuation(x, y) * Ease(8 - age);
    const float k = .87f + .13f * sinf(7.f * age + phi);
    p.glow(x, y, r * 6, r * 6, 0, .52f * opacity * k);
    p.glow(x, y, r * 3, r * 3, 0, .83f * opacity);
    p.color(key ? 0xff745b : 0xf19243, opacity);
    p.t->FillRoundedRectangle(
        D2D1::RoundedRect(RectF(x - r, y - 1.31f * r, x + r, y + r), r * .36f,
                          r * .36f),
        p.b);
    p.box(x - r * .85f, y - r * .45f, 1.7f * r, 1.48f * r, 0xffc65b,
          .9f * opacity);
    p.box(x - r * .68f, y + .33f * r, 1.36f * r, r * .74f, 0xfff3b2,
          opacity * k);
    p.glow(x, y + r, 1.9f * r, 2 * r, 0, opacity * .49f);
    if (age < 1.2f)
      p.glow(x, origin, 10, 2, 0, (1 - age / 1.2f) * .7f);
    if (key && age < .73f)
      p.sparkle(x, y + r, 2, 0xfff3cd, (1 - age / .73f));
  }

  bool Emit(PaintTools p, const Params& a, float w) {
    const auto elapsed = environment.elapsed;
    const int rate = a[3];
    const unsigned seed = environment.seed;
    if (rate > 0) {
      // Include the preceding eight seconds on first paint so a continuous
      // emitter can start populated without a visible startup burst.
      const auto t = static_cast<long long>(elapsed % 86400000);
      const auto flight = t * rate / 1000;
      for (auto i = flight - rate * 8; i <= flight; ++i) {
        const auto birth = (i * 1000 + (i > 0 ? rate - 1 : 0)) / rate;
        Particle(p, a, w, unsigned(i) * 71u + seed, float(t - birth) * .001f,
                 false);
      }
    }
    bool active = rate > 0;
    for (unsigned i = 0; i < EnvironmentState::capacity; ++i) {
      const auto birth = environment.births[i];
      if (!environment.seeds[i]) continue;
      if (elapsed >= birth && elapsed - birth < 8000) {
        Particle(p, a, w, environment.seeds[i], Age(elapsed, birth), true);
        active = true;
      } else {
        environment.seeds[i] = 0;
        environment.births[i] = 0;
      }
    }
    return active;
  }

  static bool RowMeter(const nova_stage::Op& op) {
    return op.name == "meter" && op.args.size() == 7 && op.args[6] == 1;
  }

  static void Meter(PaintTools p,
                    const Params& a,
                    float center_x, float y, float h,
                    unsigned n,
                    float pulse) {
    const float center = center_x + a[0], width = float(a[2]);
    const unsigned steps = unsigned(a[4]);
    const float step = width / steps, start = center - width * .5f,
                mid = y + h * .5f;
    p.box(start, y, width, h, 0x0e102b, 1);
    for (unsigned i = 0; i < steps; i++) {
      const float u = float(i) / steps, x = start + i * step;
      const int tone = u < .31f ? 1 : u < .68f ? 2 : 0;
      const UINT shade = tone == 1 ? 0x86f8ff : tone == 2 ? 0xffa4cf : 0xffdf86;
      if (i < n)
        p.glow(x + .5f * step, mid, step * 1.8f, h, tone, .56f);
      p.box(x, y + h * .04f, step * .89f, h * .9f, i < n ? shade : 0x72759a, 1);
      if (i < n)
        p.box(x + .05f * step, y + h * .7f, .78f * step, h * .18f, 0xfff8db,
              .86f);
      if (i + 1 == n && pulse > 0) {
        p.glow(x + .5f * step, y + h * .26f, 9, 10, 0, .84f * pulse);
        p.sparkle(x + .5f * step, y - 5 * (1 - pulse), 2.1f, 0xffffe7, pulse);
      }
    }
    if (a[5]) {
      for (unsigned i = 1; i < steps; i++)
        if (i % 7 != 0 && i % 7 != 3)
          p.box(start + step * (i - .31f), y, step * .54f, h * .56f, 0x101032,
                1);
      for (float sign : {-1.f, 1.f}) {
        float x = center + sign * (width * .5f + 5);
        p.sparkle(x, mid, 1.9f, 0xffdda4, .95f);
        p.line(x + 2 * sign, mid, x + 23 * sign, mid, .55f, 0xf9c990, .84f);
      }
    }
  }
  static void Pulse(PaintTools p,
                    const Params& a,
                    unsigned sequence,
                    float age) {
    const float strength = 1 - Ease(age * 1000 / a[3]);
    if (!sequence || strength <= 0)
      return;
    const int segments = (std::clamp)(a[2] * 3, 18, 156);
    for (int j = 0; j < segments; j++) {
      const float t = j * tau / segments, co = cosf(t), si = sinf(t);
      const float r = a[2] * (1 + .18f * (1 - strength));
      const float h =
          .8f +
          a[2] * .216f * powf(sinf(t * 11 + float(sequence) + strength * 3), 2);
      p.line(a[0] + r * co, a[1] + r * si, a[0] + (r + h) * co,
             a[1] + (r + h) * si, .93f, j % 3 ? 0xffe9a7 : 0x9dfaff, strength);
    }
  }

  // Add smooth, finite contributions from recent keys. This is a function
  // of input times, not the number of paints. Multiple keys may share a
  // snapshot; the cap also bounds bursts after skipped frames.
  float HaloLight(const Params& a, Tick now, size_t index) {
    const float release = a[3] * .001f;
    const float attack = (std::min)(.145f, release * .35f);
    // Resume at the last painted intensity, then decay without retaining
    // previous keys or charging the next input sequence for them.
    float light = fading[index] * (1 - Ease(Age(environment.elapsed, offset) / release));
    for (unsigned j = 0; j < time.count && j < time.key_times.size(); ++j) {
      const float age = Age(now, time.key_times[(time.count - j) % time.key_times.size()]);
      if (age >= release) break;
      light += .23f * Ease(age / attack) * (1 - Ease((age - attack) / (release - attack)));
      if (light >= 1) break;
    }
    environment.light[index] = Clamp(light);
    return (a[4] + (a[5] - a[4]) * environment.light[index]) * .01f;
  }

  void Halo(PaintTools p, const Params& a, float sec, Tick now, size_t index) {
    // Normalize the radius to 50 texels. Precompute polar coordinates once
    // for the process so a moving contour only needs 128 angular samples.
    constexpr unsigned side = 176, samples = 128;
    constexpr float base = 50.f;
    struct Polar {
      struct Pixel { unsigned short radius, angle; };
      std::array<Pixel, side * side> data;
      Polar() {
        for (unsigned i = 0; i < data.size(); ++i) {
          const float x = (i % side) + .5f - side * .5f;
          const float y = (i / side) + .5f - side * .5f;
          data[i] = {static_cast<unsigned short>(256 * sqrtf(x * x + y * y)),
                     static_cast<unsigned short>((atan2f(y, x) / tau + .5f) * samples * 256)};
        }
      }
    };
    static const Polar polar;
    std::array<float, samples + 1> edge, flow;
    for (unsigned i = 0; i < samples; ++i) {
      const float u = tau * (float(i) / samples - .5f);
      edge[i] = base + 8.3f + 4.2f * sinf(4 * u + 1.83f * sec) +
                2.3f * sinf(7 * u - 1.53f * sec) + 1.2f * cosf(2 * u - .82f * sec);
      flow[i] = .86f + .14f * sinf(3 * u - 1.35f * sec);
    }
    edge[samples] = edge[0];
    flow[samples] = flow[0];

    // Use the moving boundary to shape a broad fade, not a separate stroke.
    // Start just inside the contour and blend out into the background.
    std::array<BYTE, side * side> alpha{};
    for (unsigned i = 0; i < alpha.size(); ++i) {
      const auto pixel = polar.data[i];
      const float d = pixel.radius / 256.f;
      if (d >= side * .5f) continue;
      if (d < 39.f) {
        alpha[i] = 9;
        continue;
      }
      const unsigned j = (pixel.angle >> 8) % samples;
      const float t = (pixel.angle & 255) / 256.f;
      const float z = d - (edge[j] + (edge[j + 1] - edge[j]) * t);
      const float intensity = flow[j] + (flow[j + 1] - flow[j]) * t;
      const float fill = .035f + .7f * Ease((d - 39.f) / 13.f) * intensity;
      const float feather = 1 - Ease((z + 5.f) / 24.f);
      alpha[i] = BYTE(255 * fill * feather + .5f);
    }
    if (!halo) {
      const auto props = D2D1::BitmapProperties(
          D2D1::PixelFormat(DXGI_FORMAT_A8_UNORM, D2D1_ALPHA_MODE_PREMULTIPLIED));
      if (FAILED(p.t->CreateBitmap(D2D1::SizeU(side, side), alpha.data(), side, props, &halo)))
        return;
    } else if (FAILED(halo->CopyFromMemory(nullptr, alpha.data(), side))) {
      return;
    }
    const float x = float(a[0]), y = float(a[1]), scale = a[2] / base;
    const float angle = .58f + .46f * sec;
    const float dx = scale * 58 * cosf(angle), dy = scale * 58 * sinf(angle);
    gradient->SetStartPoint(Point2F(x - dx, y - dy));
    gradient->SetEndPoint(Point2F(x + dx, y + dy));
    gradient->SetOpacity(HaloLight(a, now, index));
    const float half = side * .5f * scale;
    const auto bounds = RectF(x - half, y - half, x + half, y + half);
    // FillOpacityMask requires aliased geometry. Restore the render state
    // immediately so subsequent decorations retain their antialiasing.
    const auto old = p.t->GetAntialiasMode();
    p.t->SetAntialiasMode(D2D1_ANTIALIAS_MODE_ALIASED);
    p.t->FillOpacityMask(halo.Get(), gradient.Get(),
                         D2D1_OPACITY_MASK_CONTENT_GRAPHICS, &bounds, nullptr);
    p.t->SetAntialiasMode(old);
  }
  void Field(PaintTools p,
             const Params& a,
             float w,
             float sec,
             bool ripple) const {
    const float span = w - a[0] - a[1];
    if (span <= 0)
      return;
    for (int i = 0; i < a[4]; i++) {
      const float x = a[0] + Rand(3 * i + 137) * span,
                  y = a[2] + Rand(3 * i + 138) * a[3];
      const float v = Rand(3 * i + 139);
      const float light = .5f + .5f * sinf(sec * (2.7f + v * 1.65f) + i * 16.f);
      if (ripple)
        p.box(x + 1.5f * sinf(sec * 1.22f + i), y, 1.1f + v * light * 4, .51f,
              i % 3 ? 0xffdaae : 0xbacbff, .68f * light * light * light);
      else
        p.sparkle(x, y, .33f + .87f * light, i % 2 ? 0xffdb99 : 0x92eaff,
                  .85f * light * light * Attenuation(x, y));
    }
  }

  void Sprite(PaintTools p, float width, size_t index, float sec, Tick now) {
    const auto& op = spec.ops[index];
    const auto& a = op.args;
    const float w = float(a[4]), h = float(a[5]);
    const float left = a[2] + (a[1] == 1   ? .5f * (width - w)
                               : a[1] == 2 ? width - w
                                           : 0.f);
    const float top = float(a[3]);
    auto* map = maps[a[0] - 1].Get();
    const auto rect = RectF(left, top, left + w, top + h);
    if (op.name == "image") {
      if (a[1] != 3) {
        p.t->DrawBitmap(map, rect);
        return;
      }
      for (int i = 0; i < NOVA_SKIN_MAX_REPEAT; i++) {
        const float x = left + w * i;
        if (x >= width)
          break;
        p.t->DrawBitmap(map, RectF(x, top, x + w, top + h));
      }
      return;
    }
    if (op.name == "blink") {
      const float period = a[6] * .001f, duration = a[7] * .001f;
      const float t = fmodf(sec, period) - (period - duration) * .62f;
      if (t > 0 && t < duration) {
        const float fade = duration * .14f;
        p.t->DrawBitmap(map, rect,
                        Ease(t / fade) * Ease((duration - t) / fade));
      }
      return;
    }
    if (time.count < unsigned(a[6]))
      return;
    const float age = Age(now, time.marks[index]) * 1000.f / a[7];
    const float center = left + w * .5f;
    const auto& points = scatter[index];
    const float opacity = Ease((age - .26f) / .65f);
    if (opacity > 0) {
      p.glow(center, top + h * .5f, w * .45f, h * .5f, 2, .45f * opacity);
      p.t->DrawBitmap(map, rect, opacity);
    }
    if (age < 1.25f) {
      for (unsigned j = 0; j < points.size(); ++j) {
        const auto& pt = points[j];
        const float t =
            (age - .31f * Rand(j * 3 + 1)) / (.44f + .31f * Rand(j * 3 + 2));
        if (t <= 0 || t >= 1.2f)
          continue;
        const float u = Ease(t), v = 1 - u, m = sinf(u * tau * .5f),
                    r = Rand(3 * j + 3);
        const float x = (left + pt.x * w) * u +
                        (center + (r - .5f) * w * 1.16f) * v +
                        .08f * w * m * sinf(r * 9 + u * 5);
        const float y = spec.height * (.85f - .23f * r) * v +
                        u * (top + pt.y * h) -
                        h * m * (.15f + .1f * cosf(7 * r));
        const float alpha = Ease(t * 6) * (1 - Ease((t - .83f) * 2.7f));
        if (j % 13 == 0)
          p.glow(x, y, 2.5f, 2.5f, j % 3, .62f * alpha);
        p.box(x, y, .52f + .7f * r, .52f + .7f * r, pt.tint, alpha);
      }
    }
    for (unsigned j = 0; j < points.size(); j += 7) {
      const auto& pt = points[j];
      const float light = .5f + .5f * sinf(2.9f * sec + float(j));
      if (pt.y > .26f && pt.y < .64f && fabsf(pt.x - .5f) < .31f)
        continue;
      p.sparkle(left + w * pt.x, top + h * pt.y, .35f + light * .82f, pt.tint,
                light * opacity);
    }
  }

 public:
  static std::unique_ptr<Scene> Open(IWICImagingFactory* factory,
                                     const std::filesystem::path& dir,
                                     const Hashes& hashes,
                                     nova_assets::Source source = {}) noexcept {
    try {
      if (!hashes.count("stage.novafx"))
        return {};
      auto s = std::make_unique<Scene>();
      if (s->Read(factory, dir, hashes, source))
        return s;
    } catch (...) {
    }
    return {};
  }
  UINT Height() const { return UINT(spec.height); }
  void Reset() {
    time = {};
    trail = {};
    if (!managed) environment = {};
  }
  void Suspend() {
    // Keep the time actually painted, even if the final timer was delayed.
    managed = true;
    playing = false;
    gap_top = gap_bottom = 0;
    Reset();
  }
  void Resume(Tick now) {
    if (playing) return;
    managed = playing = true;
    if (!environment.seed) environment.seed = unsigned(now) * 277u | 1u;
    offset = environment.elapsed;
    resumed_at = now;
    fading = environment.light;
  }
  void Trim() {
    halo.Reset();
    gradient.Reset();
    notes = {};
    maps = {};
    cached.Reset();
  }
  bool Prepare(ID2D1RenderTarget* rt) { return Bind(rt); }
  bool Save(Checkpoint& out) const {
    static_assert(std::is_trivially_copyable_v<EnvironmentState>);
    static_assert(sizeof(environment) == 24 + EnvironmentState::capacity * 12 +
                                        nova_stage::kMaxOps * 4);
    static_assert(sizeof(environment) <= sizeof(out.bytes));
    if (playing || !environment.seed) return false;
    out = {};
    std::memcpy(out.bytes, &environment, sizeof(environment));
    return true;
  }
  bool Restore(const Checkpoint& in) {
    if (playing) return false;
    EnvironmentState state{};
    std::memcpy(&state, in.bytes, sizeof(state));
    if (state.version != environment.version || !state.seed || state.reserved ||
        state.cursor >= state.capacity) return false;
    for (float light : state.light)
      if (!(light >= 0 && light <= 1)) return false;
    for (auto birth : state.births)
      if (birth > state.elapsed) return false;
    Suspend();
    environment = state;
    return true;
  }
  // Layout coordinates, independent of the stage height and font metrics.
  // Region order can reverse on upward layouts. Never use stale dimensions.
  void Arrange(const NovaUIRegions& regions) {
    gap_top = gap_bottom = 0;
    if (!has_row_meter || !regions.has_blocks || !regions.has_preedit ||
        !regions.has_candidates)
      return;
    const auto& code = regions.preedit_rect;
    const auto& body = regions.candidates_rect;
    if (code.height <= 0 || body.height <= 0)
      return;
    gap_top = float(code.y < body.y ? code.y + code.height : body.y + body.height);
    gap_bottom = float((std::max)(code.y, body.y));
  }

  bool PaintTyping(ID2D1RenderTarget* rt, const D2D1_RECT_F& frame,
                   const NovaUIRect* chip, const Input& input, Tick now,
                   UINT& delay) {
    delay = 0;
    if (wake) trail.Update(input, chip);
    const float duration = wake ? (*wake)[4] * .001f : 0;
    const bool active = trail.marks[0].seed && Age(now, trail.marks[0].at) < duration;
    const bool meter = input.session && gap_bottom > gap_top;
    if (!active && !meter) return true;
    ComPtr<ID2D1SolidColorBrush> brush;
    if (!Bind(rt) || FAILED(rt->CreateSolidColorBrush(ColorF(0xffffff), &brush)))
      return false;
    PaintTools p{rt, brush.Get(), maps[N].Get()};
    rt->PushAxisAlignedClip(frame, D2D1_ANTIALIAS_MODE_ALIASED);
    if (meter) {
      const float age = Age(now, input.last_ms);
      const float pulse = input.sequence ? 1 - Ease(age / .51f) : 0;
      rt->PushAxisAlignedClip(RectF(frame.left, gap_top, frame.right, gap_bottom),
                              D2D1_ANTIALIAS_MODE_ALIASED);
      for (const auto& op : spec.ops) {
        if (!RowMeter(op)) continue;
        const auto& a = op.args;
        const float h = (std::min)(float(a[3]), gap_bottom - gap_top);
        const float y = (gap_top + gap_bottom - h) * .5f + a[1];
        Meter(p, a, (frame.left + frame.right) * .5f, y, h, input.sequence, pulse);
      }
      rt->PopAxisAlignedClip();
      if (pulse > 0) delay = 33;
    }
    for (size_t i = active ? trail.marks.size() : 0; i > 0; --i) {
      const auto& m = trail.marks[i - 1];
      const float t = Age(now, m.at) / duration;
      if (m.seed && t < 1)
        WakeTrack::Draw(p, m, *wake, t, 1.f / (1.f + 1.15f * float(i - 1)));
    }
    rt->PopAxisAlignedClip();
    if (active) delay = 33;
    return true;
  }
  bool Paint(ID2D1RenderTarget* rt,
             const D2D1_RECT_F& frame,
             const Input& input,
             Tick now,
             UINT& delay) {
    const float w = frame.right - frame.left;
    if (!input.session || !(w > 0 && w <= 16384 && frame.top + Height() <= 0) ||
        !Bind(rt))
      return false;
    ComPtr<ID2D1SolidColorBrush> brush;
    if (FAILED(rt->CreateSolidColorBrush(ColorF(0xffffff), &brush)))
      return false;
    PaintTools p{rt, brush.Get(), maps[N].Get()};
    const auto elapsed = now >= input.first_ms ? now - input.first_ms : 0;
    if (managed) {
      environment.elapsed = offset + (now >= resumed_at ? now - resumed_at : 0);
    } else {
      // v1 hosts do not send lifecycle messages. Keep session-local playback.
      if (time.session != input.session) environment = {};
      environment.seed = unsigned(input.session) * 277u;
      environment.elapsed = elapsed;
    }
    time.Update(spec, registry, input, now, w, environment);
    const float age = Age(now, time.last);
    bool running = false;
    D2D1_MATRIX_3X2_F save;
    rt->GetTransform(&save);
    rt->SetTransform(D2D1::Matrix3x2F::Translation(frame.left, frame.top) *
                     save);
    rt->PushAxisAlignedClip(RectF(0, 0, w, float(Height())),
                            D2D1_ANTIALIAS_MODE_ALIASED);
    for (size_t i = 0; i < spec.ops.size(); i++) {
      const auto& op = spec.ops[i];
      const auto& a = op.args;
      const auto kind = registry[i].effect;
      const Tick phase = registry[i].Uses(Environment) ? environment.elapsed : elapsed;
      const float sec = float(phase % 3600000) * .001f;
      if (kind == Effect::Image || kind == Effect::Blink || kind == Effect::Gather) {
        Sprite(p, w, i, sec, now);
        running |= kind == Effect::Blink ||
                   (kind == Effect::Gather && time.count >= unsigned(a[6]));
      } else if (kind == Effect::Pulse) {
        Pulse(p, a, time.count, age);
        running |= time.count && age * 1000 < a[3];
      } else if (kind == Effect::Halo) {
        Halo(p, a, sec, now, i);
        running = true;
      } else if (kind == Effect::Meter) {
        if (RowMeter(op)) continue;
        Meter(p, a, w * .5f, float(a[1]), float(a[3]), time.count,
              time.count ? 1 - Ease(age / .51f) : 0);
        running |= time.count && age < .51f;
      } else if (kind == Effect::Emit) {
        running |= Emit(p, a, w);
      } else if (kind == Effect::Wave) {
        Signal(p, w, sec, now, a, time.plans[i]);
        running = true;
      } else if (kind == Effect::Ripple || kind == Effect::Sparkle) {
        Field(p, a, w, sec, kind == Effect::Ripple);
        running = true;
      }
    }
    rt->PopAxisAlignedClip();
    rt->SetTransform(save);
    delay = running ? 50 : 0;
    return true;
  }
};
}  // namespace nova_motion::stage
