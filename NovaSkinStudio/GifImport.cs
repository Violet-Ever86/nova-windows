namespace NovaSkinStudio;

// Preflight the GIF container before asking WIC to decompress individual patches.
// Only composited pixels and the sampled timeline enter the archive.
internal static class GifImport
{
    const int MaxPixels = 12 * 1024 * 1024;
    record Patch(int X, int Y, int W, int H, int End, int Disposal, int Transparent);
    static InvalidDataException Invalid() => new("GIF 数据不完整或帧参数无效。");

    public static Dictionary<string, byte[]> Decode(byte[] bytes, string name)
    {
        if (bytes.Length > 8 << 20) throw new InvalidDataException("GIF 上限 8 MiB。");
        try
        {
            using var input = new MemoryStream(bytes, false);
            using var reader = new BinaryReader(input);
            if (Encoding.ASCII.GetString(reader.ReadBytes(6)) is not ("GIF87a" or "GIF89a")) throw Invalid();
            int w = reader.ReadUInt16(), h = reader.ReadUInt16();
            if (w is < 1 or > 2048 || h is < 1 or > 2048)
                throw new InvalidDataException("GIF 画布单边上限 2048 像素。");
            void Palette(int flags)
            {
                if ((flags & 128) != 0) input.Position += 6 << (flags & 7);
            }
            int screen = reader.ReadByte();
            reader.ReadUInt16();
            Palette(screen);
            var patches = new List<Patch>();
            int plays = 1, duration = 0, delay = 100, disposal = 0, transparent = -1;
            long work = 0;
            while (true)
            {
                int marker = reader.ReadByte();
                if (marker == 0x3B) break;
                if (marker == 0x21)
                {
                    int type = reader.ReadByte();
                    if (type == 0xF9)
                    {
                        if (reader.ReadByte() != 4) throw Invalid();
                        int flags = reader.ReadByte();
                        disposal = (flags >> 2) & 7;
                        delay = 10 * reader.ReadUInt16();
                        if (delay == 0) delay = 100;
                        int index = reader.ReadByte();
                        transparent = (flags & 1) != 0 ? index : -1;
                        if (reader.ReadByte() != 0 || disposal > 3) throw Invalid();
                        continue;
                    }
                    bool loop = false;
                    if (type == 0xFF)
                    {
                        var app = reader.ReadBytes(reader.ReadByte());
                        loop = Encoding.ASCII.GetString(app) is "NETSCAPE2.0" or "ANIMEXTS1.0";
                    }
                    for (int n; (n = reader.ReadByte()) != 0;)
                    {
                        if (loop && n == 3)
                        {
                            if (reader.ReadByte() != 1) throw Invalid();
                            int repeats = reader.ReadUInt16();
                            plays = repeats == 0 ? 0 : repeats + 1;
                        }
                        else input.Position += n;
                    }
                    continue;
                }
                if (marker != 0x2C) throw Invalid();
                int x = reader.ReadUInt16(), y = reader.ReadUInt16();
                int pw = reader.ReadUInt16(), ph = reader.ReadUInt16();
                if (pw == 0 || ph == 0 || x + pw > w || y + ph > h) throw Invalid();
                work += pw * ph;
                duration += delay;
                if (patches.Count >= 2048 || duration > 3600000 || work > 48L * 1024 * 1024)
                    throw new InvalidDataException("GIF 最多 2048 帧、单轮 1 小时，原始帧合计最多 48 Mi 像素。");
                patches.Add(new(x, y, pw, ph, duration, disposal, transparent));
                Palette(reader.ReadByte());
                reader.ReadByte(); // LZW minimum code size
                for (int n; (n = reader.ReadByte()) != 0;) input.Position += n;
                delay = 100;
                disposal = 0;
                transparent = -1;
            }
            if (patches.Count == 0) throw Invalid();
            input.Position = 0;
            var decoder = new GifBitmapDecoder(input, BitmapCreateOptions.IgnoreColorProfile,
                                               BitmapCacheOption.OnDemand);
            if (decoder.Frames.Count != patches.Count) throw Invalid();
            return Compose(name, decoder, w, h, patches, plays);
        }
        catch (Exception e) when (e is EndOfStreamException or FileFormatException or NotSupportedException)
        {
            throw Invalid();
        }
    }

