using System.IO.Compression;
using System.Runtime.InteropServices;
using System.Text.RegularExpressions;

namespace NovaSkinStudio;

internal static class Packages
{
    const int MaxBytes = 12 * 1024 * 1024;
    static readonly Regex SafeName = new(@"\A[A-Za-z0-9][A-Za-z0-9._-]{0,127}\z");
    static readonly Regex Device = new(@"\A(con|prn|aux|nul|com[0-9]|lpt[0-9])(\.|\z)",
        RegexOptions.IgnoreCase | RegexOptions.CultureInvariant);

    public static byte[] Read(Stream stream, long length, int limit)
    {
        if (length < 1 || length > limit) throw new InvalidDataException("文件为空或超过大小限制。");
        var bytes = new byte[(int)length];
        stream.ReadExactly(bytes);
        if (stream.ReadByte() != -1) throw new InvalidDataException("文件长度与声明不一致。");
        return bytes;
    }

    public static byte[] ReadFile(string path, int limit)
    {
        using var stream = File.OpenRead(path);
        return Read(stream, stream.Length, limit);
    }

    static void CheckNames(Dictionary<string, byte[]> data)
    {
        if (data.Count > 64 || data.Values.Sum(b => (long)b.Length) > MaxBytes)
            throw new InvalidDataException("主题超过 64 个文件或 12 MiB。");
        foreach (string key in data.Keys)
        {
            if (!SafeName.IsMatch(key) || key.EndsWith('.') || Device.IsMatch(key) ||
                !new[] { ".yaml", ".png", ".txt", ".md" }.Contains(Path.GetExtension(key).ToLowerInvariant()))
                throw new InvalidDataException("仅支持根目录中的 YAML、PNG 和说明文件：" + key);
        }
    }

    internal static Dictionary<string, byte[]> ReadArchive(string path, out string comment)
    {
        using var file = File.OpenRead(path);
        if (file.Length > MaxBytes) throw new InvalidDataException("主题包上限 12 MiB。");
        using var archive = new ZipArchive(file, ZipArchiveMode.Read);
        comment = archive.Comment;
        if (archive.Entries.Count > 64) throw new InvalidDataException("包内文件太多。");
        var data = new Dictionary<string, byte[]>(StringComparer.OrdinalIgnoreCase);
        int remaining = MaxBytes;
        foreach (var entry in archive.Entries)
        {
            using var input = entry.Open();
            int limit = entry.FullName.EndsWith(".yaml", StringComparison.OrdinalIgnoreCase) ? 65536 : 8388608;
            var bytes = Read(input, entry.Length, Math.Min(limit, remaining));
            remaining -= bytes.Length;
            if (!data.TryAdd(entry.FullName, bytes)) throw new InvalidDataException("包内文件重名。");
        }
        CheckNames(data);
        return data;
    }

    public static Skin Open(string path, bool local = false)
    {
        var data = ReadArchive(path, out var comment);
        var parsed = Run(data, -1);
        var skin = Skin.Restore(parsed.Fields, data);
        if (local) skin.Origin = SkinLibrary.Card.Read(comment).Origin;
        return skin;
    }

    public static void Save(Skin s, string path, bool local = false)
    {
        var data = s.Seal();
        string comment;
        using (var preview = Run(data, local ? 1 : -2, 300))
            comment = local ? SkinLibrary.Card.Create(s, preview.Image!) : "";
        var temp = path + "." + Guid.NewGuid().ToString("N") + ".tmp";
        try
        {
            using (var file = new FileStream(temp, FileMode.CreateNew, FileAccess.Write))
            using (var zip = new ZipArchive(file, ZipArchiveMode.Create))
            {
                // The library can list titles without decoding every skin. Never use this as an ID.
                if (local) zip.Comment = comment;
                foreach (var (name, bytes) in data)
                {
                    using var output = zip.CreateEntry(name, CompressionLevel.Optimal).Open();
                    output.Write(bytes);
                }
            }
            var copy = Open(temp);
            if (copy.Meta["id"] != s.Meta["id"] || copy.Layers.Count != s.Layers.Count)
                throw new InvalidDataException("回读校验失败，未替换原文件。");
            File.Move(temp, path, true);
        }
        finally { File.Delete(temp); }
    }

