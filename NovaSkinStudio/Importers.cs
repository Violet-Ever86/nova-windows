using Microsoft.Win32;
using System.Buffers.Binary;
using System.IO.Compression;
using System.Text.RegularExpressions;
using System.Windows.Controls;

namespace NovaSkinStudio;

// A declarative profile, not an executable plugin. Mapping values are literal
// section/key lookups, never file paths, expressions or command lines.
internal sealed class Importer(string id, Dictionary<string, string> profile)
{
    public string Id => id;
    public string Name => Suffix.ToUpperInvariant() + " 本地皮肤导入器";
    public string Suffix => profile["suffix"];
    public string Config => profile["config"];
    string ColorOrder => profile["order"];
    public Dictionary<string, string> Map { get; } = profile
        .Where(p => p.Key is not ("suffix" or "config" or "order")).ToDictionary();

    static string Decode(byte[] raw)
    {
        if (raw.AsSpan().StartsWith(Encoding.Unicode.Preamble))
            return new UnicodeEncoding(false, true, true).GetString(raw, 2, raw.Length - 2);
        if (raw.AsSpan().StartsWith(Encoding.BigEndianUnicode.Preamble))
            return new UnicodeEncoding(true, true, true).GetString(raw, 2, raw.Length - 2);
        try { return new UTF8Encoding(false, true).GetString(raw).TrimStart('\uFEFF'); }
        catch (DecoderFallbackException)
        {
            Encoding.RegisterProvider(CodePagesEncodingProvider.Instance);
            return Encoding.GetEncoding(936, EncoderFallback.ExceptionFallback,
                DecoderFallback.ExceptionFallback).GetString(raw);
        }
    }

    static int[]? Tuple(string text, int count)
    {
        var parts = text.Split(',');
        if (parts.Length != count) return null;
        var values = new int[count];
        for (int i = 0; i < count; ++i)
            if (!int.TryParse(parts[i], out values[i])) return null;
        return values;
    }

    static bool AnimatedPng(ReadOnlySpan<byte> bytes)
    {
        // acTL must precede the first IDAT; do not search inside compressed pixels.
        if (bytes.Length < 8) return false;
        bytes = bytes[8..];
        while (bytes.Length >= 12)
        {
            if (bytes[4..8].SequenceEqual("acTL"u8)) return true;
            if (bytes[4..8].SequenceEqual("IDAT"u8)) break;
            var n = BinaryPrimitives.ReadUInt32BigEndian(bytes);
            if (n > bytes.Length - 12) break;
            bytes = bytes[((int)n + 12)..];
        }
        return false;
    }

    static int[] Margins(string pinyin, string candidates, List<string> notes)
    {
        // H1 stores top, bottom, left, right per row. Nova has one outer box.
        int[]? Read(string text)
        {
            if (text.Length == 0) return null;
            var values = Tuple(text, 4);
            if (values == null) notes.Add("无法识别的行边距已忽略。");
            return values;
        }
        var p = Read(pinyin);
        var c = Read(candidates);
        if (p == null && c == null) return [0, 0, 0, 0];
        p ??= c!;
        c ??= p;
        if (p[2] != c[2] || p[3] != c[3] || p[1] != 0 || c[0] != 0)
            notes.Add("两行共用一个框体，左右留白取较大值，行间距由 Nova 排版。");
        int[] outer = [Math.Max(p[2], c[2]), p[0], Math.Max(p[3], c[3]), c[1]];
        if (outer.Any(n => n is < 0 or > 256)) notes.Add("超出范围的留白已限制到 0–256。");
        return outer.Select(n => Math.Clamp(n, 0, 256)).ToArray();
    }

