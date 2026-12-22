using System.Buffers.Binary;
using System.Diagnostics;
using System.Text;
using DsiMusic.Desktop;

// Files made here, plus the tagged MP3 and FLAC of scripts/test_desktop.py
// when their folder is given.
internal static class Program
{
    private static void Check(bool ok, string what)
    {
        if (!ok) throw new InvalidOperationException(what);
    }
    private static SongLyrics Parse(string text) => SongLyrics.Parse(text) ?? throw new InvalidOperationException("No lyrics: " + text);
    private static bool Near(double a, double b, double by = .0011) => Math.Abs(a - b) <= by;

    private static void Lrc()
    {
        var l = Parse("\ufeff[ti:여름]\r\n[ar:누구]\r\n[offset:+500]\r\n[00:12.50]둘째\r\n[00:05]첫째\r\n[01:02:25][00:30.125]후렴\n[00:40.0]\n[Chorus]\n");
        Check(l.Timed && l.Lines.Count == 5, "Lines " + l.Lines.Count);
        Check(l.Lines.Select(x => x.Text).SequenceEqual(["첫째", "둘째", "후렴", "", "후렴"]), "Order and repeats");
        Check(Near(l.Lines[0].At, 4.5) && Near(l.Lines[1].At, 12) && Near(l.Lines[2].At, 29.625) && Near(l.Lines[4].At, 61.75), "Times and offset");
        Check(l.Index(0) == -1 && l.Index(4.49) == -1 && l.Index(4.5) == 0 && l.Index(29.7) == 2 && l.Index(9999) == 4, "Index");
        Check(Near(l.Progress(0, 8.25), .5) && l.Progress(4, 90) == 0 && l.Progress(-1, 3) == 0, "Progress");
        l = Parse("[00:01.00]<00:01.00>한 <00:01.50>글자<00:02.00>씩 a<b\n[99:59.99]끝");
        Check(l.Lines[0].Text == "한 글자씩 a<b" && Near(l.Lines[1].At, 5999.99), "Word times");
        Check(Near(Parse("[offset:9000]\n[00:01]x").Lines[0].At, 0), "Offset stops at zero");
        l = Parse("\n첫 줄\n\n[1절] 둘째\n[by:someone]\n\n");
        Check(!l.Timed && l.Lines.Select(x => x.Text).SequenceEqual(["첫 줄", "", "[1절] 둘째"]) && l.Index(10) == -1, "Plain text");
        foreach (string bad in new[] { "", "\n \n", "[ti:only]\n", "[offset:3]" }) Check(SongLyrics.Parse(bad) == null, "Empty: " + bad);
        foreach (string odd in new[] { "[00:60.00]x", "[7x:03]x", "[00:5a]x", "[:]x", "[", "[]", "[00:0", "<00:01>x", "[-1:03]x" })
            Check(SongLyrics.Parse(odd) is { Timed: false }, "Not a time: " + odd);
        Check(Parse(string.Concat(Enumerable.Repeat("[00:01]a\n", 9000))).Lines.Count == SongLyrics.MaxLines, "Line limit");
        // Anything may be in a file with this name.
        var rnd = new Random(7);
        string alphabet = "[]<>:.0123459 \r\n가a-+\0";
        for (int i = 0; i < 20000; i++)
        {
            string noise = new(Enumerable.Range(0, rnd.Next(60)).Select(_ => alphabet[rnd.Next(alphabet.Length)]).ToArray());
            if (SongLyrics.Parse(noise) is { } any)
                Check(any.Lines.Count > 0 && any.Lines.Zip(any.Lines.Skip(1)).All(p => p.First.At <= p.Second.At), "Noise " + noise);
        }
        Console.WriteLine("PASS LRC times, repeats, offset, word times, plain text, limits and 20,000 random texts");
    }

