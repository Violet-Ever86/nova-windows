using System.Windows.Controls;
using System.Windows.Input;
using System.Windows.Shapes;

namespace NovaSkinStudio;

public partial class MainWindow
{
    enum HandleKind { Top, Bottom, Rotate, Scale }
    Adjustment? adjustment;

    // Keep all pointer math in window coordinates. The fitted preview can move and
    // change scale while the gesture is in progress; the initial reference cannot.
    sealed class Adjustment(Skin original, int layer, HandleKind kind, Point start,
                            Point center, double scale, double height, int maxWidth)
    {
        public int Value { get; private set; }
        public bool Changed => Value != 0;
        public string Summary => kind switch
        {
            HandleKind.Rotate => $"旋转  {Value}°",
            HandleKind.Scale => $"装饰宽度  {int.Parse(original.Layers[layer]["width"]) + Value} px",
            _ => $"框体高度  {Math.Round(height) + Value} px"
        };

        public bool Move(Point mouse)
        {
            int previous = Value;
            Vector initial = start - center, current = mouse - center;
            if ((mouse - start).Length < 2) Value = 0;
            else if (kind == HandleKind.Rotate)
            {
                if (current.Length > 1 && initial.Length > 1)
                    Value = (int)Math.Round(Vector.AngleBetween(initial, current));
            }
            else if (kind == HandleKind.Scale)
            {
                int width = int.Parse(original.Layers[layer]["width"]);
                double ratio = Vector.Multiply(current, initial) / Math.Max(1, initial.LengthSquared);
                Value = Math.Clamp((int)Math.Round(width * ratio), 1, maxWidth) - width;
            }
            else
            {
                double dy = (mouse.Y - start.Y) / scale * (kind == HandleKind.Top ? -2 : 2);
                int h = (int)Math.Round(height);
                Value = Math.Clamp(h + (int)Math.Round(dy), 1, Skin.MaxFrameHeight) - h;
            }
            return previous != Value;
        }

        public Skin Apply(bool posterOnly)
        {
            if (!Changed) return original;
            if (kind == HandleKind.Rotate)
            {
                var rotated = new Artwork(Value).Apply(original, layer, posterOnly);
                var before = original.Layers[layer];
                var after = rotated.Layers[layer];
                // Keep the rotation centred on the selected image, not its anchor edge.
                var oldImage = Pictures.Decode(original.Assets[before["image"]]);
                var newImage = Pictures.Decode(rotated.Assets[after["image"]]);
                int oldW = int.Parse(before["width"]), newW = int.Parse(after["width"]);
                double dh = newW * newImage.Height / newImage.Width - oldW * oldImage.Height / oldImage.Width;
                void Shift(string key, double delta) => after[key] =
                    Math.Clamp(int.Parse(before[key]) + (int)Math.Round(delta), -512, 512).ToString();
                int align = before["mode"] switch { "center" => 0, "end" => 1, _ => -1 };
                bool side = before["side"] is "left" or "right";
                if (before["mode"] != "stretch")
                    Shift("x", (newW - oldW) * .5 * (side ? (before["side"] == "left" ? -1 : 1) : align));
                Shift("y", dh * .5 * (side ? align : (before["side"] == "top" ? -1 : 1)));
                return rotated;
            }
            var next = original.Copy();
            if (kind == HandleKind.Scale)
                next.Layers[layer]["width"] = (int.Parse(original.Layers[layer]["width"]) + Value).ToString();
            else next.FrameHeight = (int)Math.Round(height) + Value;
            return next;
        }
    }

    void MoveHandle(Point mouse)
    {
        if (adjustment?.Move(mouse) == true) Schedule();
    }

    void EndAdjustment(bool commit)
    {
        if (adjustment is not { } action) return;
        adjustment = null;
        Surface.ReleaseMouseCapture();
        Surface.Cursor = Cursors.Arrow;
        try
        {
            if (commit && action.Changed)
            {
                var next = action.Apply(false);
                using var check = Packages.Run(next.Seal(), -2);
                CommitArtwork(next);
            }
            else Render();
        }
        catch (Exception ex)
        {
            Render();
            Report(ex.Message, true);
        }
    }

