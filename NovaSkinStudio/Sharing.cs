using System.Windows.Controls;

namespace NovaSkinStudio;

public partial class MainWindow
{
    // The editable archive can contain notes and unused assets. Share only what
    // the renderer references; never carry arbitrary ZIP attachments forward.
    static Skin ShareCopy(Skin source)
    {
        var share = source.Copy();
        share.Assets.Clear();
        foreach (var name in source.Layers.Select(x => x["image"]).Append(source.Frame).Distinct())
        {
            share.Assets[name] = source.Assets[name];
            foreach (string suffix in new[] { ".motion.txt", ".atlas.png" })
                if (source.Assets.TryGetValue(name + suffix, out var bytes)) share.Assets[name + suffix] = bytes;
        }
        return share;
    }

    bool ReviewShare(Skin share)
    {
        var data = share.Seal();
        using var cover = Packages.Run(data, 1, 440);
        var panel = new DockPanel { Margin = new Thickness(22) };
        var dialog = new Window
        {
            Owner = this, WindowStartupLocation = WindowStartupLocation.CenterOwner,
            Title = "导出皮肤", Width = 510, Height = 530, MinWidth = 390, MinHeight = 400,
            Content = panel, FontFamily = FontFamily, FontSize = FontSize, Background = Brushes.White
        };
        void Line(string text, bool title = false)
        {
            var block = new TextBlock { Text = text, TextWrapping = TextWrapping.Wrap,
                FontSize = title ? 17 : 13, FontWeight = title ? FontWeights.SemiBold : FontWeights.Normal,
                Margin = new Thickness(0, 2, 0, 6) };
            DockPanel.SetDock(block, Dock.Top);
            panel.Children.Add(block);
        }
        Line(share.Meta["name"] + "   ·   " + share.Meta["version"], true);
        Line("作者：" + share.Meta.GetValueOrDefault("author", "未填写"));
        Line("许可：" + share.Meta.GetValueOrDefault("license", "未填写"));
        var image = new Image { Source = cover.Image, Height = 110, StretchDirection = StretchDirection.DownOnly,
            Margin = new Thickness(0, 4, 0, 12) };
        DockPanel.SetDock(image, Dock.Top);
        panel.Children.Add(image);
        Line($"分享清单   ·   {data.Count} 个文件，{data.Values.Sum(b => b.Length) / 1024d:F1} KiB");
        var actions = new StackPanel { Orientation = Orientation.Horizontal, HorizontalAlignment = HorizontalAlignment.Right,
            Margin = new Thickness(0, 14, 0, 0) };
        DockPanel.SetDock(actions, Dock.Bottom);
        var cancel = new Button { Content = "取消", IsCancel = true, Style = (Style)FindResource(typeof(Button)) };
        var save = new Button { Content = "导出到本机", Background = (Brush)FindResource("Accent"),
            Foreground = Brushes.White, Style = cancel.Style };
        save.Click += (_, _) => dialog.DialogResult = true;
        actions.Children.Add(cancel);
        actions.Children.Add(save);
        panel.Children.Add(actions);
        var list = new ListBox { ItemsSource = data.OrderBy(kv => kv.Key).Select(kv =>
            $"{kv.Key}    ·    {kv.Value.Length:N0} B") };
        panel.Children.Add(list);
        return dialog.ShowDialog() == true;
    }
}