    private static byte[] Id3(params (string Id, byte[] Body)[] frames)
    {
        var body = new MemoryStream();
        foreach (var (id, data) in frames)
        {
            body.Write(Encoding.ASCII.GetBytes(id));
            var size = new byte[6];
            BinaryPrimitives.WriteInt32BigEndian(size, data.Length);
            body.Write(size); body.Write(data);
        }
        int n = (int)body.Length;
        return [.. "ID3"u8, 3, 0, 0, (byte)(n >> 21 & 127), (byte)(n >> 14 & 127), (byte)(n >> 7 & 127), (byte)(n & 127), .. body.ToArray(), .. new byte[64]];
    }
    private static byte[] Flac(params string[] comments)
    {
        var body = new MemoryStream();
        void Item(byte[] text) { var n = new byte[4]; BinaryPrimitives.WriteInt32LittleEndian(n, text.Length); body.Write(n); body.Write(text); }
        Item("test"u8.ToArray());
        var count = new byte[4]; BinaryPrimitives.WriteInt32LittleEndian(count, comments.Length); body.Write(count);
        foreach (string c in comments) Item(Encoding.UTF8.GetBytes(c));
        int size = (int)body.Length;
        return [.. "fLaC"u8, 0, 0, 0, 34, .. new byte[34], 0x84, (byte)(size >> 16), (byte)(size >> 8), (byte)size, .. body.ToArray()];
    }

    private static void Files(string work)
    {
        Encoding.RegisterProvider(CodePagesEncodingProvider.Instance);
        string song = Path.Combine(work, "바다 위의 라디오.mp3"), lrc = Path.ChangeExtension(song, ".lrc");
        const string text = "[00:01.00]파란 오후\n[00:02.00]ＦＭ 라디오\n";
        File.WriteAllBytes(song, Id3(("TIT2", [0, .. "x"u8]), ("USLT", [1, .. "kor"u8, 0xff, 0xfe, 0, 0, 0xff, 0xfe, .. Encoding.Unicode.GetBytes("태그 가사\r\n둘째")])));
        foreach (var (name, data) in new (string, byte[])[]
        {
            ("UTF-8", Encoding.UTF8.GetBytes(text)), ("UTF-8 with a mark", [0xef, 0xbb, 0xbf, .. Encoding.UTF8.GetBytes(text)]),
            ("CP949", Encoding.GetEncoding(949).GetBytes(text)), ("UTF-16", [0xff, 0xfe, .. Encoding.Unicode.GetBytes(text)]),
            ("UTF-16 BE", [0xfe, 0xff, .. Encoding.BigEndianUnicode.GetBytes(text)])
        })
        {
            File.WriteAllBytes(lrc, data);
            var l = SongLyrics.Load(song);
            Check(l is { Timed: true } && l.Lines[0].Text == "파란 오후" && l.Lines[1].Text == "ＦＭ 라디오", name);
        }
        File.Delete(lrc);
        var tag = SongLyrics.Load(song);
        Check(tag is { Timed: false } && tag.Lines.Select(l => l.Text).SequenceEqual(["태그 가사", "둘째"]), "USLT");
        byte[] At(uint ms) { var b = new byte[4]; BinaryPrimitives.WriteUInt32BigEndian(b, ms); return b; }
        File.WriteAllBytes(song, Id3(("USLT", [0, .. "eng"u8, 0, .. "plain"u8]),
            ("SYLT", [3, .. "kor"u8, 2, 1, 0, .. "첫 줄"u8, 0, .. At(1500), .. "둘째 줄"u8, 0, .. At(4000)])));
        tag = SongLyrics.Load(song);
        Check(tag is { Timed: true } && tag.Lines.Count == 2 && Near(tag.Lines[1].At, 4) && tag.Lines[1].Text == "둘째 줄", "SYLT wins over USLT");
        File.WriteAllBytes(song, Id3(("SYLT", [3, .. "kor"u8, 2, 1, 0, .. "\n바"u8, 0, .. At(100), .. "다"u8, 0, .. At(300), .. "\n길"u8, 0, .. At(900)])));
        tag = SongLyrics.Load(song);
        Check(tag!.Lines.Select(l => l.Text).SequenceEqual(["바다", "길"]) && Near(tag.Lines[0].At, .1), "SYLT syllables");
        File.WriteAllBytes(song, Id3(("USLT", [0, .. "kor"u8, 0, .. Encoding.GetEncoding(949).GetBytes("옛날 태그")])));
        Check(SongLyrics.Load(song)!.Lines[0].Text == "옛날 태그", "Code page in a Latin-1 tag");
        string flac = Path.Combine(work, "song.flac");
        File.WriteAllBytes(flac, Flac("TITLE=x", "UNSYNCEDLYRICS=그냥", "LYRICS=[00:03.00]맞춘 가사"));
        Check(SongLyrics.Load(flac) is { Timed: true } f && f.Lines[0].Text == "맞춘 가사", "FLAC comments");
        // Cut files, wrong sizes and missing files never throw.
        byte[] whole = Id3(("SYLT", [3, .. "kor"u8, 2, 1, 0, .. "a"u8, 0, .. At(1)]), ("USLT", [2, .. "eng"u8, 0, 0, 0, 65]));
        var rnd = new Random(3);
        for (int i = 0; i < 1500; i++)
        {
            byte[] bad = (i % 2 == 0 ? whole : File.ReadAllBytes(flac)).ToArray();
            for (int k = 0; k < 3; k++) bad[rnd.Next(bad.Length)] = (byte)rnd.Next(256);
            string path = i % 2 == 0 ? song : Path.Combine(work, "bad.flac");
            File.WriteAllBytes(path, bad[..rnd.Next(bad.Length)]);
            SongLyrics.Load(path);
        }
        Check(SongLyrics.Load(Path.Combine(work, "none.mp3")) == null, "Missing file");
        Console.WriteLine("PASS lyric files in 5 encodings, ID3 USLT and SYLT, FLAC comments, 1,500 damaged files");
    }

