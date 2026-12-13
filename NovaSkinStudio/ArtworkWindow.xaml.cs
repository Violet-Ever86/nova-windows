using System.Windows.Controls;
using System.Windows.Input;
using System.Windows.Threading;

namespace NovaSkinStudio;

internal partial class ArtworkWindow : Window
{
    readonly Skin source;
    readonly int layer, w, h;
    readonly bool rebuild, animated;
    readonly DispatcherTimer refresh = new() { Interval = TimeSpan.FromMilliseconds(110) };
    double zoom = 1;
    Point? anchor;
    bool updating;
    internal Skin? Result { get; private set; }

    internal ArtworkWindow(MainWindow owner, Skin skin, int index, bool sample)
    {
        InitializeComponent();
        if (owner.IsLoaded) Owner = owner;
        Resources = owner.Resources;
        source = skin;
        layer = index;
        rebuild = sample;
        string key = index < 0 ? skin.Frame : skin.Layers[index]["image"];
        animated = skin.Assets.ContainsKey(key + ".motion.txt");
        var image = Pictures.Decode(skin.Assets[key]);
        w = image.PixelWidth;
        h = image.PixelHeight;
        Original.Source = image;
        SourceTitle.Text = $"原图   {w} × {h} px" + (animated ? "   ·   首帧" : "");
        if (sample) Board.ToolTip = "在原图上拖选边线，保留一小段内侧底色。";
        Title = ToolTitle.Text = sample ? "取样重建框体" : "旋转与缩放";
        GeometryTools.Visibility = sample ? Visibility.Collapsed : Visibility.Visible;
        RebuildTools.Visibility = Outline.Visibility = sample ? Visibility.Visible : Visibility.Collapsed;
        Confirm.Content = sample ? "替换框体" : "确认修改";
        refresh.Tick += (_, _) => RenderPreview();
        Closed += (_, _) => refresh.Stop();
        Viewport.SizeChanged += (_, _) => ResizeSource();
        Zoom.SelectionChanged += (_, _) => ResizeSource();
        if (sample)
        {
            Board.Cursor = Cursors.Cross;
            Board.MouseLeftButtonDown += (_, e) =>
            {
                anchor = e.GetPosition(Board);
                Board.CaptureMouse();
            };
            Board.MouseMove += (_, e) => Drag(e.GetPosition(Board));
            Board.MouseLeftButtonUp += (_, e) =>
            {
                Drag(e.GetPosition(Board));
                Board.ReleaseMouseCapture();
            };
            Board.LostMouseCapture += (_, _) => anchor = null;
        }
        Bind(Degrees, Angle);
        Bind(Ratio, Percent);
        Bind(Rounding, Radius);
        foreach (var input in new[] { LeftPx, TopPx, WidthPx, HeightPx })
            input.TextChanged += (_, _) => Schedule();
        Side.SelectionChanged += (_, _) =>
        {
            EdgeTools.Visibility = Side.SelectedIndex < 4 ? Visibility.Visible : Visibility.Collapsed;
            Schedule();
        };
        Pattern.SelectionChanged += (_, _) => Schedule();
        Reset(this, new RoutedEventArgs());
    }

    void Bind(Slider slider, TextBox box)
    {
        slider.ValueChanged += (_, _) =>
        {
            if (!updating) box.Text = ((int)slider.Value).ToString();
        };
        box.TextChanged += (_, _) =>
        {
            if (updating) return;
            updating = true;
            if (int.TryParse(box.Text, out int value)) slider.Value = value;
            updating = false;
            Schedule();
        };
    }

    void Reset(object sender, RoutedEventArgs e)
    {
        Angle.Text = "0";
        Percent.Text = "100";
        Radius.Text = Math.Min(10, Math.Min(w, h) / 3).ToString();
        Pattern.SelectedIndex = 0;
        Side.SelectedIndex = w >= h ? 0 : 2;
        int width = w >= h ? Math.Max(2, w / 3) : Math.Min(16, Math.Max(2, w / 2));
        int height = w >= h ? Math.Min(16, Math.Max(2, h / 2)) : Math.Max(2, h / 3);
        SetBox(new(w >= h ? (w - width) / 2 : 0, w >= h ? 0 : (h - height) / 2, width, height));
    }

