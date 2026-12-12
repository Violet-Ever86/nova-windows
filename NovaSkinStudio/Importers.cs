using Microsoft.Win32;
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
            if (name.Length > 128 || name.IndexOfAny(['/', '\\', ':', '\0']) >= 0)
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
                ini[section + "/" + line[..cut].Trim()] = line[(cut + 1)..].Trim().Trim('"');
        }
        string Get(string key) => ini.GetValueOrDefault(Map.GetValueOrDefault(key, ""), "");
        string img = Get("frame");
        var ext = Path.GetExtension(img).ToLowerInvariant();
        if (ext is not (".png" or ".bmp"))
            throw new InvalidDataException("没有可用的单图横排框体。仅支持根目录 PNG / BMP。");
        var bitmap = Pictures.Decode(Entry(img, 8 << 20), ext == ".bmp");
        var notes = new List<string> { "仅导入静态单图。动画、工具栏、竖排、状态图及其他资源不会导入。请检查切片、留白和字体。" };
        (int, int) Cuts(string key, int size)
        {
            var parts = Get(key).Split(',');
            if (parts.Length != 3 || !int.TryParse(parts[1], out int a) || !int.TryParse(parts[2], out int b)
                || a < 0 || b < 0 || a >= size || b >= size - a)
                throw new InvalidDataException("未识别的拉伸区：" + Map[key]);
            if (parts[0].Trim() != "0") notes.Add("非拉伸轴已近似为九宫格拉伸。");
            return (a, b);
        }
        var (left, right) = Cuts("horizontal", bitmap.PixelWidth);
        var (top, bottom) = Cuts("vertical", bitmap.PixelHeight);
        var s = new Skin { Slice = [left, top, right, bottom], Layout = "layered", Divider = "" };
        s.Padding = s.Slice.Select(n => Math.Min(256, n)).ToArray();
        var margin = Get("margins").Split(',');
        if (margin.Length == 4)
            for (int i = 0; i < 4; ++i)
                if (int.TryParse(margin[i], out int n) && n > 0)
                    s.Padding[i] = Math.Min(256, Math.Max(n, s.Padding[i]));
        s.Assets.Add(s.Frame, Pictures.Encode(bitmap));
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
