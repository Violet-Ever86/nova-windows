using Microsoft.Win32;
using System.Windows.Controls;
using System.Windows.Input;
using System.Windows.Threading;

namespace NovaSkinStudio;

public partial class MainWindow : Window
{
    readonly Dictionary<string, string>? template;
    readonly List<Importer> importers;
    Skin doc;
    const int FramePage = -1, MetaPage = -2, TextPage = -3, ShapeSettings = -4;
    int page = FramePage;
    bool refreshing, dirty;
    readonly List<(Skin Doc, int Page)> undo = [], redo = [];
    readonly DispatcherTimer timer = new() { Interval = TimeSpan.FromMilliseconds(42) };
    static readonly string[] sides = ["left", "top", "right", "bottom"];
    static readonly string[] edges = ["左", "上", "右", "下"];

    internal MainWindow(Dictionary<string, string>? studio, List<Importer> enabled)
    {
        template = studio;
        importers = enabled;
        doc = Skin.Example(studio);
        InitializeComponent();
        if (importers.Count == 0)
            ExtensionsBtn.ToolTip = "可在 Nova 插件市场安装并启用皮肤导入插件";
        timer.Tick += (_, _) => Render();
        playback.Tick += (_, _) => DrawMotion();
        StateChanged += (_, _) => UpdatePlayback();
        EditorView.IsVisibleChanged += (_, _) => UpdatePlayback();
        Closed += (_, _) => ClosePreview();
        Sample.SelectionChanged += (_, _) => Schedule();
        Scale.SelectionChanged += (_, _) => Schedule();
        Limit.ValueChanged += (_, _) => Schedule();
        Guides.Click += (_, _) => Schedule();
        Fit.Click += (_, _) => Schedule();
        Viewport.SizeChanged += (_, _) => Schedule();
        DpiChanged += (_, _) => Schedule();
        GridEditor.SizeChanged += (_, _) => DrawSlices();
        Loaded += (_, _) =>
        {
            Refresh();
            Guard(() =>
            {
                RefreshLibrary();
                if (SkinLibrary.Local(current) && LibraryList.Items.OfType<SkinLibrary.Entry>().Any(x => x.Id == current))
                    ViewWork(current);
            });
        };
        Activated += (_, _) =>
        {
            if (IsLoaded && current != SkinLibrary.Current) Guard(() => RefreshLibrary());
        };
        Closing += (_, e) =>
        {
            if (Keyboard.FocusedElement is TextBox) ExtensionsBtn.Focus();
            if (!Discard()) e.Cancel = true;
            else timer.Stop();
        };
        SetupDrag();
    }

    bool Discard() => !dirty || MessageBox.Show(this, "有未保存的修改，确定放弃？",
        "星语皮肤工坊", MessageBoxButton.YesNo, MessageBoxImage.Question,
        MessageBoxResult.No) == MessageBoxResult.Yes;

    void Report(string text, bool error = false)
    {
        Status.Text = text;
        Status.ToolTip = text;
        Status.Foreground = error ? Brushes.Firebrick : (Brush)FindResource("Muted");
    }

    void Guard(Action task)
    {
        try { task(); }
        catch (Exception e)
        {
            Report(e.Message, true);
            MessageBox.Show(this, e.Message, "星语皮肤工坊", MessageBoxButton.OK, MessageBoxImage.Warning);
        }
    }

    void Remember()
    {
        undo.Add((doc.Copy(), page));
        // Repeated parameter edits share images. Bound history for frame swaps too.
        while (undo.Count > 60 ||
               undo.SelectMany(item => item.Doc.Assets.Values).Distinct().Sum(x => x.LongLength) > 64L << 20)
            undo.RemoveAt(0);
        redo.Clear();
        dirty = true;
    }

    void Edit(Action change, bool rebuild = true)
    {
        Remember();
        change();
        if (rebuild) Refresh();
        else { Buttons(); Schedule(); }
    }

