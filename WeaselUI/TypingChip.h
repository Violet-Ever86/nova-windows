#pragma once

#include <nova_ui.h>

namespace weasel {

// The layout emits main chips in block order even across line wraps and
// upward layouts. Candidate hits, including overview rows, are unrelated.
inline NovaUIRect TypingChip(const NovaUIContent& content,
                             const NovaUIChipRegion* chips, int count) {
  if (!chips || count <= 0)
    return {};
  const int cursor = content.has_letter_cursor && content.letter_map &&
                             content.letter_map_count > 0
                         ? nova_ui_code_position(&content, content.letter_cursor)
                         : content.cursor;
  const NovaUIRect* editing = nullptr;
  const NovaUIRect* last = nullptr;
  for (int i = 0; i < count; ++i) {
    const auto& chip = chips[i];
    if (!(chip.rect.width > 0 && chip.rect.height > 0))
      continue;
    if (chip.focused)
      return chip.rect;
    last = &chip.rect;
    if (content.blocks && count == content.block_count) {
      // The inserted letter immediately precedes the caret, so a caret
      // exactly on a block boundary belongs to the preceding block.
      const auto& block = content.blocks[i];
      if (cursor > block.from && cursor <= block.to)
        editing = last;
    }
  }
  return editing ? *editing : last ? *last : NovaUIRect{};
}

}  // namespace weasel
