using System.Globalization;

namespace NovaSkinStudio;

// Edits always start from the selected source, never from the last slider preview.
internal sealed record Artwork(int Angle = 0, int Percent = 100, Int32Rect? Sample = null,
                               int Side = 0, int Radius = 0, bool Mirror = true)
{
    internal static Int32Rect Selection(Point a, Point b, double zoom, int w, int h)
    {
        var r = new Rect(a, b);
        int x = Math.Clamp((int)Math.Floor(r.Left / zoom + 1e-7), 0, w);
        int y = Math.Clamp((int)Math.Floor(r.Top / zoom + 1e-7), 0, h);
        int right = Math.Clamp((int)Math.Ceiling(r.Right / zoom - 1e-7), x, w);
        int bottom = Math.Clamp((int)Math.Ceiling(r.Bottom / zoom - 1e-7), y, h);
        return new(x, y, right - x, bottom - y);
    }

    static void CheckSize(int w, int h)
    {
        if (w is < 1 or > 2048 || h is < 1 or > 2048)
            throw new InvalidDataException("结果单边须为 1 至 2048 像素，请缩小比例或选区。");
    }

    BitmapSource Transform(BitmapSource image, double scale)
    {
        if (Angle == 0 && scale == 1) return image;
        double w = image.PixelWidth * scale, h = image.PixelHeight * scale;
        double c = Math.Abs(Math.Cos(Angle * Math.PI / 180)), s = Math.Abs(Math.Sin(Angle * Math.PI / 180));
        int width = (int)Math.Ceiling(w * c + h * s - 1e-8);
        int height = (int)Math.Ceiling(w * s + h * c - 1e-8);
        CheckSize(width, height);
        var visual = new DrawingVisual();
        RenderOptions.SetBitmapScalingMode(visual, BitmapScalingMode.HighQuality);
        using (var dc = visual.RenderOpen())
        {
            dc.PushTransform(new TranslateTransform(width * .5, height * .5));
            dc.PushTransform(new RotateTransform(Angle));
            if (Angle % 90 == 0)
            {
                w = Angle % 180 == 0 ? width : height;
                h = Angle % 180 == 0 ? height : width;
            }
            dc.DrawImage(image, new Rect(-w * .5, -h * .5, w, h));
        }
        var result = new RenderTargetBitmap(width, height, 96, 96, PixelFormats.Pbgra32);
        result.Render(visual);
        return result;
    }

    // Sides 0..3: top, bottom, left, right. 4..7: TL, TR, BL, BR.
    // Normalize to outer edge first. Never sample outside the selected pixels.
    BitmapSource Rebuild(BitmapSource image, Int32Rect box, out int[] slice)
    {
        int w = box.Width, h = box.Height;
        if (w < 2 || h < 2 || box.X < 0 || box.Y < 0 || box.X > image.PixelWidth - w ||
            box.Y > image.PixelHeight - h || Side is < 0 or > 7 || Radius is < 0 or > 256)
            throw new InvalidDataException("请在原图内选择至少 2 × 2 像素的区域，圆角范围为 0 至 256。");
        var pixels = new int[w * h];
        image.CopyPixels(box, pixels, w * 4, 0);
        static BitmapSource Bitmap(int[] data, int width, int height) =>
            BitmapSource.Create(width, height, 96, 96, PixelFormats.Pbgra32, null, data, width * 4);
        if (Side >= 4)
        {
            int cw = w * 2 - 1, ch = h * 2 - 1;
            CheckSize(cw, ch);
            slice = [w - 1, h - 1, w - 1, h - 1];
            int[] corners = new int[cw * ch];
            for (int y = 0; y < ch; ++y)
                for (int x = 0; x < cw; ++x)
                {
                    int u = Math.Min(x, cw - 1 - x), v = Math.Min(y, ch - 1 - y);
                    if (Side is 5 or 7) u = w - 1 - u;
                    if (Side is 6 or 7) v = h - 1 - v;
                    corners[y * cw + x] = pixels[v * w + u];
                }
            return Bitmap(corners, cw, ch);
        }
        int length = Side < 2 ? w : h, depth = Side < 2 ? h : w;
        int cap = Math.Max(depth - 1, Radius);
        int span = 2 * cap + Math.Min(length, 256);
        CheckSize(span, span);
        slice = [cap, cap, cap, cap];
        int Edge(int along, int inward)
        {
            int phase = along % (2 * length);
            int u = Mirror ? Math.Min(phase, 2 * length - 1 - phase) :
                (int)Math.Round(along * (length - 1d) / (span - 1));
            return Side switch
            {
                0 => pixels[inward * w + u], 1 => pixels[(h - 1 - inward) * w + u],
                2 => pixels[u * w + inward], _ => pixels[u * w + w - 1 - inward]
            };
        }
        var result = new int[span * span];
        for (int y = 0; y < span; ++y)
            for (int x = 0; x < span; ++x)
            {
                int dx = Math.Min(x, span - 1 - x), dy = Math.Min(y, span - 1 - y);
                int d = Math.Min(dx, dy);
                if (dx < Radius && dy < Radius)
                {
                    double a = Radius - dx - .5, b = Radius - dy - .5;
                    d = (int)Math.Floor(Radius - Math.Sqrt(a * a + b * b));
                }
                if (d < 0) continue;
                int along = d >= depth - 1 ? (Side < 2 ? x : y) : (dy <= dx ? x : y);
                result[y * span + x] = Edge(along, Math.Min(d, depth - 1));
            }
        return Bitmap(result, span, span);
    }

    int[] RotateEdges(int[] values, int limit)
    {
        int turns = ((Angle + 360) % 360 + 45) / 90;
        return Enumerable.Range(0, 4).Select(i => Math.Min(limit,
            (int)Math.Round(values[(i + 4 - turns) % 4] * Percent / 100d))).ToArray();
    }

    internal Skin Apply(Skin source, int layer, bool posterOnly = false)
    {
        if (Angle is < -180 or > 180 || Percent is < 1 or > 800 || (Sample != null && layer >= 0))
            throw new InvalidDataException("旋转范围为 −180° 至 180°，缩放范围为 1% 至 800%。");
        var next = source.Copy();
        string old = layer < 0 ? source.Frame : source.Layers[layer]["image"];
        var original = Pictures.Decode(source.Assets[old]);
        if (Sample == null && Angle == 0 && Percent == 100) return next;
        // Decorations already scale in logical units; only rotation needs new pixels.
        BitmapSource Map(BitmapSource image) => Sample is { } rect ? Rebuild(image, rect, out _) :
            Transform(image, layer < 0 ? Percent / 100d : 1);
        int[] cuts = [];
        var result = Sample is { } box ? Rebuild(original, box, out cuts) : Map(original);
        int width = result.PixelWidth, height = result.PixelHeight;
        string key = "art-" + Guid.NewGuid().ToString("N")[..10] + ".png";
        if (layer < 0)
        {
            next.Frame = key;
            if (Sample != null)
            {
                next.Slice = cuts;
                next.Padding = cuts.Select(n => Math.Min(256, n)).ToArray();
            }
            else
            {
                var edges = RotateEdges(source.Slice, 2048);
                for (int i = 0; i < 2; ++i)
                {
                    int n = i == 0 ? width : height;
                    int sum = edges[i] + edges[i + 2];
                    if (sum < n) continue;
                    edges[i] = (int)Math.Round(edges[i] * (n - 1d) / sum);
                    edges[i + 2] = n - 1 - edges[i];
                }
                next.Slice = edges;
                next.Padding = RotateEdges(source.Padding, 256);
            }
        }
        else
        {
            var item = next.Layers[layer];
            int size = Math.Max(1, (int)Math.Round(int.Parse(item["width"], CultureInfo.InvariantCulture) *
                Percent / 100d * width / original.PixelWidth));
            if (size > 512 || size * height > 512 * width)
                throw new InvalidDataException("装饰显示尺寸不能超过 512 × 512，请降低缩放比例。");
            item["width"] = size.ToString(CultureInfo.InvariantCulture);
            if (Angle == 0) return next;
            item["image"] = key;
        }
        next.Assets[key] = Pictures.Encode(result);
        if (!posterOnly && source.Assets.TryGetValue(old + ".motion.txt", out var track))
        {
            int count = int.Parse(Encoding.ASCII.GetString(track).Split((char[]?)null,
                StringSplitOptions.RemoveEmptyEntries)[2], CultureInfo.InvariantCulture);
            var sheet = Pictures.Decode(source.Assets[old + ".atlas.png"], atlas: true);
            int sw = original.PixelWidth, sh = original.PixelHeight, columns = sheet.PixelWidth / sw;
            var (aw, ah) = GifImport.AtlasSize(count, width, height);
            var pixels = new int[aw * ah];
            for (int i = 0; i < count; ++i)
            {
                var tile = new Int32Rect(i % columns * sw, i / columns * sh, sw, sh);
                var mapped = i == 0 ? result : Map(new CroppedBitmap(sheet, tile));
                int start = i / (aw / width) * height * aw + i % (aw / width) * width;
                mapped.CopyPixels(Int32Rect.Empty, pixels, aw * 4, start);
            }
            next.Assets[key + ".motion.txt"] = track;
            next.Assets[key + ".atlas.png"] = Pictures.Encode(BitmapSource.Create(aw, ah, 96, 96,
                PixelFormats.Pbgra32, null, pixels, aw * 4));
        }
        next.Prune(old);
        return next;
    }
}
