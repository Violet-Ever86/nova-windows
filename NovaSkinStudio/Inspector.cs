using System.Globalization;
using System.Text.RegularExpressions;
using System.Windows.Controls;
using System.Windows.Input;
using Values = System.Collections.Generic.Dictionary<string, string>;

namespace NovaSkinStudio;

public partial class MainWindow
{
    void Hint(string text) => Inspector.Children.Add(new TextBlock
    {
        Text = text, TextWrapping = TextWrapping.Wrap, Foreground = (Brush)FindResource("Muted"),
        FontSize = 12, LineHeight = 20, Margin = new Thickness(0, 5, 0, 13)
    });

    void Row(string label, UIElement editor)
    {
        var row = new DockPanel { Margin = new Thickness(0, 0, 0, 8) };
        row.Children.Add(new TextBlock { Text = label, Width = 80, VerticalAlignment = VerticalAlignment.Center });
        row.Children.Add(editor);
        Inspector.Children.Add(row);
    }

    static Button ActionButton(string text, Action action)
    {
        var b = new Button { Content = text, Padding = new Thickness(8, 4, 8, 4) };
        b.Click += (_, _) => action();
        return b;
    }

    void Input(string label, string value, Action<string> apply, Func<string, bool>? check = null,
               string error = "不能为空，且不能包含双引号、反斜线或控制字符。")
    {
        var box = new TextBox { Text = value, ToolTip = value, MaxLength = 256 };
        box.LostKeyboardFocus += (_, _) =>
        {
            var v = box.Text.Trim();
            if (v == value || !box.IsLoaded) return;
            if (v.Contains('"') || v.Contains('\\') || v.Any(char.IsControl) || !(check?.Invoke(v) ?? v != ""))
            {
                box.Text = value;
                Report(label + "：" + error, true);
                return;
            }
            box.Text = value = v;
            box.ToolTip = v;
            Edit(() => apply(v), false);
        };
        box.KeyDown += (_, e) =>
        {
            if (e.Key == Key.Enter) box.MoveFocus(new TraversalRequest(FocusNavigationDirection.Next));
        };
        Row(label, box);
    }

    void Number(string label, string value, double min, double max, Action<string> apply, double step = 1,
                Func<double>? automatic = null)
    {
        var line = new DockPanel();
        var box = new TextBox { Text = value, TextAlignment = TextAlignment.Center, ToolTip = $"{min} – {max}" };
        void SetValue(double n)
        {
            var next = Math.Clamp(n, min, max).ToString("0.####", CultureInfo.InvariantCulture);
            box.Text = next;
            if (next == value) return;
            value = next;
            Edit(() => apply(next), false);
            if (page == FramePage) DrawSlices();
        }
        void Nudge(int dir)
        {
            double current = double.Parse(value, CultureInfo.InvariantCulture);
            if (current == 0 && automatic != null) current = Math.Round(automatic());
            SetValue(current + step * dir);
        }
        var dec = ActionButton("−", () => Nudge(-1));
        var inc = ActionButton("+", () => Nudge(1));
        DockPanel.SetDock(inc, Dock.Right);
        line.Children.Add(dec);
        line.Children.Add(inc);
        line.Children.Add(box);
        box.LostKeyboardFocus += (_, _) =>
        {
            if (!box.IsLoaded || box.Text == value) return;
            if (double.TryParse(box.Text, NumberStyles.Float, CultureInfo.InvariantCulture, out var n) &&
                double.IsFinite(n)) SetValue(step == 1 ? Math.Round(n) : n);
            else box.Text = value;
        };
        box.KeyDown += (_, e) =>
        {
            if (e.Key == Key.Enter) box.MoveFocus(new TraversalRequest(FocusNavigationDirection.Next));
            if (e.Key is Key.Up or Key.Down) { Nudge(e.Key == Key.Up ? 1 : -1); e.Handled = true; }
        };
        Row(label, line);
    }

    void Options(string label, string[] labels, string[] keys, string current, Action<string> set)
    {
        var picker = new ComboBox { ItemsSource = labels, SelectedIndex = Array.IndexOf(keys, current) };
        if (keys.Contains("repeat"))
            picker.ToolTip = "固定间隔：框体变宽时按间距追加图案。均分：让各份图案随框宽重新分布。";
        picker.SelectionChanged += (_, _) =>
        {
            if (picker.SelectedIndex >= 0) Edit(() => set(keys[picker.SelectedIndex]));
        };
        Row(label, picker);
    }