    void Step(List<(Skin Doc, int Page)> from, List<(Skin Doc, int Page)> to)
    {
        if (from.Count == 0) return;
        to.Add((doc, page));
        (doc, page) = from[^1];
        from.RemoveAt(from.Count - 1);
        dirty = true;
        Refresh();
    }

    void Undo(object? sender, RoutedEventArgs? e) => Step(undo, redo);
    void Redo(object? sender, RoutedEventArgs? e) => Step(redo, undo);
    void Shortcut(object sender, KeyEventArgs e)
    {
        if (adjustment != null)
        {
            if (e.Key == Key.Escape) EndAdjustment(false);
            e.Handled = true;
            return;
        }
        if (drag != null) { e.Handled = true; return; }
        if (Keyboard.Modifiers != ModifierKeys.Control || e.Key is not (Key.S or Key.O or Key.Z or Key.Y))
            return;
        if (Keyboard.FocusedElement is TextBox && e.Key is Key.Z or Key.Y) return;
        if (!EditorActions.IsEnabled && e.Key != Key.O) return;
        e.Handled = true;
        ExtensionsBtn.Focus();
        switch (e.Key)
        {
            case Key.S: SaveLocal(null, null); break;
            case Key.O: Open(null, null); break;
            case Key.Z: Undo(null, null); break;
            case Key.Y: Redo(null, null); break;
        }
    }

    void LoadSkin(Skin skin, bool modified = false, string? id = null)
    {
        Packages.Run(skin.Seal(), -2);
        ShowDefault(false);
        doc = skin;
        editingId = id;
        if (id == null) SyncSelection(null);
        page = FramePage;
        undo.Clear();
        redo.Clear();
        dirty = modified;
        Refresh();
        if (id != null) Render();
    }

    internal void OpenPath(string path) => Guard(() => LoadSkin(Packages.Open(path), true));
    void New(object sender, RoutedEventArgs e)
    {
        if (Discard()) Guard(() => LoadSkin(Skin.Example(template)));
    }

    void Open(object? sender, RoutedEventArgs? e)
    {
        var dialog = new OpenFileDialog { Filter = "Nova 图片皮肤|*.novaplugin;*.novaskin" };
        if (dialog.ShowDialog(this) == true && Discard()) OpenPath(dialog.FileName);
    }

    void Export(object? sender, RoutedEventArgs? e) => Guard(() =>
    {
        var share = ShareCopy(doc);
        if (!ReviewShare(share)) return;
        var dialog = new SaveFileDialog
        {
            Filter = "工坊分享包|*.novaskin|兼容主题包|*.novaplugin", DefaultExt = ".novaskin",
            FileName = share.Meta["id"]
        };
        if (dialog.ShowDialog(this) != true) return;
        Packages.Save(share, dialog.FileName);
        Report("已导出并通过原生回读校验 · " + dialog.FileName);
    });

    void Buttons()
    {
        UndoBtn.IsEnabled = undo.Count > 0;
        RedoBtn.IsEnabled = redo.Count > 0;
        AddBtn.IsEnabled = doc.Layers.Count < 16;
        CopyBtn.IsEnabled = page >= 0 && AddBtn.IsEnabled;
        UpBtn.IsEnabled = page > 0;
        DownBtn.IsEnabled = page >= 0 && page + 1 < doc.Layers.Count;
        RemoveBtn.IsEnabled = page >= 0;
        SkinName.Text = doc.Meta["name"];
        EditingLabel.Text = dirty ? "正在编辑 · 未保存" : editingId == null ? "工坊示例" : "正在编辑 · 已保存";
        Title = $"{(dirty ? "• " : "")}{SkinName.Text}   —   星语皮肤工坊";
    }

    void Refresh()
    {
        refreshing = true;
        Layers.Items.Clear();
        Layers.Items.Add("▦    框体与留白");
        for (int i = 0; i < doc.Layers.Count; ++i)
        {
            var layer = doc.Layers[i];
            string edge = edges[Array.IndexOf(sides, layer["side"])];
            Layers.Items.Add(new TextBlock
            {
                Text = $"{i + 1:00}    {edge}侧 · {layer["image"]}",
                TextTrimming = TextTrimming.CharacterEllipsis, ToolTip = layer["image"]
            });
        }
        Layers.SelectedIndex = Math.Max(-1, page + 1);
        if (page >= 0) Layers.ScrollIntoView(Layers.SelectedItem);
        Buttons();
        Inspect();
        refreshing = false;
        DrawSlices();
        Schedule();
    }

