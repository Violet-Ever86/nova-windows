using Microsoft.Win32;
using System.IO.Compression;
using System.Runtime.InteropServices;

namespace NovaSkinStudio;

// Saved documents and the last applied snapshot have independent lifetimes.
// Only the native theme selection is authoritative; never persist a second active flag.
internal sealed class SkinLibrary
{
    internal const string Default = "auto";
    const string Prefix = "studio:";
    readonly string root;
    string Snapshots => Path.Combine(root, "active");

    [DllImport("NovaPreview.dll", ExactSpelling = true, CharSet = CharSet.Unicode)]
    [DefaultDllImportSearchPaths(DllImportSearchPath.AssemblyDirectory | DllImportSearchPath.System32)]
    static extern int StudioSelectTheme(string id, string path);

    static string Preference(string name) =>
        Registry.GetValue(@"HKEY_CURRENT_USER\Software\Nova", name, null) as string ?? "";

    public SkinLibrary()
    {
        string user = Preference("RimeUserDir");
        if (user.Length == 0)
            user = Path.Combine(Environment.GetFolderPath(Environment.SpecialFolder.ApplicationData), "Nova");
        root = Path.Combine(user, "studio-skins");
    }

    internal static string Current => Preference("NovaTheme") is { Length: > 0 } id ? id : Default;
    static bool Key(string s) => Guid.TryParseExact(s, "N", out var guid) && guid.ToString("N") == s;
    internal static bool Local(string id) => id.StartsWith(Prefix, StringComparison.Ordinal) && Key(id[Prefix.Length..]);
    string Archive(string id)
    {
        if (!Local(id)) throw new InvalidDataException("请选择本地作品。");
        return Path.Combine(root, id[Prefix.Length..] + ".novaskin");
    }

    internal record Entry(string Id, string Name);
    public IEnumerable<Entry> List()
    {
        yield return new(Default, "默认");
        if (!Directory.Exists(root)) yield break;
        foreach (var path in Directory.EnumerateFiles(root, "*.novaskin").Order())
        {
            string key = Path.GetFileNameWithoutExtension(path);
            if (!Key(key)) continue;
            string title;
            try
            {
                using var stream = File.OpenRead(path);
                if (stream.Length > 12 << 20) throw new InvalidDataException();
                using var zip = new ZipArchive(stream, ZipArchiveMode.Read);
                title = zip.Comment;
                if (string.IsNullOrWhiteSpace(title)) title = "未命名";
            }
            catch (Exception ex) when (ex is InvalidDataException or IOException or UnauthorizedAccessException)
            {
                title = "无法读取";
            }
            yield return new(Prefix + key, title + "  ·  " + key[..6]);
        }
    }

    public Skin Open(string id) => Packages.Open(Archive(id));

    public string Save(Skin skin, string? id, bool apply)
    {
        id ??= Prefix + Guid.NewGuid().ToString("N");
        var target = Archive(id);
        Directory.CreateDirectory(root);
        if (!apply)
        {
            Packages.Save(skin, target, local: true);
            return id;
        }

        // Publish the verified archive first, but retain the previous revision until
        // the native reader has resolved the new selection to its actual theme.yaml.
        string temp = target + "." + Guid.NewGuid().ToString("N");
        string backup = temp + ".bak";
        try
        {
            Packages.Save(skin, temp, local: true);
            bool replacing = File.Exists(target);
            if (replacing) File.Replace(temp, target, backup);
            else File.Move(temp, target);
            try { Apply(id); }
            catch
            {
                if (replacing) File.Move(backup, target, true);
                else File.Delete(target);
                throw;
            }
            try { File.Delete(backup); }
            catch (IOException) { /* A stale backup does not invalidate the selection. */ }
            catch (UnauthorizedAccessException) { }
            return id;
        }
        finally { File.Delete(temp); }
    }

    public void Apply(string id)
    {
        string previous = Preference("NovaThemePath");
        string path = "";
        string? next = null;
        try
        {
            if (id != Default)
            {
                var skin = Open(id);
                string folder = Path.Combine(Snapshots, id[Prefix.Length..] + "-" + Guid.NewGuid().ToString("N"));
                Directory.CreateDirectory(folder);
                next = folder;
                Packages.WriteAndCheck(skin.Seal(), folder);
                path = Path.Combine(folder, "theme.yaml");
            }
            if (StudioSelectTheme(id, path) != 1)
                throw new InvalidDataException("未能切换皮肤，请检查主题目录和设置权限。");
        }
        catch
        {
            if (next != null) Retire(next);
            throw;
        }
        if (Path.GetFileName(previous) == "theme.yaml" && Path.GetDirectoryName(previous) is string old)
            Retire(old);
    }

    public void Delete(string id)
    {
        var path = Archive(id);
        if (Current == id) Apply(Default);
        File.Delete(path);
    }

    // Never follow an arbitrary registry path or recursively delete a directory.
    void Retire(string folder)
    {
        try
        {
            var name = Path.GetFileName(folder);
            if (name.Length != 65 || name[32] != '-' || !Key(name[..32]) || !Key(name[33..]) ||
                folder != Path.Combine(Snapshots, name) || !Directory.Exists(folder) ||
                (File.GetAttributes(folder) & FileAttributes.ReparsePoint) != 0 ||
                Preference("NovaThemePath") == Path.Combine(folder, "theme.yaml")) return;
            foreach (var file in Directory.EnumerateFiles(folder)) File.Delete(file);
            Directory.Delete(folder);
        }
        catch (IOException) { /* A reader may still hold the previous snapshot. */ }
        catch (UnauthorizedAccessException) { }
    }
}
