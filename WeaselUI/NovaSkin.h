#pragma once

#include <d2d1.h>
#include <nova_ui.h>
#include <wrl/client.h>

#include <filesystem>
#include <map>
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
  D2D1_RECT_F frame{};
  std::vector<Layer> layers;
  std::optional<float> divider_y;
  float divider_end = 0;
};

class Skin {
 public:
  // Absence, invalid data and unavailable WIC all mean "use theme.yaml".
  static std::unique_ptr<Skin> Load(const std::filesystem::path& theme_path);
  Layout Arrange(const NovaUILayoutView& view,
                 float edge,
                 float letter_pad,
                 bool upward) const;
  bool Paint(ID2D1RenderTarget* target,
             const Layout& layout,
             ULONGLONG ms = 0) const;
  UINT NextFrame(ULONGLONG ms) const;
  bool motion_valid() const { return motion_valid_; }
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
  struct Bitmap {
    UINT width, height;
    std::vector<BYTE> pixels;
  };
  struct Image : Bitmap {
    Bitmap atlas{};
    std::vector<UINT> ends;
    UINT plays = 0;
    mutable size_t uploaded = 0;
    size_t Frame(ULONGLONG ms, UINT& delay) const;
  };
  bool Read(const std::filesystem::path& dir);
  bool ReadMotion(const std::filesystem::path& dir,
                  const std::string& name,
                  const std::map<std::string, std::string>& hashes,
                  Image& image);
  static bool Decode(std::string& bytes,
                     Bitmap& bitmap,
                     UINT edge,
                     size_t& remaining);
  size_t poster_pixels_ = 4 * 1024 * 1024, atlas_pixels_ = 12 * 1024 * 1024;
  size_t motion_bytes_ = 12 * 1024 * 1024;
  bool motion_valid_ = true;
  bool layered_ = false;
  float min_width_ = 0, frame_height_ = 0;
  Insets slice_, padding_;
  std::vector<Image> images_;  // Image 0 is the nine-slice frame.
  std::vector<Decoration> decorations_;
  mutable Microsoft::WRL::ComPtr<ID2D1RenderTarget> target_;
  mutable std::vector<Microsoft::WRL::ComPtr<ID2D1Bitmap>> bitmaps_;
};

}  // namespace weasel::skin