    private static string Wave(string path, int rate, int channels, int bits, double seconds, Func<double, int, double> sample)
    {
        int frames = (int)(rate * seconds), width = bits / 8, size = frames * channels * width;
        using var w = new BinaryWriter(File.Create(path));
        w.Write("RIFF"u8); w.Write(36 + size); w.Write("WAVEfmt "u8); w.Write(16); w.Write((short)1); w.Write((short)channels);
        w.Write(rate); w.Write(rate * channels * width); w.Write((short)(channels * width)); w.Write((short)bits); w.Write("data"u8); w.Write(size);
        for (int i = 0; i < frames; i++)
            for (int c = 0; c < channels; c++)
            {
                int v = (int)Math.Round(sample(i / (double)rate, c) * ((1 << (bits - 1)) - 1));
                for (int b = 0; b < width; b++) w.Write((byte)(v >> (8 * b)));
            }
        return path;
    }
    private static SongSpectrum Finished(string path)
    {
        var s = new SongSpectrum(path);
        Check(s.Work.Wait(60000), "Analysis hangs on " + path);
        return s;
    }
    private static int Loudest(ReadOnlySpan<float> bands)
    {
        int best = 0;
        for (int i = 1; i < bands.Length; i++) if (bands[i] > bands[best]) best = i;
        return best;
    }

