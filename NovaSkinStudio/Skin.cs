global using System;
global using System.Collections.Generic;
global using System.IO;
global using System.Linq;
global using System.Text;
global using System.Windows;
global using System.Windows.Media;
global using System.Windows.Media.Imaging;
using System.Security.Cryptography;
using System.Text.RegularExpressions;
using Values = System.Collections.Generic.Dictionary<string, string>;

namespace NovaSkinStudio;

// Snapshots share immutable PNG bytes. Only metadata and layer order are copied.
internal sealed class Skin
{
    public string Origin = "工坊创作";
    public Values Meta = new()
    {
        ["id"] = "studio-" + Guid.NewGuid().ToString("N")[..8], ["type"] = "theme",
        ["version"] = "1.0.0", ["min_nova"] = "1.0.6", ["name"] = "暮色星河",
        ["author"] = "本地创作", ["description"] = "星语皮肤工坊 · 静态图片皮肤",
        ["license"] = "LicenseRef-Personal-NonCommercial", ["appearance"] = "light"
    };
    public Values Theme = new()
    {
        ["font/face"] = "Microsoft YaHei UI", ["font/mono"] = "Consolas", ["font/size"] = "15",
        ["shape/card_radius"] = "8", ["shape/chip_radius"] = "6", ["shape/edge"] = "10",
        ["shape/chip_padding"] = "8", ["shape/column_gap"] = "9",
        ["shape/row_height"] = "1.5", ["shape/chip_height"] = "1.5",
        ["colors/blue"] = "#DDEAFF", ["colors/purple"] = "#EBE0FF", ["colors/orange"] = "#FFE6C9",
        ["colors/green"] = "#CEF4E3", ["colors/chip_text"] = "#333858", ["colors/focus"] = "#584AD2",
        ["colors/focus_text"] = "#FFFFFF", ["colors/alt_fill"] = "#F3F5FF",
        ["colors/alt_hover"] = "#E6E2FF", ["colors/card"] = "#FAFAFF", ["colors/text"] = "#24264B",
        ["colors/dim"] = "#646887", ["colors/share"] = "#606793", ["colors/branch"] = "#9498CA"
    };
    public string Frame = "frame.png", Layout = "layered", Pinyin = "#5147BC", Divider = "#CCC9F6";
    public int[] Slice = [12, 12, 12, 12], Padding = [16, 3, 16, 3];
    public const int MaxFrameWidth = 2048, MaxFrameHeight = 2048;
    public int MinFrameWidth, FrameHeight;
    public List<Values> Layers = [];
    public Dictionary<string, byte[]> Assets = new(StringComparer.OrdinalIgnoreCase);

    public Skin Copy() => new()
    {
        Origin = Origin, Meta = new(Meta), Theme = new(Theme), Frame = Frame, Layout = Layout, Pinyin = Pinyin,
        Divider = Divider, Slice = [.. Slice], Padding = [.. Padding], MinFrameWidth = MinFrameWidth,
        FrameHeight = FrameHeight,
        Layers = Layers.Select(x => new Values(x)).ToList(),
        Assets = new(Assets, StringComparer.OrdinalIgnoreCase)
    };

    public static Skin Example(Values? profile = null)
    {
        var s = new Skin();
        if (profile != null)
        {
            s.Meta["name"] = profile["title"];
            s.Layout = profile["layout"];
            s.Theme["font/face"] = profile["font"];
            s.Theme["font/mono"] = profile["mono"];
            s.Theme["colors/focus"] = profile["focus"];
            s.Theme["colors/text"] = profile["text"];
            s.Pinyin = profile["pinyin"];
            s.Divider = profile["divider"];
        }
        SolidColorBrush Paint(string key, string fallback) =>
            new((Color)ColorConverter.ConvertFromString(profile?[key] ?? fallback));
        s.Assets[s.Frame] = Pictures.Draw(32, dc => dc.DrawRoundedRectangle(
            Paint("frame_fill", "#FAFAFF"),
            new Pen(Paint("frame_line", "#9992EC"), 2), new Rect(1, 1, 30, 30), 10, 10));
        s.Assets["spark.png"] = Pictures.Draw(40, dc =>
        {
            dc.DrawGeometry(Paint("spark", "#6F59DE"), new Pen(Brushes.White, 1),
                Geometry.Parse("M 15,2 Q 17,17 30,19 Q 17,21 15,37 Q 13,21 1,19 Q 13,17 15,2 Z"));
            dc.DrawGeometry(Brushes.Goldenrod, null,
                Geometry.Parse("M 32,0 L 34,6 40,8 34,10 32,16 30,10 24,8 30,6 Z"));
        });
        s.Layers.Add(Layer("spark.png", "left", 29, -11, -9));
        s.Layers.Add(Layer("spark.png", "right", 36, 16, 9));
        return s;
    }