    void ColorField(string label, string value, Action<string> set, bool optional = false)
    {
        var line = new DockPanel();
        var box = new TextBox { Text = value, MaxLength = 9 };
        var swatch = new Button { Width = 30, ToolTip = "选择颜色", BorderThickness = new Thickness(1) };
        // Nova stores alpha last, WPF expects alpha first.
        void Show() => swatch.Background = value.Length == 0 ? Brushes.LightGray :
            new SolidColorBrush((Color)ColorConverter.ConvertFromString(
                value.Length == 9 ? "#" + value[7..] + value[1..7] : value));
        void Apply(string v)
        {
            v = v.Trim().ToUpperInvariant();
            if (string.Equals(v, value, StringComparison.OrdinalIgnoreCase)) return;
            if ((!optional || v != "") && !Regex.IsMatch(v, optional ? @"^#[A-F0-9]{6}$" : @"^#[A-F0-9]{6}([A-F0-9]{2})?$"))
            {
                box.Text = value;
                Report(label + (optional ? "：请输入 #RRGGBB。" : "：请输入 #RRGGBB 或 #RRGGBBAA。"), true);
                return;
            }
            box.Text = v;
            if (v == value) return;
            value = v;
            Show();
            Edit(() => set(v), false);
        }
        Show();
        swatch.Click += (_, _) =>
        {
            using var dialog = new System.Windows.Forms.ColorDialog
            {
                FullOpen = true,
                Color = System.Drawing.ColorTranslator.FromHtml(value == "" ? "#FFFFFF" : value[..7])
            };
            if (dialog.ShowDialog() == System.Windows.Forms.DialogResult.OK)
                Apply($"#{dialog.Color.R:X2}{dialog.Color.G:X2}{dialog.Color.B:X2}" + (value.Length == 9 ? value[7..] : ""));
        };
        box.LostKeyboardFocus += (_, _) => { if (box.IsLoaded) Apply(box.Text); };
        box.KeyDown += (_, e) => { if (e.Key == Key.Enter) Apply(box.Text); };
        line.Children.Add(swatch);
        line.Children.Add(box);
        Row(label, line);
    }

