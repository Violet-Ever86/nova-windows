using System.Windows.Controls;
using System.Windows.Input;
using System.Windows.Shapes;

namespace NovaSkinStudio;

public partial class MainWindow
{
    const double Gutter = 34;
    readonly float[] scales = [1, 1.25f, 1.5f, 2];
    Packages.Preview? preview;
    readonly System.Windows.Threading.DispatcherTimer playback = new();
    readonly System.Diagnostics.Stopwatch clock = new();

    void ClosePreview()
    {
        playback.Stop();
        clock.Reset();
        preview?.Dispose();
        preview = null;
    }

    void UpdatePlayback()
    {
        playback.Stop();
        if (!EditorView.IsVisible || WindowState == WindowState.Minimized || preview is not { Delay: > 0 })
        {
            clock.Stop();
            return;
        }
        clock.Start();
        playback.Interval = TimeSpan.FromMilliseconds(Math.Max(33, preview.Delay));
        playback.Start();
    }

    void DrawMotion()
    {
        playback.Stop();
        try
        {
            preview?.Draw(clock.ElapsedMilliseconds);
            UpdatePlayback();
        }
        catch (Exception e)
        {
            preview?.Dispose();
            Report(e.Message, true);
        }
    }
    double zoom = 1, gridScale;
    Point gridStart;
    byte[]? frameBytes;
    BitmapSource? frameImage;
    record Drag(int Slice, Point Start, int X, int Y, double Scale);
    Drag? drag;

    BitmapSource FrameImage()
    {
        var bytes = doc.Assets[doc.Frame];
        if (frameBytes != bytes)
        {
            frameImage = Pictures.Decode(bytes);
            frameBytes = bytes;
        }
        return frameImage!;
    }

    static void Place(Canvas target, FrameworkElement element, double x, double y)
    {
        Canvas.SetLeft(element, x);
        Canvas.SetTop(element, y);
        target.Children.Add(element);
    }

    void Schedule()
    {
        if (DefaultView.Visibility == Visibility.Visible) return;
        WidthLabel.Text = $"{Limit.Value:0} px";
        if (!timer.IsEnabled) timer.Start();
    }

    void Render()
    {
        timer.Stop();
        try
        {
            var dpi = scales[Scale.SelectedIndex];
            var displayed = adjustment?.Apply(true) ?? doc;
            var rendered = Packages.Run(displayed.Seal(), Sample.SelectedIndex, (int)Limit.Value, dpi);
            ClosePreview();
            preview = rendered;
            var bmp = preview.Image!;
            double fit = 1 / VisualTreeHelper.GetDpi(this).DpiScaleX;
            if (Fit.IsChecked == true && Viewport.ActualWidth > 32 && Viewport.ActualHeight > 32)
                fit = Math.Min(1, Math.Min((Viewport.ActualWidth - 2 * Gutter - 2) / bmp.PixelWidth,
                                          (Viewport.ActualHeight - 2 * Gutter - 2) / bmp.PixelHeight));
            zoom = dpi * fit;
            Surface.Children.Clear();
            Surface.Width = bmp.PixelWidth * fit + Gutter * 2;
            Surface.Height = bmp.PixelHeight * fit + Gutter * 2;
            var picture = new Image { Source = bmp, Width = bmp.PixelWidth * fit,
                Height = bmp.PixelHeight * fit, IsHitTestVisible = false };
            RenderOptions.SetBitmapScalingMode(picture, BitmapScalingMode.HighQuality);
            Place(Surface, picture, Gutter, Gutter);
            void Outline(Rect bounds, Brush brush, bool dashed)
            {
                Place(Surface, new Rectangle
                {
                    Width = bounds.Width * zoom, Height = bounds.Height * zoom, Stroke = brush,
                    StrokeThickness = 1, StrokeDashArray = dashed ? new DoubleCollection { 4, 3 } : null,
                    IsHitTestVisible = false
                }, Gutter + bounds.X * zoom, Gutter + bounds.Y * zoom);
            }
            if (Guides.IsChecked == true)
            {
                Outline(preview.Content, Brushes.Teal, true);
                foreach (var hit in preview.Hits)
                    if (hit.Layer == page) Outline(hit.Bounds, Brushes.MediumSlateBlue, false);
            }
            DrawHandles(preview);
            SaveBtn.IsEnabled = true;
            UpdatePlayback();
            string kind = preview.Delay > 0 ? "动态预览" : "原生预览";
            Report(adjustment?.Summary ?? $"{kind}  ·  框体 {preview.Frame.Width:0} × {preview.Frame.Height:0}     /     {doc.Layers.Count} 个装饰");
        }
        catch (Exception ex)
        {
            if (adjustment != null) { Report(ex.Message, true); return; }
            ClosePreview();
            Surface.Children.Clear();
            SaveBtn.IsEnabled = false;
            Report(ex.Message, true);
        }
    }

    double Guide(int i)
    {
        var bmp = FrameImage();
        double end = i % 2 == 0 ? bmp.PixelWidth : bmp.PixelHeight;
        return (i % 2 == 0 ? gridStart.X : gridStart.Y) +
            (i < 2 ? doc.Slice[i] : end - doc.Slice[i]) * gridScale;
    }

