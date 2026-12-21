using System.Text;

namespace DsiMusic.Desktop;

// Optional PowerShell entry point. It uses the same isolated batch worker as F4.
internal sealed class ConvertCommand : IProgress<string>
{
    public void Report(string line) => Console.WriteLine(line);

    internal static int Run(string[] args)
    {
        Console.OutputEncoding = new UTF8Encoding(false);
        var inputs = new List<string>();
        string preset = "balanced";
        string? output = null;
        int minutes = 20;
        bool namesOnly = false;
        for (int i = 1; i < args.Length; i++)
        {
            string arg = args[i];
            if (namesOnly || !arg.StartsWith('-')) inputs.Add(arg);
            else if (arg == "--") namesOnly = true;
            else if (arg == "--no-pause") continue;
            else if (arg == "--help")
            {
                Console.WriteLine("DSi-Music.exe --convert [--preset " + string.Join('|', MediaWorker.Presets)
                    + "] [--minutes 1..20] [-o folder] -- file ...");
                return 0;
            }
            else if (++i >= args.Length) return 2;
            else if (arg is "-o" or "--out") output = args[i];
            else if (arg == "--preset") preset = args[i];
            else if (arg != "--minutes" || !int.TryParse(args[i], out minutes)) return 2;
        }
        if (inputs.Count is < 1 or > 512 || minutes is < 1 or > 20 || !MediaWorker.Presets.Contains(preset)) return 2;
        using var engine = new Engine();
        var log = new ConvertCommand();
        int failed = 0;
        // Without -o, keep the old converter's per-source "DSi Media" destination.
        foreach (var batch in inputs.Select(Path.GetFullPath).GroupBy(path =>
                 output ?? Path.Combine(Path.GetDirectoryName(path)!, "DSi Media"), StringComparer.OrdinalIgnoreCase))
        {
            var completed = new HashSet<string>(StringComparer.OrdinalIgnoreCase);
            MediaWorker.ConvertAsync(engine.FileName, batch.ToArray(), batch.Key, preset, minutes, log,
                CancellationToken.None, onOutput: (source, _) => completed.Add(source)).GetAwaiter().GetResult();
            failed += batch.Count() - completed.Count;
        }
        return failed == 0 ? 0 : 1;
    }
}