    public static Values Layer(string image, string side, int width, int x = 0, int y = 0) => new()
    {
        ["image"] = image, ["side"] = side, ["mode"] = "center", ["width"] = $"{width}",
        ["x"] = $"{x}", ["y"] = $"{y}", ["spacing"] = "64", ["count"] = "3",
        ["opacity"] = "100", ["layer"] = "foreground"
    };

    public void Prune(string old)
    {
        if (old == Frame || Layers.Any(x => x["image"] == old)) return;
        Assets.Remove(old);
        Assets.Remove(old + ".motion.txt");
        Assets.Remove(old + ".atlas.png");
    }

    public static Skin Restore(Values fields, Dictionary<string, byte[]> files)
    {
        Values Group(string prefix) => fields.Where(k => k.Key.StartsWith(prefix, StringComparison.Ordinal))
            .ToDictionary(k => k.Key[prefix.Length..], k => k.Value);
        int[] Edges(string key) => Enumerable.Range(0, 4)
            .Select(i => int.Parse(fields.GetValueOrDefault($"{key}/{i}", "0"))).ToArray();
        var s = new Skin
        {
            Origin = "皮肤包", Meta = Group("meta/"), Theme = Group("theme/"), Frame = fields["frame"],
            Layout = fields.GetValueOrDefault("layout", "classic"), Pinyin = fields.GetValueOrDefault("pinyin", ""),
            MinFrameWidth = int.Parse(fields.GetValueOrDefault("min_width", "0")),
            FrameHeight = int.Parse(fields.GetValueOrDefault("frame_height", "0")),
            Divider = fields.GetValueOrDefault("divider", ""), Slice = Edges("slice"), Padding = Edges("padding")
        };
        s.Meta.TryAdd("appearance", s.Theme["appearance"]);
        foreach (var (key, bytes) in files)
            if (key is not ("manifest.yaml" or "theme.yaml" or "skin.yaml")) s.Assets.Add(key, bytes);
        for (int i = 0; i < 16; i++)
        {
            var row = Group($"decorations/{i}/");
            if (row.Count == 0) break;
            int width = row.TryGetValue("width", out var value) ? int.Parse(value) :
                Pictures.Decode(s.Assets[row["image"]]).PixelWidth;
            var layer = Layer(row["image"], row["side"], width);
            foreach (var (key, v) in row) layer[key] = v;
            s.Layers.Add(layer);
        }
        return s;
    }

    static string Quote(string s)
    {
        if (s.Any(char.IsControl) || s.Contains('"') || s.Contains('\\'))
            throw new InvalidDataException("文字字段不能包含双引号、反斜线或控制字符。");
        return $"\"{s}\"";
    }

