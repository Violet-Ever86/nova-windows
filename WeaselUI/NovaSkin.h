#pragma once

#include <d2d1.h>
#include <nova_ui.h>
#include <wrl/client.h>

#include <filesystem>
#include <memory>
#include <optional>
#include <vector>

namespace weasel::skin {

// Logical units, relative to the original nova-ui content origin.
struct Insets {
  float left = 0, top = 0, right = 0, bottom = 0;
};
struct Layer {
  size_t image;
  D2D1_RECT_F dest, source;
  float opacity;
  int decoration = -1;  // Index in the file, shared by every repeated copy.
};
struct Layout {
  Insets extra;
  std::vector<Layer> layers;
  std::optional<float> divider_y;
  float divider_end = 0;
};

class Skin {
 public:
  // Absence, invalid data and unavailable WIC all mean "use theme.yaml".
  static std::unique_ptr<Skin> Load(const std::filesystem::path& theme_path);
  Layout Arrange(const NovaUILayoutView& view, float edge, float letter_pad,
                 bool upward) const;
  bool Paint(ID2D1RenderTarget* target, const Layout& layout) const;
  std::optional<D2D1_COLOR_F> pinyin, divider;

 private:
  enum class Mode { Start, Center, End, Repeat, Distribute, Stretch };
  enum class Side { Left, Right, Top, Bottom };
  struct Decoration {
    size_t image;
    Side side;
    Mode mode;
    float width, height, x, y, spacing, opacity;
    int count;
    bool behind;
  };
  struct Image {
    UINT width, height;
    std::vector<BYTE> pixels;
  };
  bool Read(const std::filesystem::path& dir);
  bool Decode(std::string& bytes);
  bool layered_ = false;
  Insets slice_, padding_;
  std::vector<Image> images_;  // Image 0 is the nine-slice frame.
  std::vector<Decoration> decorations_;
  mutable Microsoft::WRL::ComPtr<ID2D1RenderTarget> target_;
  mutable std::vector<Microsoft::WRL::ComPtr<ID2D1Bitmap>> bitmaps_;
};

}  // namespace weasel::skin
