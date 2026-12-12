#if STUDIO_TEST
namespace NovaSkinStudio;

public partial class MainWindow
{
    // Two-pixel canvas, 4-color palette; clear before each index keeps LZW codes 3 bits.
    static byte[] Gif(int[] delays, int repeats = 0, bool partial = false)
    {
        using var stream = new MemoryStream();
        using var w = new BinaryWriter(stream);
        w.Write("GIF89a"u8);
        w.Write(new byte[] { 2,0,1,0, 0x81,0,0, 0,0,0, 255,0,0, 0,255,0, 0,0,255 });
        if (repeats >= 0)
        {
            w.Write(new byte[] { 0x21,0xff,11 });
            w.Write("NETSCAPE2.0"u8);
            w.Write(new byte[] { 3,1 });
            w.Write((ushort)repeats);
            w.Write((byte)0);
        }
        for (int i = 0; i < delays.Length; i++)
        {
            bool sub = partial && i > 0;
            int disposal = sub ? (i == 1 ? 3 : 2) : 1;
            w.Write(new byte[] { 0x21,0xf9,4,(byte)(1 | disposal << 2) });
            w.Write((ushort)delays[i]);
            w.Write(new byte[] { 0,0,0x2c,(byte)(sub && i % 2 == 1 ? 1 : 0),0,0,0,
                (byte)(sub ? 1 : 2),0,1,0,0,2,2 });
            int color = i % 3 + 1;
            int bits = 4 | color << 3 | (sub ? 5 << 6 : 4 << 6 | color << 9 | 5 << 12);
            w.Write((ushort)bits);
            w.Write((byte)0);
        }
        w.Write((byte)0x3b);
        return stream.ToArray();
    }

    static byte[] Pixels(BitmapSource source)
    {
        int stride = source.PixelWidth * 4;
        var data = new byte[source.PixelHeight * stride];
        source.CopyPixels(data, stride, 0);
        return data;
    }

    void TestMotion(string path)
    {
        string Track(int[] ticks, int repeats = 0) => Encoding.ASCII.GetString(
            GifImport.Decode(Gif(ticks, repeats), "a.png")["a.png.motion.txt"]);
        Check(Track([10, 20, 30], 2) == "NOVA1 3 3 100 300 600", "Variable delays or loop count");
        Check(Track([10, 20], -1) == "NOVA1 1 2 100 300", "Single play");
        Check(Track([3, 3, 4]) == "NOVA1 0 3 34 67 100", "30 fps boundary");
        var fast = Track(Enumerable.Repeat(1, 200).ToArray()).Split(' ');
        Check(fast[2] == "60" && fast[^1] == "2000" && fast[3] == "34", "100 to 30 fps over 2 seconds");
        Check(Track(Enumerable.Repeat(10, 50).ToArray()).StartsWith("NOVA1 0 50 "), "Long slow animation");
        var patches = GifImport.Decode(Gif([10,10,10,10], partial: true), "a.png");
        byte[] tiles = Pixels(Pictures.Decode(patches["a.png.atlas.png"]));
        Check(tiles[5 * 4 + 2] == 255 && tiles[6 * 4 + 3] == 0, "Restore previous and clear");
        Reject(() => GifImport.Decode(Gif([10, 10])[..^2], "a.png"));
        LoadSkin(Skin.Example());
        ImportImage(FramePage, Gif([10,10]));
        ImportImage(0, Gif([10,10]));
        var animation = doc.Layers[0]["image"];
        Check(doc.Assets.ContainsKey(animation + ".atlas.png"), "Decoration GIF");
        Render();
        Check(preview?.Delay == 100, Status.Text);
        var first = Pixels(preview!.Image!);
        preview.Draw(100);
        Check(!first.SequenceEqual(Pixels(preview.Image!)), "Native animation did not change pixels");
        preview.Draw(200);
        Check(first.SequenceEqual(Pixels(preview.Image!)), "Loop drift");
        doc.Assets["private.txt"] = "local notes"u8.ToArray();
        var share = ShareCopy(doc);
        Check(doc.Assets.ContainsKey("private.txt") && !share.Assets.ContainsKey("private.txt"), "Local notes exposed");
        Packages.Save(share, path);
        var reopened = Packages.Open(path);
        Check(!reopened.Assets.ContainsKey("private.txt") && reopened.Meta["author"] == doc.Meta["author"] &&
              reopened.Meta["license"] == doc.Meta["license"], "Share metadata");
        string original = SkinLibrary.Current;
        string sharedId = library.Save(reopened, null, false);
        Check(SkinLibrary.Current == original, "Received share applied without confirmation");
        library.Apply(sharedId);
        string active = (string)Microsoft.Win32.Registry.GetValue(@"HKEY_CURRENT_USER\Software\Nova", "NovaThemePath", "")!;
        Check(File.Exists(Path.Combine(Path.GetDirectoryName(active)!, animation + ".atlas.png")), "Motion snapshot");
        library.Delete(sharedId);
        using var loaded = Packages.Run(reopened.Seal(), Sample.SelectedIndex, (int)Limit.Value, scales[Scale.SelectedIndex]);
        loaded.Draw(300);
        preview.Draw(100);
        Check(Pixels(loaded.Image!).SequenceEqual(Pixels(preview.Image!)), "Motion round trip");
        var bad = reopened.Copy();
        bad.Assets[animation + ".motion.txt"] = "NOVA1 0 2 10 20"u8.ToArray();
        Reject(() => Packages.Save(bad, path));
        bad.Assets.Remove(animation + ".atlas.png");
        Reject(() => Packages.Run(bad.Seal(), -2));
        reopened.Assets[animation + ".motion.txt"] = "NOVA1 1 2 100 200"u8.ToArray();
        reopened.Assets.Remove(reopened.Frame + ".motion.txt");
        reopened.Assets.Remove(reopened.Frame + ".atlas.png");
        using var once = Packages.Run(reopened.Seal(), 1);
        var before = Pixels(once.Image!);
        once.Draw(100);
        Check(once.Delay == 0 && !before.SequenceEqual(Pixels(once.Image!)), "Decoration did not stop on last frame");
        once.Draw(200);
        Check(once.Delay == 0 && !before.SequenceEqual(Pixels(once.Image!)), "Looped finite animation");
        Remove(this, new RoutedEventArgs());
        Check(!doc.Assets.ContainsKey(animation + ".motion.txt"), "Orphan animation");
        ClosePreview();
        Console.WriteLine("PASS: GIF variable, 30/100 fps, 60 frames, disposal, native frames, finite/infinite loops, round trip, rejection");
    }
}
#endif