    void DrawSlices()
    {
        double w = GridEditor.ActualWidth, h = GridEditor.ActualHeight;
        if (w < 32 || h < 32) return;
        var bmp = FrameImage();
        gridScale = Math.Min((w - 26) / bmp.PixelWidth, (h - 26) / bmp.PixelHeight);
        double iw = bmp.PixelWidth * gridScale, ih = bmp.PixelHeight * gridScale;
        gridStart = new Point((w - iw) / 2, (h - ih) / 2);
        GridEditor.Children.Clear();
        var pic = new Image { Source = bmp, Width = iw, Height = ih };
        RenderOptions.SetBitmapScalingMode(pic, BitmapScalingMode.NearestNeighbor);
        Place(GridEditor, pic, gridStart.X, gridStart.Y);
        for (int i = 0; i < 4; ++i)
        {
            bool vertical = i % 2 == 0;
            var stroke = (Brush)FindResource("Accent");
            double x = vertical ? Guide(i) : gridStart.X - 7;
            double y = vertical ? gridStart.Y - 7 : Guide(i);
            Place(GridEditor, new Line { X2 = vertical ? 0 : iw + 14, Y2 = vertical ? ih + 14 : 0,
                Stroke = stroke, StrokeThickness = 1.5 }, x, y);
            Place(GridEditor, new Ellipse { Width = 10, Height = 10, Stroke = stroke, StrokeThickness = 2,
                Fill = Brushes.White }, x - 5, y - 5);
        }
    }

    int Nearest(Point p)
    {
        if (gridScale == 0) return -1;
        double distance = 8;
        int best = -1;
        for (int i = 0; i < 4; ++i)
        {
            double d = Math.Abs(Guide(i) - (i % 2 == 0 ? p.X : p.Y));
            if (d < distance) { distance = d; best = i; }
        }
        return best;
    }

    int Hit(Point p)
    {
        if (preview == null) return -1;
        var logical = new Point((p.X - Gutter) / zoom, (p.Y - Gutter) / zoom);
        for (int i = preview.Hits.Count - 1; i >= 0; --i)
            if (preview.Hits[i].Bounds.Contains(logical)) return preview.Hits[i].Layer;
        return -1;
    }

    void SetupDrag()
    {
        Surface.MouseLeftButtonDown += (_, e) =>
        {
            if (timer.IsEnabled) Render();
            var index = Hit(e.GetPosition(Surface));
            if (index != page) { page = index; Refresh(); }
            if (index < 0) return;
            var d = doc.Layers[index];
            drag = new(-1, e.GetPosition(this), int.Parse(d["x"]), int.Parse(d["y"]), zoom);
            Surface.CaptureMouse();
        };
        GridEditor.MouseLeftButtonDown += (_, e) =>
        {
            int i = Nearest(e.GetPosition(GridEditor));
            if (i < 0) return;
            if (page != FramePage) { page = FramePage; Refresh(); }
            drag = new(i, e.GetPosition(this), doc.Slice[i], 0, gridScale);
            GridEditor.CaptureMouse();
        };
        Surface.MouseMove += (_, e) =>
        {
            if (adjustment != null) MoveHandle(e.GetPosition(this));
            else if (drag != null) DragTo(e.GetPosition(this));
            else Surface.Cursor = Hit(e.GetPosition(Surface)) < 0 ? Cursors.Arrow : Cursors.SizeAll;
        };
        Surface.MouseLeftButtonUp += (_, e) =>
        {
            if (adjustment == null) return;
            MoveHandle(e.GetPosition(this));
            EndAdjustment(true);
            e.Handled = true;
        };
        Surface.LostMouseCapture += (_, _) => EndAdjustment(false);
        GridEditor.MouseMove += (_, e) =>
        {
            if (drag != null) DragTo(e.GetPosition(this));
            else GridEditor.Cursor = Nearest(e.GetPosition(GridEditor)) switch
            {
                0 or 2 => Cursors.SizeWE, 1 or 3 => Cursors.SizeNS, _ => Cursors.Arrow
            };
        };
        foreach (var canvas in new[] { Surface, GridEditor })
        {
            canvas.MouseLeftButtonUp += (_, _) => canvas.ReleaseMouseCapture();
            canvas.LostMouseCapture += (_, _) =>
            {
                if (drag == null) return;
                drag = null;
                moving = false;
                Refresh();
            };
        }
    }

    bool moving;
    void DragTo(Point mouse)
    {
        if (drag == null) return;
        var delta = (mouse - drag.Start) / drag.Scale;
        int dx = (int)Math.Round(delta.X), dy = (int)Math.Round(delta.Y);
        if (!moving)
        {
            if (dx == 0 && dy == 0) return;
            Remember();
            moving = true;
        }
        int i = drag.Slice;
        if (i >= 0)
        {
            int size = i % 2 == 0 ? FrameImage().PixelWidth : FrameImage().PixelHeight;
            int change = (i % 2 == 0 ? dx : dy) * (i < 2 ? 1 : -1);
            doc.Slice[i] = Math.Clamp(drag.X + change, 0, size - doc.Slice[(i + 2) % 4] - 1);
            DrawSlices();
        }
        else
        {
            doc.Layers[page]["x"] = Math.Clamp(drag.X + dx, -512, 512).ToString();
            doc.Layers[page]["y"] = Math.Clamp(drag.Y + dy, -512, 512).ToString();
        }
        Schedule();
    }
}