    void Inspect()
    {
        Inspector.Children.Clear();
        InspectorScroll.ScrollToTop();
        var t = doc.Theme;
        switch (page)
        {
            case MetaPage:
                Section.Text = "名称与署名";
                Input("皮肤名", doc.Meta["name"], v => doc.Meta["name"] = v);
                Input("导出包 ID", doc.Meta["id"], v => doc.Meta["id"] = v,
                    v => Regex.IsMatch(v, @"^[a-z0-9_-]{1,64}$") && v != "quanpin", "请输入 1–64 位小写字母、数字、- 或 _。");
                Input("版本", doc.Meta["version"], v => doc.Meta["version"] = v,
                    v => Regex.IsMatch(v, @"^\d+\.\d+\.\d+$"), "格式示例：1.0.0");
                Input("作者", doc.Meta["author"], v => doc.Meta["author"] = v);
                Input("许可", doc.Meta["license"], v => doc.Meta["license"] = v);
                Input("描述", doc.Meta.GetValueOrDefault("description", ""), v => doc.Meta["description"] = v, _ => true);
                Options("外观", ["浅色", "深色"], ["light", "dark"], doc.Meta["appearance"], v => doc.Meta["appearance"] = v);
                Inspector.Children.Add(ActionButton("创建独立副本", () => Guard(CopyWork)));
                Hint("导出包 ID 不影响本地作品。请保留原作者和许可信息。");
                break;
            case TextPage:
                Section.Text = "字体与颜色";
                Input("候选字体", t["font/face"], v => t["font/face"] = v, _ => true);
                Input("字母字体", t["font/mono"], v => t["font/mono"] = v, _ => true);
                Number("字号 · pt", t["font/size"], 10, 40, v => t["font/size"] = v);
                Hint("填写本机字体名，留空沿用系统字体。点击色块取色；拼音和分隔线可清空。");
                ColorField("拼音", doc.Pinyin, v => doc.Pinyin = v, true);
                ColorField("分隔线", doc.Divider, v => doc.Divider = v, true);
                foreach (var (key, name) in new (string, string)[] {
                    ("focus","高亮底色"), ("focus_text","高亮文字"), ("text","候选文字"), ("chip_text","词块文字"),
                    ("blue","普通词块"), ("purple","纠正词块"), ("orange","待定词块"), ("green","选定词块"),
                    ("alt_fill","备选底色"), ("alt_hover","悬停底色"), ("dim","序号文字"), ("card","原生底板"),
                    ("branch","分支线"), ("share","词频") })
                    ColorField(name, t["colors/" + key], v => t["colors/" + key] = v);
                break;
            case ShapeSettings:
                Section.Text = "间距与圆角";
                foreach (var (key, name, min, max, step) in new (string, string, double, double, double)[] {
                    ("edge","内容边距",2,30,1), ("chip_padding","词块留白",2,24,1), ("column_gap","列间距",0,40,1),
                    ("chip_radius","词块圆角",0,16,1), ("card_radius","原生圆角",0,24,1),
                    ("row_height","行高倍数",1.1,2.5,.05), ("chip_height","词块高度",1.1,2.5,.05) })
                    Number(name, t["shape/" + key], min, max, v => t["shape/" + key] = v, step);
                Hint("原生底板的圆角仅用于基础主题。图片框体的外观由素材和九宫格切片决定。");
                break;
            case FramePage:
                Section.Text = "框体与留白";
                Inspector.Children.Add(ActionButton("旋转与缩放", () => EditArtwork(false)));
                Inspector.Children.Add(ActionButton("取样重建框体", () => EditArtwork(true)));
                Options("包围方式", ["完整框体", "仅主词块"], ["classic", "layered"], doc.Layout, v => doc.Layout = v);
                Number("最小宽度", $"{doc.MinFrameWidth}", 0, Skin.MaxFrameWidth, v => doc.MinFrameWidth = int.Parse(v),
                       automatic: () => preview?.Frame.Width ?? 0);
                Hint("逻辑像素，含留白 · 0 为自动");
                Hint("九宫格 · 原图像素");
                var frame = FrameImage();
                foreach (int i in Enumerable.Range(0, 4))
                {
                    int size = i % 2 == 0 ? frame.PixelWidth : frame.PixelHeight;
                    Number(edges[i] + "切片", $"{doc.Slice[i]}", 0, size - 1,
                        v => doc.Slice[i] = int.Parse(v));
                }
                Hint("内容外留白 · 逻辑像素");
                foreach (int i in Enumerable.Range(0, 4))
                    Number(edges[i] + "留白", $"{doc.Padding[i]}", 0, 256, v => doc.Padding[i] = int.Parse(v));
                Hint("虚线标记内容安全区。给两侧装饰留出空间，避免与候选文字重叠。");
                break;
            default:
                InspectLayer(doc.Layers[page]);
                break;
        }
    }

    void InspectLayer(Values d)
    {
        Section.Text = "装饰  /  " + (page + 1).ToString("00");
        Inspector.Children.Add(ActionButton("更换装饰图片", () => ChooseImage(page)));
        bool horizontal = d["side"] is "top" or "bottom";
        Options("锚定边", edges, sides, d["side"], v =>
        {
            d["side"] = v;
            if ((v is "left" or "right") && d["mode"] is not ("center" or "start" or "end"))
                d["mode"] = "center";
        });
        Options("排列", horizontal ? ["靠左", "居中", "靠右", "固定间隔", "均分", "拉伸"] : ["靠上", "居中", "靠下"],
            horizontal ? ["start", "center", "end", "repeat", "space-between", "stretch"] : ["start", "center", "end"],
            d["mode"], v => d["mode"] = v);
        Options("层级", ["框体前方", "框体后方"], ["foreground", "background"], d["layer"], v => d["layer"] = v);
        var art = Pictures.Decode(doc.Assets[d["image"]]);
        void N(string label, string k, int min, int max) => Number(label, d[k], min, max, v => d[k] = v);
        N("水平偏移", "x", -512, 512);
        N("垂直偏移", "y", -512, 512);
        N("不透明度 %", "opacity", 0, 100);
        if (d["mode"] == "repeat") N("起点间隔", "spacing", 4, 2048);
        if (d["mode"] == "space-between") N("最多数量", "count", 2, 64);
        Hint($"原图 {art.PixelWidth} × {art.PixelHeight} px · 同层中靠下的装饰后绘制。");
    }
}