    void DrawHandles(Packages.Preview rendered)
    {
        if (page < 0 && page != FramePage) return;
        int selected = page;
        var source = doc;
        var bounds = page == FramePage ? rendered.Frame : rendered.Hits.FirstOrDefault(h => h.Layer == page).Bounds;
        if (bounds.Width <= 0 || bounds.Height <= 0) return;
        double right = Gutter + bounds.Right * zoom, top = Gutter + bounds.Top * zoom;
        var pivot = new Point(right - bounds.Width * zoom / 2, top + bounds.Height * zoom / 2);
        var accent = (Brush)FindResource("Accent");
        void Add(HandleKind kind, double x, double y, Cursor cursor, string tooltip, string? icon = null)
        {
            var grip = new Border
            {
                Tag = kind, Background = accent, BorderBrush = Brushes.White, BorderThickness = new Thickness(1),
                CornerRadius = new CornerRadius(6), Cursor = cursor, ToolTip = tooltip,
                Width = icon == null ? 34 : 26, Height = icon == null ? 14 : 26,
                Child = icon == null ? new Rectangle { Width = 16, Height = 2, Fill = Brushes.White } :
                    new Viewbox { Width = 16, Height = 16, Child = new System.Windows.Shapes.Path
                    {
                        Width = 24, Height = 24, Data = Geometry.Parse(icon), Stroke = Brushes.White,
                        StrokeThickness = 2, StrokeLineJoin = PenLineJoin.Round,
                        StrokeStartLineCap = PenLineCap.Round, StrokeEndLineCap = PenLineCap.Round
                    } }
            };
            grip.MouseEnter += (_, _) => grip.Background = Brushes.DarkSlateBlue;
            grip.MouseLeave += (_, _) => grip.Background = accent;
            grip.MouseLeftButtonDown += (_, e) =>
            {
                e.Handled = true;
                if (drag != null || adjustment != null || rendered != preview || selected != page || source != doc) return;
                Surface.Focusable = true;
                Surface.Focus();
                if (page == FramePage && e.ClickCount == 2)
                {
                    if (doc.FrameHeight != 0) Edit(() => doc.FrameHeight = 0);
                    return;
                }
                int maxWidth = 512;
                if (kind == HandleKind.Scale)
                {
                    var item = doc.Layers[page];
                    var art = Pictures.Decode(doc.Assets[item["image"]]);
                    maxWidth = Math.Clamp(512 * art.PixelWidth / art.PixelHeight, 1, 512);
                    if (item["mode"] == "repeat") maxWidth = Math.Max(1, Math.Min(maxWidth, (int)rendered.Frame.Width));
                }
                if (!Surface.CaptureMouse()) return;
                Surface.Cursor = cursor;
                adjustment = new(doc, page, kind, e.GetPosition(this), Surface.TranslatePoint(pivot, this),
                                 zoom, rendered.Frame.Height, maxWidth);
            };
            Place(Surface, grip, Math.Clamp(x, 0, Surface.Width - grip.Width), Math.Clamp(y, 0, Surface.Height - grip.Height));
        }
        if (page == FramePage)
        {
            Add(HandleKind.Top, pivot.X - 17, top - 12, Cursors.SizeNS, "拖动调整框高，双击恢复自动");
            Add(HandleKind.Bottom, pivot.X - 17, top + bounds.Height * zoom - 2, Cursors.SizeNS, "拖动调整框高，双击恢复自动");
        }
        else
        {
            // Lucide rotate-cw and maximize-2, in their original 24-unit view boxes.
            Add(HandleKind.Rotate, right - 26, top - 29, Cursors.Hand, "拖动旋转", "M3 12a9 9 0 1 0 9-9 9 9 0 0 0-6.74 3.03L3 8 M3 3v5h5");
            Add(HandleKind.Scale, right + 2, top - 29, Cursors.SizeNESW, "拖动缩放", "M15 3h6v6 M9 21H3v-6 M21 3l-7 7 M3 21l7-7");
        }
    }
}
