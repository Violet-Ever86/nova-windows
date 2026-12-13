#if STUDIO_TEST
using System.IO.Compression;

namespace NovaSkinStudio;

public partial class MainWindow
{
    static void TestHorizontalImport(Importer importer, string output)
    {
        var archive = Path.Combine(output, "horizontal.ssf");
        var sample = Skin.Example();
        const string config = "[General]\nskin_author=Sample\n[Scheme_H1]\npic=main.png\n" +
            "layout_horizontal=0,5,12\nlayout_vertical=0,6,7\npinyin_marge=14,0,8,1\n" +
            "zhongwen_marge=2,4,3,9\nanchor=1,3\n";
        const string other = "\n[Scheme_H2]\ncustom_cnt=1\ncustom0=missing.png\n" +
            "[StatusBar]\ncustom_cnt=1\ncustom0=tool.png\n";
        const string left = "custom0=star.png\ncustom0_display=1\ncustom0_align=0,0,0,0,0,0,0,0,4,0\n";
        const string right = "custom1=STAR.png\ncustom1_display=1\ncustom1_align=0,0,0,0,0,0,0,0,6,0\n";
        void Build(string fields, bool duplicate = false)
        {
            using var zip = new ZipArchive(File.Create(archive), ZipArchiveMode.Create);
            void Put(string name, byte[] bytes)
            {
                using var stream = zip.CreateEntry(name).Open();
                stream.Write(bytes);
            }
            Put(importer.Config, Encoding.UTF8.GetBytes(config + fields + other));
            Put("main.png", sample.Assets[sample.Frame]);
            Put("star.png", sample.Assets["spark.png"]);
            if (duplicate) Put("STAR.PNG", sample.Assets["spark.png"]);
        }
        Build("");
        var single = importer.ConvertFile(archive, out var note);
        Check(single.Layers.Count == 0 && single.Assets.Count == 2 && note.Contains("不能单独移动") &&
              single.Padding.SequenceEqual(new[] { 8, 14, 9, 4 }) && single.MinFrameWidth == 18 &&
              single.Meta["author"] == "Sample", "H1 composite and row margins");
        Build("custom_cnt=2\n" + left + right);
        var layered = importer.ConvertFile(archive, out _);
        Check(layered.Layers.Count == 2 && layered.Layers[0]["image"] == layered.Layers[1]["image"] &&
              layered.Assets.Count == 3, "H1 shared artwork");
        var package = Path.Combine(output, "horizontal.novaskin");
        Packages.Save(layered, package);
        var reopened = Packages.Open(package);
        Check(reopened.MinFrameWidth == 18 && reopened.Layers.Count == 2, "H1 package round trip");
        foreach (int scene in new[] { 0, 2, 3 })
        {
            using var original = Packages.Run(reopened.Seal(), scene);
            var copy = reopened.Copy();
            copy.Layers[0]["x"] = "-30";
            using var edited = Packages.Run(copy.Seal(), scene);
            Check(original.Hits[0].Bounds.Right == original.Content.Left - 8 &&
                  original.Hits[1].Bounds.Left > original.Hits[0].Bounds.Right &&
                  original.Hits[1].Bounds.Left - original.Content.Left == edited.Hits[1].Bounds.Left - edited.Content.Left &&
                  original.Content.Left - edited.Content.Left == 10, "Independent H1 anchors");
        }
        Build("custom_cnt=2\n" + left.Replace("star.png", "x.gif") + right.Replace(",6,0", ",6,1"));
        Check(importer.ConvertFile(archive, out note).Layers.Count == 0 && note.Contains("custom0") &&
              note.Contains("custom1"), "No dynamic or ambiguous overlays");
        foreach (var invalid in new[] { "custom_cnt=17\n", "custom_cnt=1\n" + left.Replace("star.png", "../bad.png"),
                     "custom_cnt=1\n" + left.Replace("star.png", "missing.png"), "pic=other.png\n" })
        {
            Build(invalid);
            Reject(() => importer.ConvertFile(archive, out _));
        }
        Build("custom_cnt=1\n" + left, true);
        Reject(() => importer.ConvertFile(archive, out _));
        Console.WriteLine("PASS: H1 composite, margins, independent overlays, archive and rejection");
    }
}
#endif