    public Skin ConvertFile(string path, out string warning)
    {
        if (!string.Equals(Path.GetExtension(path), "." + Suffix, StringComparison.OrdinalIgnoreCase))
            throw new InvalidDataException("文件扩展名与导入规则不符。");
        using var input = File.OpenRead(path);
        if (input.Length > 32 << 20) throw new InvalidDataException("归档超过 32 MiB。");
        using var zip = new ZipArchive(input, ZipArchiveMode.Read);
        if (zip.Entries.Count > 512) throw new InvalidDataException("归档条目超过 512。");
        byte[] Entry(string name, int limit)
        {
            if (name.Length is 0 or > 128 || name is "." or ".." || name.Any(char.IsControl) ||
                name.IndexOfAny(['/', '\\', ':']) >= 0)
                throw new InvalidDataException("只允许引用归档根目录文件。");
            var entries = zip.Entries.Where(x => x.FullName.Equals(name, StringComparison.OrdinalIgnoreCase)).ToArray();
            if (entries.Length != 1) throw new InvalidDataException("缺失或重名：" + name);
            using var stream = entries[0].Open();
            return Packages.Read(stream, entries[0].Length, limit);
        }

        var ini = new Dictionary<string, string>(StringComparer.OrdinalIgnoreCase);
        var section = "";
        foreach (string raw in Decode(Entry(Config, 128 << 10)).Split('\n'))
        {
            var line = raw.Trim();
            int cut = line.IndexOf('=');
            if (line.StartsWith('[') && line.EndsWith(']')) section = line[1..^1].Trim();
            else if (cut > 0 && line[0] is not (';' or '#'))
            {
                var key = line[..cut].Trim();
                if (section.Contains('/') || key.Contains('/')) continue;
                var field = section + "/" + key;
                if (!ini.TryAdd(field, line[(cut + 1)..].Trim().Trim('"')) &&
                    (Map.Values.Contains(field, StringComparer.OrdinalIgnoreCase) ||
                     field.StartsWith("Scheme_H1/custom", StringComparison.OrdinalIgnoreCase)))
                    throw new InvalidDataException("配置字段重复：" + field);
            }
        }
        string Get(string key) => ini.GetValueOrDefault(Map.GetValueOrDefault(key, ""), "");
        string img = Get("frame");
        var ext = Path.GetExtension(img).ToLowerInvariant();
        if (ext is not (".png" or ".bmp"))
            throw new InvalidDataException("没有可用的单图横排框体。仅支持根目录 PNG / BMP。");
        var notes = new List<string>();
        int inputLeft = 8 << 20, pixelsLeft = 4 << 20, outputLeft = 8 << 20;
        var loaded = new Dictionary<string, (string File, int Width, int Height)>(StringComparer.OrdinalIgnoreCase);
        var s = new Skin { Layout = "layered", Divider = "" };
        (string File, int Width, int Height)? Image(string name, string file)
        {
            if (loaded.TryGetValue(name, out var cached)) return cached;
            var bytes = Entry(name, inputLeft);
            inputLeft -= bytes.Length;
            bool bmp = name.EndsWith(".bmp", StringComparison.OrdinalIgnoreCase);
            if (!bmp && AnimatedPng(bytes)) return null;
            var bitmap = Pictures.Decode(bytes, bmp);
            pixelsLeft -= bitmap.PixelWidth * bitmap.PixelHeight;
            if (pixelsLeft < 0) throw new InvalidDataException("静态素材合计超过 4 Mi 像素。");
            var png = Pictures.Encode(bitmap);
            outputLeft -= png.Length;
            if (outputLeft < 0) throw new InvalidDataException("静态素材合计超过 8 MiB。");
            s.Assets.Add(file, png);
            return loaded[name] = (file, bitmap.PixelWidth, bitmap.PixelHeight);
        }
        var frame = Image(img, s.Frame) ?? throw new InvalidDataException("暂不支持动态 APNG 框体。");
        (int, int) Cuts(string key, int size)
        {
            var parts = Get(key).Split(',');
            if (parts.Length != 3 || !int.TryParse(parts[1], out int a) || !int.TryParse(parts[2], out int b)
                || a < 0 || b < 0 || a >= size || b >= size - a)
                throw new InvalidDataException("未识别的拉伸区：" + Map[key]);
            if (parts[0].Trim() != "0") notes.Add("非拉伸轴已近似为九宫格拉伸。");
            return (a, b);
        }
        var (left, right) = Cuts("horizontal", frame.Width);
        var (top, bottom) = Cuts("vertical", frame.Height);
        s.Slice = [left, top, right, bottom];
        s.MinFrameWidth = left + right == 0 ? 0 : left + right + 1;
        s.Padding = Margins(Get("margins"), Get("candidate_margins"), notes);
        if (Get("anchor").Length != 0)
            notes.Add("窗口锚点由 Nova 跟随光标，未套用原始 anchor。");

        if (Map.GetValueOrDefault("custom_count") == "Scheme_H1/custom_cnt" && Map["frame"] == "Scheme_H1/pic")
        {
            if (ini.Keys.Any(k => k.StartsWith("Scheme_H1/flash", StringComparison.OrdinalIgnoreCase) ||
                                  k.StartsWith("Scheme_H1/widget", StringComparison.OrdinalIgnoreCase)))
                notes.Add("不导入 Flash 或交互组件。");
            var declared = Get("custom_count");
            int count = 0;
            if (declared.Length != 0 && (!int.TryParse(declared, out count) || count is < 0 or > 16))
                throw new InvalidDataException("横排自定义图片数量应在 0 至 16 之间。");
            if (declared.Length == 0 && ini.Keys.Any(k => Regex.IsMatch(k, @"\AScheme_H1/custom[0-9]", RegexOptions.IgnoreCase)))
                notes.Add("缺少 custom_cnt，未推断自定义图层数量。");
            for (int i = 0; i < count; i++)
            {
                string Field(string suffix) => ini.GetValueOrDefault($"Scheme_H1/custom{i}{suffix}", "");
                var name = Field("");
                if (Field("_display") == "0") continue;
                if (Field("_display") != "1" || name.Length == 0 || name.Contains(',') ||
                    Path.GetExtension(name).ToLowerInvariant() is not (".png" or ".bmp"))
                {
                    notes.Add($"custom{i}：缺少明确的常态 PNG / BMP，已跳过。");
                    continue;
                }
                // Whole window, centred at the left or right side. Other alignments
                // can be relative to a text row; do not infer them from the filename.
                var align = Tuple(Field("_align"), 10);
                if (align is not [0, 0, 0, 0, 0, 0, 0, 0, 4 or 6, 0])
                {
                    notes.Add($"custom{i}：无法确认定位，已跳过。");
                    continue;
                }
                if (Image(name, $"decor{i}.png") is not { } asset)
                {
                    notes.Add($"custom{i}：动态 APNG 已跳过。");
                    continue;
                }
                if (asset.Width > 512 || asset.Height > 512)
                    throw new InvalidDataException($"custom{i}：装饰单边不能超过 512 像素。");
                bool atLeft = align[8] == 4;
                s.Layers.Add(Skin.Layer(asset.File, atLeft ? "left" : "right", asset.Width,
                                        atLeft ? -asset.Width : asset.Width));
            }
        }
        notes.Insert(0, s.Layers.Count == 0
            ? "已保留横排整图。绘在底图中的装饰不能单独移动。"
            : $"已保留横排底图，导入 {s.Layers.Count} 个独立静态装饰。仅使用常态图，请核对位置。");
        string Text(string key, string fallback)
        {
            var value = Get(key);
            if (value.Length == 0) return fallback;
            if (value.Length > 256 || value.Any(char.IsControl)) throw new InvalidDataException("文本字段过长或格式错误：" + key);
            return value.Replace('"', '”').Replace('\\', '／');
        }
        s.Meta["name"] = Text("title", "导入的皮肤");
        s.Meta["author"] = Text("creator", "原作者未注明");
        s.Meta["description"] = Text("notice", "仅限本地使用，请核对原作许可。");
        s.Assets["README.md"] = Encoding.UTF8.GetBytes($"{s.Meta["name"]}\n{s.Meta["author"]}\n{Get("notice")}\n");
        s.Theme["font/face"] = Text("font", s.Theme["font/face"]);
        s.Theme["font/mono"] = Text("mono", s.Theme["font/mono"]);
        if (int.TryParse(Get("size"), out int size)) s.Theme["font/size"] = Math.Clamp(size, 10, 40).ToString();
        string Color(string key, string fallback)
        {
            var m = Regex.Match(Get(key), @"\A(?:0[xX]|#)?([a-fA-F0-9]{6})\z");
            if (!m.Success) return fallback;
            string rgb = m.Groups[1].Value.ToUpperInvariant();
            return "#" + (ColorOrder == "RGB" ? rgb : rgb[4..] + rgb[2..4] + rgb[..2]);
        }
        s.Pinyin = Color("pinyin", "");
        s.Theme["colors/text"] = Color("text", "#303040");
        s.Theme["colors/chip_text"] = s.Theme["colors/text"];
        s.Theme["colors/dim"] = Color("secondary", s.Theme["colors/text"]);
        s.Theme["colors/focus"] = Color("highlight", "#584AD2");
        Packages.Run(s.Seal(), -2);
        warning = string.Join("\n", notes.Distinct()) + "\n\n" + s.Meta["description"];
        s.Origin = "导入扩展";
        return s;
    }
}

public partial class MainWindow
{
    internal void OpenImporter(string id) => Guard(() =>
    {
        var importer = importers.Single(i => i.Id == id);
        var pick = new OpenFileDialog { Filter = $"本地归档|*.{importer.Suffix}" };
        if (pick.ShowDialog(this) != true || !Discard()) return;
        var skin = importer.ConvertFile(pick.FileName, out var note);
        LoadSkin(skin, true);
        MessageBox.Show(this, note, importer.Name);
    });

    void Extensions(object sender, RoutedEventArgs e)
    {
        var menu = new ContextMenu { PlacementTarget = ExtensionsBtn,
            Placement = System.Windows.Controls.Primitives.PlacementMode.Bottom };
        if (importers.Count == 0)
            menu.Items.Add(new MenuItem { Header = "请在插件市场安装并启用皮肤导入插件", IsEnabled = false });
        foreach (var importer in importers)
        {
            var button = new MenuItem { Header = $"{importer.Name}  ·  打开 .{importer.Suffix}…" };
            button.Click += (_, _) => OpenImporter(importer.Id);
            menu.Items.Add(button);
        }
        menu.IsOpen = true;
    }
}
