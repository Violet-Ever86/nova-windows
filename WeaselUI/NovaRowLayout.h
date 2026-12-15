#pragma once

#include <nova_ui.h>
#include <NovaTypography.h>
#include <algorithm>
#include <cmath>
#include <vector>

namespace weasel {
// Keep nova-ui's immutable layout and its string ownership. Reuse scratch
// buffers only for plugins that opt into custom input rows.
struct NovaRowLayout {
  NovaUILayoutView view{};
  std::vector<NovaUIBox> boxes, links;
  std::vector<NovaUIRun> runs;
  std::vector<NovaUIPathSeg> path;
  std::vector<NovaUIHit> hits;

  template <class T>
  static void copy(std::vector<T>& dst, const T*& first, int count) {
    dst.clear();
    if (count) dst.assign(first, first + count);
    first = dst.data();
  }

  const NovaUILayoutView* apply(const NovaUILayoutView* original,
                                const NovaUIStyle& ui,
                                const nova_type::Rows& rows,
                                bool letters, bool below, bool has_words) {
    view = *original;
    copy(boxes, view.boxes, view.box_count);
    copy(links, view.links, view.link_count);
    copy(path, view.path, view.path_count);
    copy(runs, view.runs, view.run_count);
    copy(hits, view.hits, view.hit_count);

    const double edge = nova_ui_style_edge(&ui);
    const double ratio = ui.row_height > 0 ? ui.row_height : 1.5;
    const double old_height = std::ceil(ui.font_size * ratio);
    const double old_size = letters ? nova_ui_font_size(NOVA_FONT_LETTER, ui.font_size)
                                    : ui.font_size;
    const double size = rows.points ? rows.points * 96. / 72 : old_size;
    const double height = rows.points ? std::ceil(size * ratio) : old_height;
    const double dh = height - old_height;
    // nova-ui also inserts its 6-unit gap for letters without any words.
    const double dg = (has_words ? rows.gap : 0) - (letters || has_words ? 6 : 0);
    const double input_x = rows.fixed ? rows.x - edge : 0;
    const double word_x = rows.fixed ? input_x + rows.dx : 0;
    const double inset = rows.fixed ? rows.y - edge : 0;
    const double input_y = below ? dg : inset;
    const double word_y = below ? 0 : inset + dh + dg;
    const double original_y = below ? original->height - edge - old_height : edge;
    const double line_shift = input_y + dh / 2 + (size - old_size) * .38;
    for (auto& run : runs) {
      if (run.font == NOVA_FONT_LETTER || (!letters && &run == runs.data())) {
        run.x += input_x;
        run.baseline += line_shift;
        run.font_size = size;
      } else {
        run.x += word_x;
        run.baseline += word_y;
      }
    }
    auto move_word = [&](NovaUIRect& r) {
      r.x += word_x;
      r.y += word_y;
    };
    for (auto& hit : hits) {
      auto& r = hit.rect;
      if (hit.action == NOVA_ACTION_LETTER || hit.action == NOVA_ACTION_CURSOR) {
        r.x += input_x;
        r.y += input_y;
        r.height = height;
      } else {
        move_word(r);
      }
    }
    for (auto& box : boxes) {
      auto& r = box.rect;
      if (!letters || r.y < original_y || r.y >= original_y + old_height) {
        move_word(r);
        continue;
      }
      r.x += input_x;
      r.y += input_y;
      if (r.height == old_height) r.height = height;  // background
      else if (r.width == 2 && r.height == old_height - 6)
        r.height = height - 6;  // caret
      else r.y += dh;  // syllable underline
    }
    for (auto& link : links) move_word(link.rect);
    for (auto& seg : path) {
      seg.x += word_x;
      seg.y += word_y;
      seg.c1x += word_x;
      seg.c1y += word_y;
      seg.c2x += word_x;
      seg.c2y += word_y;
    }
    view.width += has_words ? (std::max)(input_x, word_x) : input_x;
    view.height += inset + dh + dg;
    return &view;
  }
};
}  // namespace weasel
