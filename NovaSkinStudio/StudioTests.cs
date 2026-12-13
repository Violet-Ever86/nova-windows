#if STUDIO_TEST
using System.IO.Compression;
using System.Windows.Controls;

namespace NovaSkinStudio;

public partial class MainWindow
{
    static void Check(bool ok, string message)
    {
        if (!ok) throw new InvalidDataException(message);
    }

    static void Reject(Action action)
    {
        try { action(); }
        catch (InvalidDataException) { return; }
        throw new Exception("Unexpected acceptance");
    }

    void Snapshot(string path)
    {
        var root = (FrameworkElement)Content;
        root.Measure(new Size(1220, 735));
        root.Arrange(new Rect(0, 0, 1220, 735));
        root.UpdateLayout();
        Render();
        root.UpdateLayout();
        Check(preview?.Image != null && Surface.Width <= Viewport.ActualWidth &&
              Surface.Height <= Viewport.ActualHeight, "Fit to canvas");
        var image = new RenderTargetBitmap(1220, 735, 96, 96, PixelFormats.Pbgra32);
        image.Render(root);
        File.WriteAllBytes(path, Pictures.Encode(image));
    }

    internal int Test(string[] args)
    {
        try
        {
            var output = Path.Combine(AppContext.BaseDirectory, "results");
            Directory.CreateDirectory(output);
            string FileAt(string file) => Path.Combine(output, file);
            TestLibrary();
            TestMotion(FileAt("dynamic.novaskin"));
            TestArtwork(output);
            LoadSkin(Skin.Example());
            Render();
            Check(preview?.Image != null && preview.Hits.Count == 2, Status.Text);
            foreach (var screen in new[] { MetaPage, TextPage, ShapeSettings, FramePage, 0 })
            {
                page = screen;
                Refresh();
                Check(Inspector.Children.Count > 0, "Empty property panel");
            }
            var first = preview!.Hits[0].Bounds;
            Check(Hit(new Point(Gutter + (first.X + 2) * zoom, Gutter + (first.Y + 2) * zoom)) == 0, "Hit");
            drag = new(-1, new Point(), -11, -9, 1.5);
            DragTo(new Point(30, 15));
            drag = null;
            moving = false;
            Check(doc.Layers[0]["x"] == "9" && doc.Layers[0]["y"] == "1", "Drag");
            Undo(null, null);
            Check(doc.Layers[0]["x"] == "-11", "Undo");
            Redo(null, null);
            Check(doc.Layers[0]["x"] == "9", "Redo");
            Duplicate(this, new RoutedEventArgs());
            Check(doc.Layers.Count == 3, "Duplicate");
            Remove(this, new RoutedEventArgs());
            Check(doc.Layers.Count == 2 && doc.Assets.ContainsKey("spark.png"), "Shared PNG");
            page = FramePage;
            drag = new(0, new Point(), doc.Slice[0], 0, 2);
            DragTo(new Point(200, 0));
            drag = null;
            moving = false;
            Check(doc.Slice[0] == 19, "Slice constraint");
            doc.Slice[0] = 12;
            var repeated = Skin.Layer("spark.png", "top", 9, 0, -4);
            repeated["mode"] = "repeat";
            doc.Layers.Add(repeated);
            foreach (int mode in Enumerable.Range(0, 4))
                foreach (float scale in scales)
                {
                    var p = Packages.Run(doc.Seal(), mode, 290, scale);
                    Check(p.Image != null && p.Hits.Any(h => h.Layer == 2), "Missing repeated layer");
                }
            var file = FileAt("test.novaplugin");
            Packages.Save(doc, file);
            var reopened = Packages.Open(file);
            Check(reopened.Layers.Count == 3 && reopened.Layers[2]["mode"] == "repeat" &&
                  reopened.Theme["colors/focus"].Equals(doc.Theme["colors/focus"], StringComparison.OrdinalIgnoreCase),
                  "Round trip");
            var broken = doc.Seal();
            broken[doc.Frame] = [1, 2, 3];
            Reject(() => Packages.Run(broken, -1));
            broken["../other.png"] = [1];
            Reject(() => Packages.Run(broken, -1));
            doc.Slice[0] = 99;
            Reject(() => Packages.Save(doc, file));
            Check(Packages.Open(file).Slice[0] == 12, "Invalid save replaced file");
            Console.WriteLine("PASS: inspector, drag/undo/redo, grid, hit, 4 scenes x 4 scales, package, rejection");

            LoadSkin(args.Length > 0 ? Packages.Open(args[0]) : Skin.Example());
            if (doc.Layers.Count > 0) page = doc.Layers.Count - 1;
            Refresh();
            Render();
            Check(preview?.Image != null, Status.Text);
            Snapshot(FileAt("studio.png"));
            Packages.Save(doc, FileAt("reopened.novaplugin"));
            Console.WriteLine("PASS: native opening + snapshot + re-export " + doc.Meta["id"]);

            if (args.Length > 1)
            {
                {
                    var profile = File.ReadAllLines(args[1]).Where(line => line.Contains(':'))
                        .Select(line => line.Split(':', 2)).ToDictionary(p => p[0].Trim(), p => p[1].Trim());
                    var importer = new Importer("test", profile);
                    if (args.Length > 2)
                    {
                        LoadSkin(importer.ConvertFile(args[2], out var note));
                        Check(doc.Assets.ContainsKey("README.md") && note.Length > 0, "Missing attribution");
                        Packages.Save(doc, FileAt("converted.novaplugin"));
                    }
                    var archive = FileAt("synthetic." + importer.Suffix);
                    using (var zip = new ZipArchive(File.Create(archive), ZipArchiveMode.Create))
                    {
                        // Only synthetic resources are needed for the generic import contract.
                        var ini = new StringBuilder();
                        foreach (var (key, value) in importer.Map)
                        {
                            var pair = value.Split('/');
                            var data = key switch
                            {
                                "frame" => "test.png", "vertical" or "horizontal" => "0,5,7",
                                "title" => "示例", "pinyin" => "0x123456", _ => ""
                            };
                            ini.AppendLine($"[{pair[0]}]\n{pair[1]}={data}");
                        }
                        using (var f = zip.CreateEntry(importer.Config).Open()) f.Write(Encoding.UTF8.GetBytes(ini.ToString()));
                        using (var f = zip.CreateEntry("test.png").Open()) f.Write(Skin.Example().Assets["frame.png"]);
                    }
                    var synthetic = importer.ConvertFile(archive, out _);
                    Check(synthetic.Slice.SequenceEqual(new[] { 5, 5, 7, 7 }) && synthetic.Meta["name"] == "示例", "Mapping");
                    if (profile.ContainsKey("custom_count")) TestHorizontalImport(importer, output);
                }
                if (args.Length > 2)
                {
                    LoadSkin(Packages.Open(FileAt("converted.novaplugin")));
                    Render();
                    Check(preview?.Image != null, Status.Text);
                    Snapshot(FileAt("imported.png"));
                }
                Console.WriteLine("PASS: fixture, conversion, reopen without importer");
            }
            return 0;
        }
        catch (Exception e) { Console.Error.WriteLine(e); return 1; }
    }
}
#endif
