using System.Diagnostics;
using DSiMusic;

internal static partial class Tests
{
    private static int checks;
    internal static void Check(bool ok, string what)
    {
        checks++;
        if (!ok) throw new InvalidOperationException(what);
    }

    [STAThread]
    private static int Main(string[] args)
    {
        (string Name, Action Run)[] all =
        [
            ("wire", WireObjects), ("order", SendOrder), ("losses", Losses), ("silence", Silence), ("notes", NotesWay), ("asked", AskedFor), ("noise", Noise),
            ("clock", PlaceByClock), ("titles", Titles), ("words", FindWords), ("cover", Covers), ("history", History), ("relay", Relay),
            ("link", LinkThread), ("air", AirThread), ("windows", RealWindows), ("lengths", Lengths), ("session", PretendedSession),
        ];
        if (args is ["--link", var work, var client, var plain]) all = [("link", () => Linked(work, client, plain))];
        else if (args is ["--dsi", var where, var emulator, var rom, var file, var part]) all = [(part, () => Emulated(where, emulator, rom, file, part))];
        else if (args.Length > 0) all = [.. all.Where(t => args.Contains(t.Name))];
        int failed = 0;
        foreach (var (name, run) in all)
        {
            var time = Stopwatch.StartNew();
            int before = checks;
            try { run(); Console.WriteLine($"  {name}: {checks - before} checks, {time.ElapsedMilliseconds} ms"); }
            catch (Exception e) { failed++; Console.WriteLine($"  {name} FAILED: {e}"); }
        }
        Console.WriteLine(failed == 0 ? $"SONG TESTS PASS ({checks} checks)" : "SONG TESTS FAILED");
        return failed == 0 ? 0 : 1;
    }
}