    private static void Spectrum(string work, string? fixtures)
    {
        var bands = new float[Meter.Bands];
        var trace = new float[Meter.Points];
        int previous = -1;
        // One tone per second, rising. Left is twice as loud as right.
        double[] tones = [60, 250, 1000, 4000, 12000];
        foreach (var (rate, channels, bits) in new[] { (44100, 2, 16), (48000, 2, 24), (96000, 2, 24), (22050, 1, 16) })
        {
            previous = -1;
            using var s = Finished(Wave(Path.Combine(work, $"tones{rate}.wav"), rate, channels, bits, 5,
                (t, c) => tones[Math.Min((int)t, 4)] < rate * .45 ? .5 / (1 + c) * Math.Sin(2 * Math.PI * tones[(int)t] * t) : 0));
            Check(Math.Abs(s.Count - 5 * SongSpectrum.Rate) <= 2, $"{rate}: {s.Count} frames for 5 s");
            for (int i = 0; i < tones.Length && tones[i] < rate * .45; i++)
            {
                Check(s.Read(i + .5, bands, out float l, out float r), "Read");
                int top = Loudest(bands);
                double ratio = Math.Log(tones[i] / 45) / Math.Log(15500 / 45d) * Meter.Bands;
                Check(Math.Abs(top - ratio) <= 1.1 && top > previous && bands[top] > .7, $"{rate} Hz file, {tones[i]} Hz: band {top}, expected {ratio:F1}, level {bands[top]}");
                Check(bands.Where((_, k) => Math.Abs(k - top) > 3).All(v => v < .2), "Leak at " + tones[i]);
                Check(l > .75 && (channels == 1 ? l == r : r < l && r > l - .2), $"Levels {l} {r}");
                Check(s.Wave(i + .5, trace) && trace.Max() is > .25f and <= 1 && trace.Min() < -.2f, "Trace");
                previous = top;
            }
            Check(!s.Read(5.2, bands, out _, out _) && !s.Wave(99, trace), "Past the end");
        }
        using (var s = Finished(Wave(Path.Combine(work, "click.wav"), 44100, 2, 16, 3, (t, _) => t is >= 2 and < 2.02 ? .9 : 0)))
        {
            Check(s.Read(1.5, bands, out float quiet, out _) && quiet == 0 && bands.All(v => v == 0), "Silence");
            int first = Enumerable.Range(0, s.Count).First(i => s.Read(i / (double)SongSpectrum.Rate + .001, bands, out float l, out _) && l > .5f);
            Check(Math.Abs(first / (double)SongSpectrum.Rate - 2) <= 1.01 / SongSpectrum.Rate, $"A click at 2 s shows in frame {first}");
        }
        foreach (string bad in new[] { "none.wav", "song.flac", "bad.flac" })
            using (var s = Finished(Path.Combine(work, bad))) Check(s.Count == 0, "Damaged file " + bad);
        var early = new SongSpectrum(Path.Combine(work, "tones96000.wav"));
        early.Dispose();
        Check(early.Work.Wait(5000), "Cancel");
        Console.WriteLine("PASS spectrum, levels, trace and timing for 4 PCM formats, silence, damaged files and cancel");
        if (fixtures == null) return;
        foreach (string name in new[] { "track.mp3", "track.flac" })
        {
            var clock = Stopwatch.StartNew();
            using var s = Finished(Path.Combine(fixtures, name));
            Check(Math.Abs(s.Count - 35 * SongSpectrum.Rate) <= 4 && s.Read(20, bands, out _, out _), name + ": " + s.Count + " frames");
            double at = Math.Log(809 / 45d) / Math.Log(15500 / 45d) * Meter.Bands;
            Check(Math.Abs(Loudest(bands) - at) <= 1.01, name + " tone");
            Console.WriteLine($"PASS {name}, 35 s analysed in {clock.ElapsedMilliseconds} ms");
        }
    }

    private static int Main(string[] args)
    {
        string work = Path.Combine(Path.GetTempPath(), "DSiMusic-engine-" + Guid.NewGuid().ToString("N"));
        Directory.CreateDirectory(work);
        try
        {
            Lrc();
            Files(work);
            Spectrum(work, args.FirstOrDefault());
            return 0;
        }
        catch (Exception e) { Console.Error.WriteLine(e); return 1; }
        finally { Directory.Delete(work, true); }
    }
}
