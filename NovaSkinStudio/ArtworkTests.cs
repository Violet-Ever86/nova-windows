#if STUDIO_TEST
namespace NovaSkinStudio;

public partial class MainWindow
{
    void TestArtwork(string folder)
    {
        int w = 20, h = 12;
        var source = Skin.Example();
        var colors = new int[w * h];
        for (int y = 0; y < h; y++)
            for (int x = 0; x < w; x++)
            {
                int edge = Math.Min(Math.Min(x, y), Math.Min(w - x - 1, h - y - 1));
                colors[y * w + x] = edge == 0 ? 0 : edge == 1 ? unchecked((int)0xff5540ab) : -1;
            }
        source.Assets[source.Frame] = Pictures.Encode(BitmapSource.Create(w, h, 96, 96,
            PixelFormats.Pbgra32, null, colors, w * 4));
        source.Slice = [2,3,4,5];
        var before = source.Assets[source.Frame];
        var selection = new Int32Rect(6, 0, 8, 3);
        foreach (double scale in new[] { .3, 1, 1.25, 4, 16 })
            Check(Artwork.Selection(new(14 * scale, 3 * scale), new(6 * scale, 0), scale, w, h) == selection,
                  "Sample coordinates depend on zoom");
        var boxes = new Int32Rect[] { selection, new(6,9,8,3), new(0,2,3,8), new(17,2,3,8) };
        byte[]? expected = null;
        Skin rebuilt = source;
        for (int side = 0; side < 4; ++side)
        {
            rebuilt = new Artwork(Sample: boxes[side], Side: side, Radius: 4, Mirror: side % 2 == 0).Apply(source, FramePage);
            var art = Pictures.Decode(rebuilt.Assets[rebuilt.Frame]);
            var pixels = Pixels(art);
            expected ??= pixels;
            Check(expected.SequenceEqual(pixels) && pixels[3] == 0 && pixels[(art.PixelWidth + 7) * 4] == 0xab &&
                  pixels[(art.PixelWidth * 7 + 7) * 4] == 255, "Edge alpha, orientation or center fill");
            Check(rebuilt.Layers.Count == 2 && !rebuilt.Assets.ContainsKey(source.Frame) &&
                  source.Assets[source.Frame] == before, "Changed source or lost decorations");
            using var image = Packages.Run(rebuilt.Seal(), side, side % 2 == 0 ? 150 : 670, 1.25f);
            Check(image.Image != null && image.Hits.Count == 2, "Native rebuilt preview");
        }
        var corner = new Artwork(Sample: new(0,0,4,3), Side: 4).Apply(source, FramePage);
        var bitmap = Pictures.Decode(corner.Assets[corner.Frame]);
        Check(bitmap.PixelWidth == 7 && bitmap.PixelHeight == 5 && corner.Slice.SequenceEqual(new[] {3,2,3,2}), "Corner reflection");
        Reject(() => new Artwork(Sample: new(0,0,1,3)).Apply(source, FramePage));
        Reject(() => new Artwork(Sample: new(19,10,4,2)).Apply(source, FramePage));
        var rotated = new Artwork(90, 150).Apply(source, FramePage);
        bitmap = Pictures.Decode(rotated.Assets[rotated.Frame]);
        Check(bitmap.PixelWidth == 18 && bitmap.PixelHeight == 30 && rotated.Slice.SequenceEqual(new[] {8,3,4,6}), "Rotate slice mapping");
        var layer = new Artwork(-27, 125).Apply(source, 0);
        Check(layer.Layers[0]["image"] != "spark.png" && layer.Layers[1]["image"] == "spark.png" &&
              layer.Assets["spark.png"] == source.Assets["spark.png"], "Shared artwork changed");
        var large = new Artwork(Percent: 200).Apply(source, 1);
        Check(large.Layers[1]["width"] == "72" && large.Assets.Count == source.Assets.Count, "Scale without raster loss");
        var animated = source.Copy();
        foreach (var item in GifImport.Decode(Gif([10,20]), "motion.png")) animated.Assets[item.Key] = item.Value;
        animated.Layers[0]["image"] = "motion.png";
        var turned = new Artwork(90, 125).Apply(animated, 0);
        string key = turned.Layers[0]["image"];
        Check(turned.Assets[key + ".motion.txt"] == animated.Assets["motion.png.motion.txt"], "GIF timing changed");
        string path = Path.Combine(folder, "artwork.novaskin");
        Packages.Save(ShareCopy(turned), path);
        using var playback = Packages.Run(Packages.Open(path).Seal(), 1);
        byte[] first = Pixels(playback.Image!);
        playback.Draw(100);
        Check(playback.Delay == 200 && !first.SequenceEqual(Pixels(playback.Image!)), "Transformed GIF did not animate");
        var motionFrame = source.Copy();
        motionFrame.Assets[motionFrame.Frame + ".motion.txt"] = "NOVA1 0 2 100 300"u8.ToArray();
        int[] tiles = colors.Concat(colors.Select(p => p == -1 ? unchecked((int)0xff88dd99) : p)).ToArray();
        motionFrame.Assets[motionFrame.Frame + ".atlas.png"] = Pictures.Encode(BitmapSource.Create(w, h * 2,
            96, 96, PixelFormats.Pbgra32, null, tiles, w * 4));
        var dynamicFrame = new Artwork(Sample: selection, Radius: 3).Apply(motionFrame, FramePage);
        var transformed = new Artwork(90, 150).Apply(dynamicFrame, FramePage);
        using var live = Packages.Run(transformed.Seal(), 1);
        var cover = Pixels(live.Image!);
        live.Draw(100);
        Check(!cover.SequenceEqual(Pixels(live.Image!)) && live.Delay == 200, "Rebuilt motion frame lost animation");
        live.Draw(300);
        Check(cover.SequenceEqual(Pixels(live.Image!)), "Rebuilt motion frame loop");
        LoadSkin(source);
        CommitArtwork(rebuilt);
        Undo(null, null);
        Check(doc.Assets[doc.Frame] == before && doc.Layers.Count == 2, "Rebuild undo");
        Redo(null, null);
        Check(doc.Frame == rebuilt.Frame, "Rebuild redo");
        foreach (bool sample in new[] { true, false })
        {
            var dialog = new ArtworkWindow(this, source, sample ? FramePage : 0, sample);
            var content = (FrameworkElement)dialog.Content;
            content.Measure(new Size(880, 590));
            content.Arrange(new Rect(0, 0, 880, 590));
            content.UpdateLayout();
            if (!sample) dialog.Angle.Text = "35";
            dialog.RenderPreview();
            content.UpdateLayout();
            Check(dialog.Confirm.IsEnabled && dialog.PreviewImage.Source != null, dialog.Message.Text);
            var shot = new RenderTargetBitmap(880, 590, 96, 96, PixelFormats.Pbgra32);
            shot.Render(content);
            File.WriteAllBytes(Path.Combine(folder, sample ? "rebuild.png" : "transform.png"), Pictures.Encode(shot));
            dialog.Close();
            Check(dialog.Result == null && doc.Frame == rebuilt.Frame, "Cancel changed draft");
        }
        Console.WriteLine("PASS: rotation, scale, shared layers, animated round trip, four edges, corners, zoom, undo/redo, dialog previews");
    }
}
#endif