    void SelectLayer(object sender, SelectionChangedEventArgs e)
    {
        if (refreshing || Layers.SelectedIndex < 0) return;
        page = Layers.SelectedIndex - 1;
        Buttons();
        Inspect();
        Schedule();
    }

    void Info(object sender, RoutedEventArgs e) { page = MetaPage; Refresh(); }
    void StylePage(object sender, RoutedEventArgs e) { page = TextPage; Refresh(); }
    void ShapePage(object sender, RoutedEventArgs e) { page = ShapeSettings; Refresh(); }
    void Frame(object sender, RoutedEventArgs e) => ChooseImage(FramePage);
    void Add(object sender, RoutedEventArgs e) => ChooseImage(doc.Layers.Count);

    void EditArtwork(bool rebuild) => Guard(() =>
    {
        var dialog = new ArtworkWindow(this, doc, rebuild);
        if (dialog.ShowDialog() == true) CommitArtwork(dialog.Result!);
    });

    void CommitArtwork(Skin result)
    {
        Edit(() => doc = result);
        Render();
    }

    void ChooseImage(int index) => Guard(() =>
    {
        var dialog = new OpenFileDialog { Filter = "皮肤图片（PNG、GIF）|*.png;*.gif" };
        if (dialog.ShowDialog(this) != true) return;
        var bytes = Packages.ReadFile(dialog.FileName, 8 << 20);
        ImportImage(index, bytes);
    });

    void ImportImage(int index, byte[] bytes)
    {
        string key = "art-" + Guid.NewGuid().ToString("N")[..10] + ".png";
        var next = doc.Copy();
        if (bytes.AsSpan().StartsWith("GIF"u8))
            foreach (var asset in GifImport.Decode(bytes, key)) next.Assets.Add(asset.Key, asset.Value);
        else next.Assets.Add(key, bytes);
        var png = Pictures.Decode(next.Assets[key]);
        int w = png.PixelWidth, h = png.PixelHeight;
        if (index == FramePage)
        {
            string old = next.Frame;
            next.Frame = key;
            next.Slice = [w / 3, h / 3, w / 3, h / 3];
            next.Prune(old);
        }
        else
        {
            int width = Math.Min(w, Math.Min(160, 512 * w / h));
            if (width < 1) throw new InvalidDataException("装饰过高，请先裁剪图片。");
            if (index == next.Layers.Count) next.Layers.Add(Skin.Layer(key, "right", width));
            else
            {
                var item = next.Layers[index];
                string old = item["image"];
                item["image"] = key;
                item["width"] = $"{width}";
                next.Prune(old);
            }
        }
        Packages.Run(next.Seal(), -2);
        Edit(() => { doc = next; page = index; });
    }

    void MoveUp(object sender, RoutedEventArgs e) => Move(-1);
    void MoveDown(object sender, RoutedEventArgs e) => Move(1);
    void Move(int by) => Edit(() =>
    {
        var list = doc.Layers;
        (list[page], list[page + by]) = (list[page + by], list[page]);
        page += by;
    });
    void Duplicate(object sender, RoutedEventArgs e) => Edit(() =>
    {
        var copy = new Dictionary<string, string>(doc.Layers[page]);
        copy["x"] = Math.Min(512, int.Parse(copy["x"]) + 10).ToString();
        doc.Layers.Insert(++page, copy);
    });
    void Remove(object sender, RoutedEventArgs e) => Edit(() =>
    {
        string old = doc.Layers[page]["image"];
        doc.Layers.RemoveAt(page);
        doc.Prune(old);
        page = Math.Min(page, doc.Layers.Count - 1);
    });
}