    internal sealed class Preview : IDisposable
    {
        public Dictionary<string, string> Fields = new();
        public BitmapSource? Image;
        public int Delay;
        internal IntPtr Handle;

        public void Dispose()
        {
            if (Handle != IntPtr.Zero) StudioClosePreview(Handle);
            Handle = IntPtr.Zero;
            Delay = 0;
        }

        internal void Receive(int w, int h, IntPtr data)
        {
            var bitmap = Image as WriteableBitmap ?? new WriteableBitmap(w, h, 96, 96, PixelFormats.Pbgra32, null);
            bitmap.WritePixels(new Int32Rect(0, 0, w, h), data, w * h * 4, w * 4);
            Image = bitmap;
        }

        public void Draw(long ms)
        {
            if (Handle == IntPtr.Zero) return;
            Delay = StudioFrame(Handle, ms, Receive);
            if (Delay < 0) throw new InvalidDataException("动效预览已暂停。");
        }
        public Rect Content, Frame;
        public List<(int Layer, Rect Bounds)> Hits = [];
    }

    delegate void Field([MarshalAs(UnmanagedType.LPUTF8Str)] string key,
                        [MarshalAs(UnmanagedType.LPUTF8Str)] string value);
    delegate void Box(int index, float x, float y, float width, float height);
    delegate void Pixels(int width, int height, IntPtr pixels);

    [DllImport("NovaPreview.dll", ExactSpelling = true, CharSet = CharSet.Unicode)]
    [DefaultDllImportSearchPaths(DllImportSearchPath.AssemblyDirectory | DllImportSearchPath.System32)]
    static extern int StudioOpenPreview(string folder, int mode, int width, float scale,
        Field field, Box rect, Pixels image, out IntPtr handle);

    [DllImport("NovaPreview.dll", ExactSpelling = true)]
    [DefaultDllImportSearchPaths(DllImportSearchPath.AssemblyDirectory | DllImportSearchPath.System32)]
    static extern int StudioFrame(IntPtr handle, long ms, Pixels image);

    [DllImport("NovaPreview.dll", ExactSpelling = true)]
    [DefaultDllImportSearchPaths(DllImportSearchPath.AssemblyDirectory | DllImportSearchPath.System32)]
    static extern void StudioClosePreview(IntPtr handle);

    public static Preview Run(Dictionary<string, byte[]> data, int mode, int width = 540, float scale = 1)
    {
        var folder = Directory.CreateTempSubdirectory("nova-studio-");
        try { return WriteAndCheck(data, folder.FullName, mode, width, scale); }
        finally { folder.Delete(true); }
    }

    internal static Preview WriteAndCheck(Dictionary<string, byte[]> data, string folder,
                                          int mode = -2, int width = 540, float scale = 1)
    {
        CheckNames(data);
        var result = new Preview();
        foreach (var (key, bytes) in data) File.WriteAllBytes(Path.Combine(folder, key), bytes);
        int ok = StudioOpenPreview(folder, mode, width, scale,
                (key, value) => result.Fields[key] = value,
                (index, x, y, w, h) =>
                {
                    var rect = new Rect(x, y, w, h);
                    if (index == -2) result.Frame = rect;
                    else if (index == -1) result.Content = rect;
                    else result.Hits.Add((index, rect));
                },
                result.Receive, out result.Handle);
        if (ok == 0) throw new InvalidDataException(result.Fields.GetValueOrDefault("error", "校验失败"));
        result.Delay = ok - 1;
        return result;
    }
}
