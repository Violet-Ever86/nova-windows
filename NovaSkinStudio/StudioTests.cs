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
        foreach (int width in new[] { 944, 960, 1220 })
        {
            root.Measure(new Size(width, 735));
            root.Arrange(new Rect(0, 0, width, 735));
            root.UpdateLayout();
            double Left(FrameworkElement el) => el.TranslatePoint(new Point(), root).X;
            Check(Left(ExtensionsBtn) + ExtensionsBtn.ActualWidth <= Left(UndoBtn) &&
                  Left(ApplyDraft) + ApplyDraft.ActualWidth <= width &&
                  Left(DeleteWork) + DeleteWork.ActualWidth <= Left(StopWork) &&
                  Left(StopWork) + StopWork.ActualWidth <= width, $"Toolbar overlap at {width}");
        }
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
            TestCanvasHandles(FileAt("resized.novaskin"));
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

    void TestCanvasHandles(string file)
    {
        var built = new Artwork(Sample: new(0, 0, 4, 3), Side: 4).Apply(Skin.Example(), FramePage);
        built.Layout = "classic";
        built.Padding = [5, 10, 5, 10];
        LoadSkin(built);
        page = FramePage;
        Refresh();
        Render();
        var initial = preview!.Frame;
        var content = preview.Content;
        bool Has(HandleKind kind) => Surface.Children.OfType<Border>().Any(b => Equals(b.Tag, kind));
        Check(Has(HandleKind.Top) && Has(HandleKind.Bottom) && !Has(HandleKind.Rotate), "Frame handles");
        void Resize(HandleKind kind, double dy)
        {
            adjustment = new(doc, FramePage, kind, new(), new(), 1.5, initial.Height, 512);
            MoveHandle(new Point(0, dy));
            Render();
            Check(doc.FrameHeight == 0 && preview!.Frame.Height != initial.Height, "Preview without commit");
            EndAdjustment(true);
        }
        Resize(HandleKind.Top, -6);
        Check(doc.FrameHeight == Math.Round(initial.Height) + 8 && preview!.Frame.Height == doc.FrameHeight,
              "Height starts from the finished frame");
        Undo(null, null);
        Render();
        Check(doc.FrameHeight == 0 && preview!.Frame == initial, "Undo height");
        Resize(HandleKind.Bottom, -6);
        Check(doc.FrameHeight == Math.Round(initial.Height) - 8 && preview!.Frame.Height == doc.FrameHeight &&
              preview.Frame.Width == initial.Width && preview.Content.Size == content.Size, "Shrink without reflow");
        Check(built.Assets.All(a => ReferenceEquals(doc.Assets[a.Key], a.Value)) && doc.Slice.SequenceEqual(built.Slice) &&
              doc.Padding.SequenceEqual(built.Padding) && doc.Layers.Count == built.Layers.Count, "Preserve artwork");
        Packages.Save(doc, file);
        var reopened = Packages.Open(file);
        Check(reopened.FrameHeight == doc.FrameHeight && reopened.FrameHeight > 0, "Reopen height");
        reopened.FrameHeight = 0;
        Check(!Encoding.UTF8.GetString(reopened.Seal()["skin.yaml"]).Contains("frame_height"), "Omit auto height");
        page = 0;
        Refresh();
        Render();
        Check(Has(HandleKind.Rotate) && Has(HandleKind.Scale) && !Has(HandleKind.Top), "Decoration handles");
        var anchor = new Point(30, 0);
        var saved = doc;
        int steps = undo.Count;
        adjustment = new(doc, page, HandleKind.Scale, anchor, new(), 1, 0, 512);
        MoveHandle(new Point(60, 0));
        Render();
        Check(preview!.Hits[0].Bounds.Width == 58 && doc.Layers[0]["width"] == "29", "Scale preview");
        EndAdjustment(false);
        Check(doc == saved && undo.Count == steps && preview!.Hits[0].Bounds.Width == 29, "Cancel scale");
        adjustment = new(doc, page, HandleKind.Scale, anchor, new(), 1, 0, 512);
        MoveHandle(new Point(60, 0));
        EndAdjustment(true);
        Check(doc.Layers[0]["width"] == "58" && doc.Assets["spark.png"] == saved.Assets["spark.png"], "Scale without raster loss");
        Undo(null, null);
        adjustment = new(doc, page, HandleKind.Rotate, anchor, new(), 1, 0, 512);
        MoveHandle(new Point(30, 30));
        Render();
        MoveHandle(new Point(0, 30));
        EndAdjustment(true);
        Check(undo.Count == steps + 1 && doc.Layers[0]["image"] != "spark.png" &&
              doc.Layers[1]["image"] == "spark.png", "One undo for rotation and shared asset isolation");
        Undo(null, null);
        Check(doc.Layers[0]["image"] == "spark.png", "Undo drag");
        Console.WriteLine("PASS: canvas frame edges, rotate, scale, cancel, undo, archive, shared artwork");
    }
}
#endif
