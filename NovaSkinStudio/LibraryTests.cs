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
        var card = library.List().Single(x => x.Id == a);
        Check(card.Cover != null && card.Detail.Contains("1.0.0") && library.Open(a).Origin == first.Origin, "Library card");
        TestLibrarySelection(first, a);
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
        reopened.Save(changed, b, false);
        Check(reopened.List().Single(x => x.Id == b).Pending && PathNow() == before, "Pending snapshot");
        reopened.Save(changed, b, true);
        Check(!reopened.List().Single(x => x.Id == b).Pending, "Applied snapshot");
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

    void TestLibrarySelection(Skin first, string a)
    {
        var other = first.Copy();
        other.Meta["name"] = "单侧装饰";
        other.Layers.RemoveAt(1);
        var b = library.Save(other, null, false);
        RefreshLibrary();
        LibraryList.SelectedValue = a;
        Check(editingId == a && SkinName.Text == first.Meta["name"] && preview?.Hits.Count == 2,
              "Selecting the first work should load its preview");
        UseWork.RaiseEvent(new RoutedEventArgs(System.Windows.Controls.Button.ClickEvent));
        Check(current == a && SkinLibrary.Current == a, "Apply first selection");
        page = 1;
        Refresh();
        LibraryList.SelectedValue = b;
        Check(editingId == b && SkinName.Text == other.Meta["name"] && Layers.Items.Count == 2 &&
              page == FramePage && preview?.Hits.Count == 1 && SkinLibrary.Current == a,
              "Selection changes the editor and preview, not the active skin");
        var shown = doc;
        UseWork.RaiseEvent(new RoutedEventArgs(System.Windows.Controls.Button.ClickEvent));
        Check(SkinLibrary.Current == b && ReferenceEquals(shown, doc) && editingId == b &&
              Equals(LibraryList.SelectedValue, b) && preview?.Hits.Count == 1,
              "Applying must not replace the selected document during list refresh");
        LibraryList.SelectedValue = SkinLibrary.Default;
        Check(!EditorActions.IsEnabled && EditorView.Visibility == Visibility.Collapsed &&
              DefaultView.Visibility == Visibility.Visible && SkinLibrary.Current == b,
              "Default hides the old editor without applying");
        LibraryList.SelectedValue = a;
        Check(EditorActions.IsEnabled && editingId == a && preview?.Hits.Count == 2,
              "Return from default to a saved work");
        Edit(() => doc.Meta["name"] = "编辑中", false);
        RefreshLibrary();
        Check(dirty && SkinName.Text == "编辑中" && Equals(LibraryList.SelectedValue, a),
              "A programmatic refresh must preserve the current draft");
        UseWork.RaiseEvent(new RoutedEventArgs(System.Windows.Controls.Button.ClickEvent));
        Check(dirty && SkinLibrary.Current == a && SkinName.Text == "编辑中" &&
              library.Open(a).Meta["name"] == first.Meta["name"], "Apply saved without overwriting the draft");
        ApplyDraft.RaiseEvent(new RoutedEventArgs(System.Windows.Controls.Button.ClickEvent));
        Check(!dirty && SkinLibrary.Current == a && library.Open(a).Meta["name"] == "编辑中" &&
              !library.List().Single(x => x.Id == a).Pending,
              "Save and apply current draft");
        library.Save(first, a, true);
        LoadSkin(first);
        Check(LibraryList.SelectedIndex == -1 && !UseWork.IsEnabled, "New draft detaches from the list");
        library.Delete(b);
        RefreshLibrary();
        Console.WriteLine("PASS: WPF selection, live preview, apply, default, draft preservation");
    }
}
#endif