    public Dictionary<string, byte[]> Seal()
    {
        if (MinFrameWidth is < 0 or > MaxFrameWidth)
            throw new InvalidDataException($"框体最小宽度应在 0 至 {MaxFrameWidth} 之间。");
        if (FrameHeight is < 0 or > MaxFrameHeight)
            throw new InvalidDataException($"框体高度应在 0 至 {MaxFrameHeight} 之间。");
        if (Slice.Any(v => v < 0) || Padding.Any(v => v is < 0 or > 256) || Layers.Count > 16)
            throw new InvalidDataException("请检查切片、留白和装饰数量。");
        var theme = new StringBuilder("version: 1\n");
        foreach (var key in new[] { "name", "author", "appearance" })
            theme.AppendLine($"{key}: {Quote(Meta[key])}");
        foreach (var section in new[] { "font", "shape", "colors" })
        {
            theme.AppendLine(section + ":");
            foreach (var (key, value) in Theme.Where(x => x.Key.StartsWith(section + "/")))
            {
                var numeric = section == "shape" || key == "font/size";
                if (numeric && !Regex.IsMatch(value, @"\A\d+(\.\d+)?\z"))
                    throw new InvalidDataException("数值格式不正确：" + key);
                theme.AppendLine($"  {key[(section.Length + 1)..]}: {(numeric ? value : Quote(value))}");
            }
        }
        var spec = new StringBuilder($"version: 1\nlayout: {Layout}\nframe: {Frame}\n");
        spec.AppendLine($"slice: [{string.Join(", ", Slice)}]");
        spec.AppendLine($"padding: [{string.Join(", ", Padding)}]");
        if (MinFrameWidth > 0) spec.AppendLine($"min_width: {MinFrameWidth}");
        if (FrameHeight > 0) spec.AppendLine($"frame_height: {FrameHeight}");
        if (Pinyin != "") spec.AppendLine("pinyin: " + Quote(Pinyin));
        if (Divider != "") spec.AppendLine("divider: " + Quote(Divider));
        if (Layers.Count != 0) spec.AppendLine("decorations:");
        foreach (var item in Layers)
            spec.AppendLine("  - {" + string.Join(", ", item.Select(p => $"{p.Key}: {p.Value}")) + "}");

        var result = new Dictionary<string, byte[]>(Assets, StringComparer.OrdinalIgnoreCase)
        {
            ["theme.yaml"] = Encoding.UTF8.GetBytes(theme.ToString()),
            ["skin.yaml"] = Encoding.UTF8.GetBytes(spec.ToString())
        };
        var manifest = new StringBuilder();
        foreach (var (key, value) in Meta) manifest.AppendLine($"{key}: {Quote(value)}");
        manifest.AppendLine("files:");
        foreach (var (key, bytes) in result.OrderBy(x => x.Key, StringComparer.Ordinal))
            manifest.AppendLine($"  {key}: {Convert.ToHexStringLower(SHA256.HashData(bytes))}");
        result.Add("manifest.yaml", Encoding.UTF8.GetBytes(manifest.ToString()));
        return result;
    }
}

internal static class Pictures
{
    public static BitmapSource Decode(byte[] bytes, bool bitmap = false, bool atlas = false)
    {
        using var input = new MemoryStream(bytes, false);
        BitmapDecoder decoder = bitmap
            ? new BmpBitmapDecoder(input, BitmapCreateOptions.IgnoreColorProfile, BitmapCacheOption.OnDemand)
            : new PngBitmapDecoder(input, BitmapCreateOptions.IgnoreColorProfile, BitmapCacheOption.OnDemand);
        var source = decoder.Frames[0];
        int w = source.PixelWidth, h = source.PixelHeight;
        int edge = atlas ? 8192 : 2048;
        if (w < 1 || h < 1 || w > edge || h > edge || (long)w * h > 12 * 1024 * 1024)
            throw new InvalidDataException($"图片尺寸超出限制，单边上限 {edge} 像素。");
        var converted = new FormatConvertedBitmap(source, PixelFormats.Pbgra32, null, 0);
        var pixels = new byte[w * h * 4];
        converted.CopyPixels(pixels, w * 4, 0);
        return BitmapSource.Create(w, h, 96, 96, PixelFormats.Pbgra32, null, pixels, w * 4);
    }

    public static byte[] Draw(int size, Action<DrawingContext> draw)
    {
        var visual = new DrawingVisual();
        using (var dc = visual.RenderOpen()) draw(dc);
        var bitmap = new RenderTargetBitmap(size, size, 96, 96, PixelFormats.Pbgra32);
        bitmap.Render(visual);
        return Encode(bitmap);
    }

    public static byte[] Encode(BitmapSource bitmap)
    {
        using var stream = new MemoryStream();
        var encoder = new PngBitmapEncoder();
        encoder.Frames.Add(BitmapFrame.Create(bitmap));
        encoder.Save(stream);
        return stream.ToArray();
    }
}
