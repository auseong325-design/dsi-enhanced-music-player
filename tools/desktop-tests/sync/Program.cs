using System.Text;
using DsiMusic.Desktop;

// SyncTests WORK CASES [MONTHS]
//   WORK    an empty folder for everything these tests write
//   CASES   player/tests/sync/cases, the same files the console's code is tested on
//   MONTHS  random months and what the console made of them (tests/sync/run.sh OUT N)
internal static partial class Program
{
    private static string work = "";
    private static int made;
    private static void Check(bool ok, string what) { if (!ok) throw new InvalidOperationException(what); }
    private static string Dir(string name)
    {
        string d = Path.Combine(work, $"{Interlocked.Increment(ref made):000} {name}");
        Directory.CreateDirectory(d);
        return d;
    }
    private static void Same(byte[] got, byte[] want, string what)
    {
        if (!got.AsSpan().SequenceEqual(want))
            throw new InvalidOperationException($"{what}\n--- got\n{Encoding.UTF8.GetString(got)}\n--- want\n{Encoding.UTF8.GetString(want)}");
    }

    // ---- The same rules on both sides ----------------------------------------

    private static HeardMonth Month(byte[] text)
    {
        string head = Encoding.Latin1.GetString(text, 0, 16);
        return new HeardMonth(int.Parse(head.AsSpan(9, 4)), int.Parse(head.AsSpan(14, 2)));
    }
    private static byte[] Tops(HeardMonth m) => Encoding.UTF8.GetBytes(string.Concat(
        m.Most(5).Select(t => $"{t.Count} {t.Last} {t.Days:x8} {t.Song.Path} | {t.Song.Title}\n")));

    private static void Merge(byte[] a, byte[] b, byte[] want, byte[] top, string what)
    {
        var m = Month(a);
        Check(m.Merge(a) && m.Merge(b), what);
        Same(Tops(m), top, what + " top");
        Same(m.Text(), want, what);
    }

    private static void Cases(string dir)
    {
        byte[] In(string name) => File.ReadAllBytes(Path.Combine(dir, name));
        int merges = 0, resumes = 0;
        for (int i = 1; File.Exists(Path.Combine(dir, $"merge-{i:00}-a.txt")); i++, merges++)
        {
            byte[] a = In($"merge-{i:00}-a.txt"), b = In($"merge-{i:00}-b.txt"), want = In($"merge-{i:00}-want.txt"), top = In($"merge-{i:00}-top.txt");
            Merge(a, b, want, top, $"merge {i}");
            var again = Month(want);
            Check(again.Merge(want) && again.Merge(a) && again.Merge(b) && again.Merge(want), "again");
            Same(again.Text(), want, $"merge {i} again");
        }
        for (int i = 1; File.Exists(Path.Combine(dir, $"resume-{i:00}.txt")); i++, resumes++)
            Same(ResumePoint.Parse(In($"resume-{i:00}.txt"))?.Text() ?? "refused\n"u8.ToArray(), In($"resume-{i:00}-want.txt"), $"resume {i}");
        Check(merges >= 11 && resumes >= 5, "cases");
        Console.WriteLine($"PASS the console's cases: {merges} merges, {resumes} positions");
    }

    private static void Months(string dir)
    {
        int n = 0;
        foreach (string a in Directory.EnumerateFiles(dir, "*-a"))
        {
            string stem = a[..^1];
            Merge(File.ReadAllBytes(a), File.ReadAllBytes(stem + "b"), File.ReadAllBytes(stem + "want"), File.ReadAllBytes(stem + "top"), Path.GetFileName(stem));
            n++;
        }
        Check(n > 0, "No months");
        Console.WriteLine($"PASS {n} random months merged by the console's heard.twl.c and here: the same bytes");
    }

    // ---- Cuts ----------------------------------------------------------------

    private sealed class CardGone : IOException;
    // Runs `act` again and again, the card gone one step later each time.
    // Returns the number of steps it needs.
    private static int EveryCut(Func<string> fresh, Action<string> act, Action<string, int> check)
    {
        for (int cut = 0; ; cut++)
        {
            string card = fresh();
            int left = cut;
            bool gone = false;
            CardDisk.Step = _ => { if (gone || left-- == 0) { gone = true; throw new CardGone(); } };
            try { act(card); }
            catch (Exception) when (gone) { }
            finally { CardDisk.Step = null; }
            check(card, cut);
            if (!gone) return cut;
        }
    }

    private static void Records()
    {
        byte[] first = Encoding.UTF8.GetBytes("one\n"), second = Encoding.UTF8.GetBytes(string.Concat(Enumerable.Repeat("둘\n", 900)));
        int steps = EveryCut(() =>
        {
            string d = Dir("record");
            CardRecord.Write(Path.Combine(d, "a.dat"), first);
            CardRecord.Write(Path.Combine(d, "a.dat"), first);
            return d;
        }, d => CardRecord.Write(Path.Combine(d, "a.dat"), second), (d, cut) =>
        {
            string file = Path.Combine(d, "a.dat");
            byte[] got = CardRecord.Read(file, 60000) ?? throw new InvalidOperationException($"cut {cut}: nothing left");
            Check(got.AsSpan().SequenceEqual(first) || got.AsSpan().SequenceEqual(second), $"cut {cut}: mixed");
            CardRecord.Write(file, second);
            Same(CardRecord.Read(file, 60000)!, second, $"after cut {cut}");
        });
        Check(steps >= 5, $"steps {steps}");
        Console.WriteLine($"PASS a record cut at each of {steps} steps: the old or the new one, always complete");
    }

    private static int Main(string[] args)
    {
        Console.OutputEncoding = new UTF8Encoding(false);
        if (args[0] == "--sounds") { Directory.SetCurrentDirectory(args[1]); Sounds(); return 0; }      // of a run that is there already
        bool link = args[0] is "--link" or "--dsi";
        work = Path.GetFullPath(args[link ? 1 : 0]);
        Directory.CreateDirectory(work);
        Check(!Directory.EnumerateFileSystemEntries(work).Any(), "WORK must be empty");
        try
        {
            if (args[0] == "--dsi") { Emulated(args[2], args[3], args[4], args[5], args[6]).GetAwaiter().GetResult(); return 0; }
            if (link) { Link(args[2], args[3]).GetAwaiter().GetResult(); return 0; }
            // One part for each process, or all of them
            string? part = Environment.GetEnvironmentVariable("DSI_PART");
            var parts = new Dictionary<string, Action>
            {
                ["heard"] = () => { Cases(args[1]); Records(); Heard(); Forgotten(); if (args.Length > 2) Months(args[2]); },
                ["music"] = () => { Music(); MusicCuts(); Playlists(); TwoPcs(); },
                ["drawer"] = () => { Drawer(); Replaced(); Unfinished(); Photos(); Desk(); Month_(); },
                ["cuts"] = () => { DrawerCuts(true); DrawerCuts(false); }
            };
            foreach (var (name, act) in parts) if (part is null or "" || part == name) act();
            return 0;
        }
        catch (Exception e)
        {
            Console.WriteLine("FAIL " + e);
            return 1;
        }
    }
}
