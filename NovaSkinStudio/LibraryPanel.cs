using System.Windows.Controls;

namespace NovaSkinStudio;

public partial class MainWindow
{
    readonly SkinLibrary library = new();
    string? editingId;
    string current = SkinLibrary.Default;

    void RefreshLibrary(string? selected = null)
    {
        current = SkinLibrary.Current;
        var items = library.List().ToList();
        LibraryList.ItemsSource = items;
        LibraryList.SelectedValue = selected ?? current;
        if (LibraryList.SelectedIndex < 0) LibraryList.SelectedIndex = 0;
        var active = items.Find(item => item.Id == current);
        string title = active?.Name ?? (SkinLibrary.Local(current) ? "本地快照" : "外观设置 · " + current);
        ActiveName.Text = "正在使用：" + title;
        ActiveName.ToolTip = ActiveName.Text;
        StopWork.IsEnabled = current != SkinLibrary.Default;
    }

    void SelectWork(object sender, SelectionChangedEventArgs e)
    {
        var item = LibraryList.SelectedItem as SkinLibrary.Entry;
        EditWork.IsEnabled = DeleteWork.IsEnabled = item != null && SkinLibrary.Local(item.Id);
        UseWork.IsEnabled = item != null && (item.Id != SkinLibrary.Default || current != item.Id);
        UseWork.Content = item != null && item.Id == current && SkinLibrary.Local(item.Id) ? "重新应用" : "应用";
    }

    void SaveLocal(object? sender, RoutedEventArgs? e) => SaveDocument(false);
    void ApplyDocument(object sender, RoutedEventArgs e) => SaveDocument(true);
    void SaveDocument(bool apply) => Guard(() =>
    {
        editingId = library.Save(doc, editingId, apply);
        dirty = false;
        Buttons();
        RefreshLibrary(editingId);
        Report(apply ? "已保存并应用：" + SkinName.Text : "已保存到我的皮肤，未改变当前输入法外观。");
    });

    void CopyWork()
    {
        var copy = doc.Copy();
        copy.Meta["id"] = "studio-" + Guid.NewGuid().ToString("N")[..8];
        copy.Meta["name"] += " · 副本";
        copy.Meta["version"] = "1.0.0";
        LoadSkin(copy, true);
    }

    void OpenWork(object sender, RoutedEventArgs e)
    {
        if (LibraryList.SelectedItem is SkinLibrary.Entry item && Discard())
            Guard(() => LoadSkin(library.Open(item.Id), id: item.Id));
    }

    void ApplyWork(object sender, RoutedEventArgs e)
    {
        if (LibraryList.SelectedItem is SkinLibrary.Entry item) SwitchTo(item.Id);
    }

    void RestoreDefault(object sender, RoutedEventArgs e) => SwitchTo(SkinLibrary.Default);
    void SwitchTo(string id) => Guard(() =>
    {
        library.Apply(id);
        RefreshLibrary(id);
        Report(ActiveName.Text);
    });

    void RemoveWork(object sender, RoutedEventArgs e) => Guard(() =>
    {
        if (LibraryList.SelectedItem is not SkinLibrary.Entry item || !SkinLibrary.Local(item.Id)) return;
        var prompt = $"删除本地作品「{item.Name}」？";
        if (item.Id == SkinLibrary.Current) prompt += "将先切回默认皮肤。";
        if (MessageBox.Show(this, prompt, "我的皮肤", MessageBoxButton.YesNo, MessageBoxImage.Question,
                            MessageBoxResult.No) != MessageBoxResult.Yes) return;
        try { library.Delete(item.Id); }
        finally { RefreshLibrary(); }
        if (editingId == item.Id)
        {
            editingId = null;
            dirty = true;
            Buttons();
        }
        Report("已从我的皮肤删除：" + item.Name);
    });
}
