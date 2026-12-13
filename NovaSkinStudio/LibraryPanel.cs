using System.Windows.Controls;

namespace NovaSkinStudio;

public partial class MainWindow
{
    readonly SkinLibrary library = new();
    string? editingId;
    string current = SkinLibrary.Default;
    bool syncingLibrary;

    // Rebinding a ComboBox raises SelectionChanged too. Only user choices replace the draft.
    void SyncSelection(string? selected, List<SkinLibrary.Entry>? items = null)
    {
        syncingLibrary = true;
        try
        {
            if (items != null) LibraryList.ItemsSource = items;
            LibraryList.SelectedItem = LibraryList.Items.OfType<SkinLibrary.Entry>().FirstOrDefault(x => x.Id == selected);
        }
        finally { syncingLibrary = false; }
        LibraryButtons();
    }

    string? ViewedId => DefaultView.Visibility == Visibility.Visible ? SkinLibrary.Default : editingId;

    void RefreshLibrary()
    {
        current = SkinLibrary.Current;
        var items = library.List().ToList();
        SyncSelection(ViewedId, items);
        var active = items.Find(item => item.Id == current);
        string title = active?.Name ?? (SkinLibrary.Local(current) ? "本地快照" : "外观设置 · " + current);
        ActiveName.Text = active?.Pending == true ? "修改未应用 · 正在使用旧版：" + title : "正在使用：" + title;
        ActiveName.ToolTip = ActiveName.Text;
        StopWork.IsEnabled = current != SkinLibrary.Default;
    }

    void LibraryButtons()
    {
        var item = LibraryList.SelectedItem as SkinLibrary.Entry;
        CopyWorkButton.IsEnabled = EditWork.IsEnabled = DeleteWork.IsEnabled = item != null && SkinLibrary.Local(item.Id);
        UseWork.IsEnabled = item != null && (item.Id != SkinLibrary.Default || current != item.Id);
        bool useDefault = item?.Id == SkinLibrary.Default;
        UseWork.Content = useDefault ? "应用默认" : "应用已存版";
        UseWork.ToolTip = useDefault ? "恢复跟随系统的默认外观。" : "只切换到已保存的版本，保留当前草稿。要使用草稿，请点「保存并应用」。";
    }

    void ShowDefault(bool show)
    {
        DefaultView.Visibility = show ? Visibility.Visible : Visibility.Collapsed;
        EditorView.Visibility = show ? Visibility.Collapsed : Visibility.Visible;
        EditorActions.IsEnabled = !show;
        if (!show) return;
        timer.Stop();
        ClosePreview();
        editingId = null;
        dirty = false;
        undo.Clear();
        redo.Clear();
        Title = "默认   —   星语皮肤工坊";
        Report("默认 · 跟随系统");
    }

    void SelectWork(object sender, SelectionChangedEventArgs e)
    {
        if (syncingLibrary || LibraryList.SelectedItem is not SkinLibrary.Entry item) return;
        Guard(() => ViewWork(item.Id));
    }

    void ViewWork(string id)
    {
        try
        {
            if (!Discard()) return;
            if (id == SkinLibrary.Default) ShowDefault(true);
            else LoadSkin(library.Open(id), id: id);
        }
        finally
        {
            // Cancellation or a bad archive leaves the previous document selected.
            SyncSelection(ViewedId);
        }
    }

    void SaveLocal(object? sender, RoutedEventArgs? e) => SaveDocument(false);
    void ApplyDocument(object sender, RoutedEventArgs e) => SaveDocument(true);
    void SaveDocument(bool apply) => Guard(() =>
    {
        editingId = library.Save(doc, editingId, apply);
        dirty = false;
        Buttons();
        RefreshLibrary();
        Report(apply ? "已保存并应用：" + SkinName.Text : "已保存到我的皮肤，未改变当前输入法外观。");
    });

    void CopySelected(object sender, RoutedEventArgs e) => Guard(CopyWork);

    void CopyWork()
    {
        var copy = doc.Copy();
        copy.Meta["id"] = "studio-" + Guid.NewGuid().ToString("N")[..8];
        copy.Meta["name"] += " · 副本";
        copy.Meta["version"] = "1.0.0";
        copy.Origin = "作品副本";
        LoadSkin(copy, true);
    }

    void OpenWork(object sender, RoutedEventArgs e)
    {
        if (LibraryList.SelectedItem is SkinLibrary.Entry item) Guard(() => ViewWork(item.Id));
    }

    void ApplyWork(object sender, RoutedEventArgs e)
    {
        if (LibraryList.SelectedItem is SkinLibrary.Entry item) SwitchTo(item.Id);
    }

    void RestoreDefault(object sender, RoutedEventArgs e) => SwitchTo(SkinLibrary.Default);
    void SwitchTo(string id) => Guard(() =>
    {
        library.Apply(id);
        if (id == SkinLibrary.Default && !dirty) ShowDefault(true);
        RefreshLibrary();
        Report(ActiveName.Text);
    });

    void RemoveWork(object sender, RoutedEventArgs e) => Guard(() =>
    {
        if (LibraryList.SelectedItem is not SkinLibrary.Entry item || !SkinLibrary.Local(item.Id)) return;
        var prompt = $"删除本地作品「{item.Name}」？";
        if (item.Id == SkinLibrary.Current) prompt += "将先切回默认皮肤。";
        if (MessageBox.Show(this, prompt, "我的皮肤", MessageBoxButton.YesNo, MessageBoxImage.Question,
                            MessageBoxResult.No) != MessageBoxResult.Yes) return;
        try
        {
            library.Delete(item.Id);
            if (editingId == item.Id)
            {
                editingId = null;
                dirty = true;
                Buttons();
            }
        }
        finally { RefreshLibrary(); }
        Report("已从我的皮肤删除：" + item.Name);
    });
}