    // Keep slow boundaries exactly. Inside a fast run, sample the source visible at
    // each rational 1/30 s tick, with no accumulated millisecond rounding error.
    static List<(int Index, int End)> Sample(List<Patch> frames)
    {
        var result = new List<(int Index, int End)>();
        int start = 0, duration = frames[^1].End;
        for (int i = 0; i < frames.Count;)
        {
            int origin = start;
            for (int tick = 1; ; tick++)
            {
                int minEnd = origin + (tick * 1000 + 29) / 30;
                int end = Math.Max(frames[i].End, minEnd);
                if (duration - end < 33) end = duration;
                result.Add((i, end));
                start = end;
                while (i < frames.Count && frames[i].End <= end) ++i;
                if (i == frames.Count || end > minEnd) break;
            }
        }
        return result;
    }

    internal static (int Width, int Height) AtlasSize(int count, int w, int h)
    {
        int cols = Enumerable.Range(1, Math.Min(count, 8192 / w))
            .Where(c => ((count + c - 1) / c) * h <= 8192)
            .OrderBy(c => (count + c - 1) / c * c).FirstOrDefault();
        if (cols == 0 || (long)cols * w * ((count + cols - 1) / cols) * h > MaxPixels)
            throw new InvalidDataException("动效图集过大，请缩小 GIF 尺寸或缩短时长。");
        return (cols * w, (count + cols - 1) / cols * h);
    }

    static Dictionary<string, byte[]> Compose(string name, GifBitmapDecoder decoder,
        int w, int h, List<Patch> frames, int plays)
    {
        var samples = Sample(frames);
        int count = samples.Count;
        var (aw, ah) = AtlasSize(count, w, h);
        int cols = aw / w;
        var atlas = new int[aw * ah];
        var canvas = new int[w * h];
        var data = new Dictionary<string, byte[]>();
        static byte[] Encode(int[] pixels, int width, int height) => Pictures.Encode(
            BitmapSource.Create(width, height, 96, 96, PixelFormats.Pbgra32, null, pixels, width * 4));
        for (int i = 0, next = 0; next < count; i++)
        {
            var p = frames[i];
            var frame = decoder.Frames[i];
            if (frame.PixelWidth != p.W || frame.PixelHeight != p.H || frame.Palette == null ||
                frame.Format != PixelFormats.Indexed8) throw Invalid();
            var colors = frame.Palette.Colors.Select(c => (255 << 24) | (c.R << 16) | (c.G << 8) | c.B).ToArray();
            var indices = new byte[p.W * p.H];
            frame.CopyPixels(indices, p.W, 0);
            int[]? saved = p.Disposal == 3 ? new int[indices.Length] : null;
            for (int y = 0; y < p.H; y++)
            {
                int row = (p.Y + y) * w + p.X;
                if (saved != null) Array.Copy(canvas, row, saved, y * p.W, p.W);
                for (int x = 0; x < p.W; x++)
                {
                    int index = indices[y * p.W + x];
                    if (index == p.Transparent) continue;
                    if (index >= colors.Length) throw Invalid();
                    canvas[row + x] = colors[index];
                }
            }
            if (samples[next].Index == i)
            {
                if (next == 0) data[name] = Encode(canvas, w, h);
                int offset = next / cols * h * aw + next % cols * w;
                for (int y = 0; y < h; y++) Array.Copy(canvas, y * w, atlas, offset + y * aw, w);
                ++next;
            }
            for (int y = 0; y < p.H && p.Disposal >= 2; y++)
            {
                int row = (p.Y + y) * w + p.X;
                if (saved != null) Array.Copy(saved, y * p.W, canvas, row, p.W);
                else Array.Clear(canvas, row, p.W);
            }
        }
        if (count > 1)
        {
            data[name + ".atlas.png"] = Encode(atlas, aw, ah);
            data[name + ".motion.txt"] = Encoding.ASCII.GetBytes(
                $"NOVA1 {plays} {count} " + string.Join(" ", samples.Select(s => s.End)));
        }
        return data;
    }
}