    void TurnLeft(object sender, RoutedEventArgs e) => Turn(-90);
    void TurnRight(object sender, RoutedEventArgs e) => Turn(90);
    void Turn(int step) => Angle.Text = (((int)Degrees.Value + step + 540) % 360 - 180).ToString();
    void Preset(object sender, RoutedEventArgs e) => Percent.Text = ((Button)sender).Content.ToString()!.TrimEnd('%');

    void ResizeSource()
    {
        zoom = Zoom.SelectedIndex <= 0 ? Math.Min(16, Math.Min(
            Math.Max(1, Viewport.ActualWidth - 6) / w, Math.Max(1, Viewport.ActualHeight - 6) / h)) :
            1 << (Zoom.SelectedIndex - 1);
        Board.Width = Original.Width = w * zoom;
        Board.Height = Original.Height = h * zoom;
        DrawBox();
    }

    void Drag(Point point)
    {
        if (anchor is Point start && Board.IsMouseCaptured)
            SetBox(Artwork.Selection(start, point, zoom, w, h));
    }

    void SetBox(Int32Rect rect)
    {
        updating = true;
        LeftPx.Text = rect.X.ToString();
        TopPx.Text = rect.Y.ToString();
        WidthPx.Text = rect.Width.ToString();
        HeightPx.Text = rect.Height.ToString();
        updating = false;
        Schedule();
    }

    static int Read(TextBox box, int min, int max)
    {
        if (!int.TryParse(box.Text, out int n) || n < min || n > max)
            throw new InvalidDataException($"请输入 {min} 至 {max} 之间的整数。");
        return n;
    }

    Int32Rect Box() => new(Read(LeftPx, 0, w - 1), Read(TopPx, 0, h - 1), Read(WidthPx, 1, w), Read(HeightPx, 1, h));
    Artwork Settings() => rebuild ? new(Sample: Box(), Side: Side.SelectedIndex,
        Radius: Side.SelectedIndex < 4 ? Read(Radius, 0, 256) : 0, Mirror: Pattern.SelectedIndex == 0) :
        new(Read(Angle, -180, 180), Read(Percent, 1, 800));

    void DrawBox()
    {
        if (!rebuild) return;
        try
        {
            var rect = Box();
            Canvas.SetLeft(Outline, rect.X * zoom);
            Canvas.SetTop(Outline, rect.Y * zoom);
            Outline.Width = rect.Width * zoom;
            Outline.Height = rect.Height * zoom;
            Outline.Visibility = Visibility.Visible;
        }
        catch (InvalidDataException) { Outline.Visibility = Visibility.Hidden; }
    }

    void Schedule()
    {
        if (updating) return;
        DrawBox();
        Confirm.IsEnabled = false;
        refresh.Stop();
        refresh.Start();
    }

    void Error(Exception ex)
    {
        Message.Foreground = Brushes.Firebrick;
        Message.Text = ex.Message;
        Confirm.IsEnabled = false;
        Output.Source = PreviewImage.Source = null;
    }

    internal void RenderPreview()
    {
        refresh.Stop();
        try
        {
            var settings = Settings();
            var next = settings.Apply(source, layer, posterOnly: true);
            using var rendered = Packages.Run(next.Seal(), 1, 400);
            PreviewImage.Source = rendered.Image;
            var result = Pictures.Decode(next.Assets[layer < 0 ? next.Frame : next.Layers[layer]["image"]]);
            Output.Source = result;
            Message.Foreground = (Brush)FindResource("Muted");
            Message.Text = layer < 0 ? $"框体   {result.PixelWidth} × {result.PixelHeight} px   ·   切片   {string.Join(" / ", next.Slice)}" :
                $"装饰   ·   显示宽度 {next.Layers[layer]["width"]} px";
            Confirm.IsEnabled = rebuild || settings.Angle != 0 || settings.Percent != 100;
        }
        catch (Exception ex) { Error(ex); }
    }

    void Accept(object sender, RoutedEventArgs e)
    {
        try
        {
            var next = Settings().Apply(source, layer);
            Packages.Run(next.Seal(), -2);
            Result = next;
            DialogResult = true;
        }
        catch (Exception ex) { Error(ex); }
    }
}
