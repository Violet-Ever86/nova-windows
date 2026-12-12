#if STUDIO_TEST
using Microsoft.Win32;
using System.Runtime.InteropServices;

namespace NovaSkinStudio;

// Redirect HKCU for the whole test process, including the unmanaged theme reader.
internal sealed class TestProfile : IDisposable
{
    [DllImport("advapi32.dll")]
    static extern int RegOverridePredefKey(IntPtr key, IntPtr replacement);
    static readonly IntPtr HKCU = new(unchecked((int)0x80000001));
    readonly string name = @"Software\NovaStudioTest-" + Guid.NewGuid().ToString("N");
    readonly DirectoryInfo folder = Directory.CreateTempSubdirectory("nova-library-");
    readonly RegistryKey hive;

    public TestProfile()
    {
        hive = Registry.CurrentUser.CreateSubKey(name);
        using var nova = hive.CreateSubKey(@"Software\Nova");
        nova.SetValue("RimeUserDir", folder.FullName);
        nova.SetValue("NovaThemeLight", "day-test");
        nova.SetValue("NovaThemeDark", "night-test");
        if (RegOverridePredefKey(HKCU, hive.Handle.DangerousGetHandle()) != 0 ||
            !Equals(Registry.GetValue(@"HKEY_CURRENT_USER\Software\Nova", "RimeUserDir", null), folder.FullName))
            throw new InvalidOperationException("Could not isolate test preferences");
    }

    public void Dispose()
    {
        if (RegOverridePredefKey(HKCU, IntPtr.Zero) != 0) throw new InvalidOperationException("HKCU restore");
        hive.Dispose();
        Registry.CurrentUser.DeleteSubKeyTree(name);
        folder.Delete(true);
    }
}

public partial class MainWindow
{
    void TestLibrary()
    {
        string Read(string key) => Registry.GetValue(@"HKEY_CURRENT_USER\Software\Nova", key, null) as string ?? "";
        string PathNow() => Read("NovaThemePath");
        RefreshLibrary();
        Check(current == SkinLibrary.Default && LibraryList.Items.Count == 1 && !DeleteWork.IsEnabled &&
              !EditWork.IsEnabled && !StopWork.IsEnabled && !UseWork.IsEnabled, "Default protected");
        var first = Skin.Example();
        var a = library.Save(first, null, false);
        var b = library.Save(first.Copy(), null, false);
        Check(a != b && library.List().Count() == 3 && SkinLibrary.Current == SkinLibrary.Default,
              "Independent local identity; save must not switch");
        Reject(() => library.Delete(SkinLibrary.Default));
        Reject(() => library.Save(first, SkinLibrary.Default, false));
        Reject(() => library.Apply("studio:../outside"));
        library.Apply(a);
        string before = PathNow();
        Check(SkinLibrary.Current == a && File.Exists(before), "Apply first");
        library.Apply(b);
        var reopened = new SkinLibrary();
        Check(SkinLibrary.Current == b && reopened.Open(b).Meta["name"] == first.Meta["name"] &&
              PathNow() != before && !File.Exists(before), "Exclusive switch and reopen");
        before = PathNow();
        var changed = first.Copy();
        changed.Assets["spark.png"] = first.Assets[first.Frame];
        reopened.Save(changed, b, true);
        Check(SkinLibrary.Current == b && PathNow() != before &&
              File.ReadAllBytes(Path.Combine(Path.GetDirectoryName(PathNow())!, "spark.png"))
                  .SequenceEqual(first.Assets[first.Frame]), "Reapply changed image");
        before = PathNow();
        changed.Slice[0] = 999;
        Reject(() => reopened.Save(changed, b, true));
        Check(PathNow() == before && File.Exists(before) && reopened.Open(b).Slice[0] != 999, "Invalid edit");
        // Simulate a profile change after the editor opened. The native resolver must
        // reject this stale target, and the archive swap must be rolled back too.
        const string settings = @"HKEY_CURRENT_USER\Software\Nova";
        string user = Read("RimeUserDir");
        var conflict = first.Copy();
        conflict.Meta["name"] = "Changed title";
        Registry.SetValue(settings, "RimeUserDir", Path.Combine(user, "other"));
        try { Reject(() => reopened.Save(conflict, b, true)); }
        finally { Registry.SetValue(settings, "RimeUserDir", user); }
        Check(PathNow() == before && File.Exists(before) && reopened.Open(b).Meta["name"] == first.Meta["name"],
              "Native rejection must preserve the old selection and saved document");
        reopened.Apply(SkinLibrary.Default);
        Check(SkinLibrary.Current == SkinLibrary.Default && PathNow() == "" &&
              Read("NovaThemeLight") == "day-test" && Read("NovaThemeDark") == "night-test", "Restore auto");
        reopened.Apply(b);
        reopened.Delete(a);
        Check(SkinLibrary.Current == b, "Deleting an inactive work");
        reopened.Delete(b);
        Check(SkinLibrary.Current == SkinLibrary.Default && reopened.List().Count() == 1, "Delete active");
        RefreshLibrary();
        Console.WriteLine("PASS: isolated studio library, exclusive selection, reopen, image revision, rejection, default");
    }
}
#endif
