using System.Runtime.InteropServices;
using System.Windows.Interop;
using Profile = System.Collections.Generic.Dictionary<string, string>;

namespace NovaSkinStudio;

public static class PluginHost
{
    // Called by NovaPlugins.exe on its STA. Native validation excludes tabs
    // and newlines in keys and values; no paths are received from the store.
    public static int Show(IntPtr args, int size)
    {
        if (size != IntPtr.Size * 3 || args == IntPtr.Zero) return -1;
        try
        {
            var owner = Marshal.ReadIntPtr(args);
            string Read(int index) => Marshal.PtrToStringUni(Marshal.ReadIntPtr(args, index * IntPtr.Size))!;
            var selected = Read(1);
            var profiles = Read(2).Split('\n', StringSplitOptions.RemoveEmptyEntries)
                .Select(line => line.Split('\t')).GroupBy(row => row[0])
                .ToDictionary(g => g.Key, g => g.ToDictionary(row => row[1], row => row[2]));
            if (!profiles.ContainsKey(selected) || !profiles.Remove("nova-skin-studio", out var studio))
                return -1;
            var window = new MainWindow(studio, profiles.Select(p => new Importer(p.Key, p.Value)).ToList())
            {
                ShowInTaskbar = false, WindowStartupLocation = WindowStartupLocation.CenterOwner
            };
            new WindowInteropHelper(window).Owner = owner;
            if (selected != "nova-skin-studio")
                window.ContentRendered += (_, _) => window.OpenImporter(selected);
            window.ShowDialog();
            return 0;
        }
        catch (Exception e)
        {
            MessageBox.Show(e.GetBaseException().Message, "Nova 插件中心 · 无法打开工坊");
            return -1;
        }
    }

#if STUDIO_TEST
    [STAThread]
    static int Main(string[] args)
    {
        if (args.FirstOrDefault() != "--test") return 1;
        using var profile = new TestProfile();
        _ = new Application();
        return new MainWindow(null, []).Test(args[1..]);
    }
#endif
}
