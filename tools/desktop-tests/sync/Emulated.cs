using System.Diagnostics;
using System.Net;
using System.Net.Sockets;
using System.Text;
using DsiMusic.Desktop;
using DsiMusic.Wifi;

// SyncTests --dsi WORK RUN ROM SONG SECOND THEME
//   RUN     the emulator with the test's radio (tests/melonds/wifi_bridge.h), a path in WSL
//   ROM     the player with tests/wifi/radio_fixture.inc
//   SONG    601 Hz left, 1103 Hz right, longer than the test. SECOND: another song, "PC Selection"
//   THEME   the folder of the theme crystal
// The whole player syncs while it plays: which sounds are missing or broken,
// how much memory is left, and what is on the card afterwards.
internal static partial class Program
{
    private static async Task Emulated(string run, string rom, string song, string second, string theme)
    {
        Directory.SetCurrentDirectory(work);
        Directory.CreateDirectory("sd/roms");
        File.WriteAllText("sd/roms/dsi_music.nds", "fixture");
        Directory.CreateDirectory("sd/_dsimusic/themes/crystal");
        foreach (string f in Directory.EnumerateFiles(theme)) File.Copy(f, "sd/_dsimusic/themes/crystal/" + Path.GetFileName(f));
        File.Copy(rom, "dsi_music.nds");
        File.Copy(song, "sd/A.mp3");
        foreach (string d in new[] { "inbox", "books", "pc", "months", "songs" }) Directory.CreateDirectory(d);
        string books = Path.GetFullPath("books"), root = Path.GetFullPath("pc/모음"), copy = Path.GetFullPath("pc/Drawer"), months = Path.GetFullPath("months"), songs = Path.GetFullPath("songs");

        // 120 songs, 110 of them on the card already but with other dates, so
        // that both sides have to read them.
        for (int i = 0; i < 120; i++)
        {
            byte[] data = Song(i, i >= 116 ? 400_000 : 24_000 + i * 37);
            string name = $"가수 {i % 6}/{i:000} 노래.mp3";
            Put(Path.Combine(root, name), data);
            if (i >= 110) continue;
            Put("sd/music/모음/" + name, data);
            File.SetLastWriteTime("sd/music/모음/" + name, new DateTime(2026, 11, 2, 3, 4, 6));
        }
        File.Copy(second, Path.Combine(root, "second.mp3"));
        Page("sd/Drawer", "2026-12/1201-1000.txt", "on the card", "First");
        Page("sd/Drawer", "2026-12/1202-1000.png", "picture", "둘째", "words");
        Put("sd/Drawer/2026-12/1203-1000.wav", Song(9, 90_000));
        Page(copy, "2026-12/1204-1000.txt", "from the PC", "Fourth");

        using var paired = Identity.Pair(Path.GetFullPath("key/pc.dat"), "sd", true);
        File.WriteAllBytes("sd/_dsimusic/wifi/beacon.bin", paired.Beacon(IPAddress.Parse("192.168.137.1")));
        const int limit = 9000;
        File.WriteAllText("limit", limit.ToString());
        // Past the two folders to the song, A plays it, X and Y lead to the link, A joins.
        Directory.Delete("sd/roms", true);
        File.WriteAllLines("sequence.txt", Enumerable.Range(0, limit + 10).Select(i => (i switch {
            >= 92 and < 96 or >= 106 and < 110 => 128,
            >= 120 and < 125 or >= 275 and < 280 => 1, >= 170 and < 175 => 1024, >= 220 and < 225 => 2048, _ => 0 }) + " 0 -1 -1 0"));

        using var link = new DeviceLink(Path.GetFullPath("key/pc.dat"), Path.GetFullPath("inbox"));
        link.ListenForTest();
        using var tcp = new TcpClient { NoDelay = true };
        var start = new ProcessStartInfo("wsl.exe") { CreateNoWindow = true, UseShellExecute = false, RedirectStandardInput = true, RedirectStandardOutput = true, RedirectStandardError = true };
        foreach (string arg in new[] { "-d", "Ubuntu", "--exec", run, "slot" }) start.ArgumentList.Add(arg);
        using var device = Process.Start(start)!;
        var log = device.StandardError.ReadToEndAsync();
        async Task Relay(Stream from, Stream to)
        {
            try { await from.CopyToAsync(to); }
            catch (Exception e) when (e is IOException or ObjectDisposedException) { }
            finally { try { to.Close(); } catch (IOException) { } }
        }
        // The PC allows 18 seconds for the handshake. On a busy machine the console
        // needs longer to get that far, so the two meet when it has spoken.
        var first = new byte[4096];
        int spoken = await device.StandardOutput.BaseStream.ReadAsync(first).AsTask().WaitAsync(TimeSpan.FromSeconds(120));
        Check(spoken > 0, "the console never called");
        await tcp.ConnectAsync(IPAddress.Loopback, Identity.Port);
        await tcp.GetStream().WriteAsync(first.AsMemory(0, spoken));
        var pipes = Task.WhenAll(Relay(device.StandardOutput.BaseStream, tcp.GetStream()), Relay(tcp.GetStream(), device.StandardInput.BaseStream));
        async Task Until(Func<LinkView, bool> done, string goal)
        {
            for (var watch = Stopwatch.StartNew(); !done(link.View); await Task.Delay(25))
                if (device.HasExited || watch.Elapsed.TotalSeconds > 60) throw new TimeoutException($"{goal}: {link.View.State} {link.View.LastResult} {link.View.Track} {link.View.PositionMs}");
        }
        async Task Cue(string name, int pad = 0)
        {
            File.WriteAllText("cue.new", $"{pad} {name}\n");
            File.Move("cue.new", "cue");
            for (var watch = Stopwatch.StartNew(); File.Exists("cue"); await Task.Delay(20)) Check(watch.Elapsed.TotalSeconds < 30 && !device.HasExited, "cue " + name);
        }
        uint id = 0;
        try
        {
            await Until(v => v.Connected && v.Track == "DSi Link", "the link");
            await Cue("connected");
            var used = new LinkCard(link);
            id = used.Id;
            var book = SyncBook.Load(books, id);
            var lists = new[] { new SyncList { Path = root } };
            var plan = SyncMusic.Compare(used, book, lists);
            Check(plan.Send.Count == 11 && plan.Same == 110, $"plan {plan.Send.Count} {plan.Same}");
            await Cue("compared");
            // Records and the drawer go on under the music as well.
            uint t = DrawerStore.Minutes(2026, 12, 3, 20, 0);
            var month = new HeardMonth(2026, 12);
            for (uint i = 0; i < 300; i++) month.Add(0x22, $"music/모음/어느 가수의 긴 폴더 이름/{i:000}.mp3", 0, $"노래 {i}", "가수", 180 + i, t + i);
            month.Save(months);
            for (int round = 0; round < 2; round++) SyncHeard.Merge(used, months, songs, (_, _, _) => null);
            await Cue("heard");
            var here = used.Song()!;
            Check(here is { Song: "A.mp3", Title: "DSi Link", Artist: "ARM9", Length: >= 239 } && here.At > 5000, $"the song there {here.Song} {here.At}");
            var drawer = SyncDrawer.ToPc(used, book, SyncDrawer.Compare(used, book, new DrawerStore(copy)));
            Check(drawer is { Done: 3, Failed: 0 }, $"drawer to the PC {drawer}");
            drawer = SyncDrawer.ToCard(used, book, SyncDrawer.Compare(used, book, new DrawerStore(copy)));
            Check(drawer is { Done: 1, Failed: 0 }, $"drawer to the card {drawer}");
            await Cue("drawer");
            var watch = Stopwatch.StartNew();
            var done = SyncMusic.Apply(used, book, plan);
            Check(done is { Sent: 11, Failed: 0 } && used.FilesSent >= 11, $"sent {done}");
            await Cue("sent");
            Check(SyncMusic.Compare(used, book, lists) is { Empty: true, Same: 121 }, "nothing left to do");
            await Until(v => v.Playback.StartsWith("재생"), "the music goes on after the files");
            await Cue("again");
            await Task.Delay(1500);
            await Cue("offer");
            used.Leave(new ResumePoint { Song = "music/모음/second.mp3", Title = "PC Selection", Artist = "Link", At = 61_500, Length = 100, When = DrawerStore.Minutes(DateTime.Now) });
            await Task.Delay(700);
            Check(link.View.Track == "DSi Link", "never by itself");
            await Cue("take", 2048);        // Y
            await Until(v => v.Track == "PC Selection" && v.PositionMs is >= 61_000 and < 80_000, "the song of the PC, from its place");
            await Cue("taken");
        }
        finally
        {
            link.Stop();
            await link.Service!;
            try { await device.WaitForExitAsync().WaitAsync(TimeSpan.FromSeconds(40)); } catch (TimeoutException) { device.Kill(true); }
            tcp.Close();
            await pipes.WaitAsync(TimeSpan.FromSeconds(8));
            File.WriteAllText("emulator.log", await log);
        }
        Check(device.ExitCode == 0, "the emulator ended");

        // The card after the emulator wrote it back.
        foreach (string f in Directory.EnumerateFiles(root, "*.mp3", SearchOption.AllDirectories)) Equal(f, Path.Combine("sd/music/모음", Path.GetRelativePath(root, f)), f);
        Check(Below("sd/_dsimusic", "wifi").All(f => !f.EndsWith(".part")) && HeardSwitch.Load("sd") is { On: false } s && s.Me == id, "no parts, still not counting");
        Check(HeardMonth.Load("sd", 2026, 12)?.Songs.Count == 300, "the month");
        Check(Title("sd/Drawer", "2026-12/1204-1000.txt") == "Fourth" && File.ReadAllText("sd/Drawer/2026-12/1204-1000.txt") == "from the PC" && Title(copy, "2026-12/1202-1000.png") == "둘째", "the drawer");
        Check(ResumePoint.Parse(CardRecord.Read("sd/" + ResumePoint.File, ResumePoint.Limit)!) is { Done: true }, "taken once");
        Sounds();
    }

    // Every frame between the cues has to carry both tones without a step.
    // A pure tone obeys x[n+1] + x[n-1] = 2 cos(w) x[n]; what is left over is
    // noise of the decoder, or a break.
    private static void Sounds()
    {
        int[] frames = [.. File.ReadAllLines("frames.txt").Select(int.Parse)];
        var cues = new Dictionary<string, int>();
        foreach (string line in File.ReadAllLines("emulator.log"))
        {
            if (line.StartsWith("memory ") || line.StartsWith("cue ") || line.StartsWith("frames=")) Console.WriteLine("     " + line);
            if (line.StartsWith("cue ") && line.Split(' ') is { Length: > 2 } p) cues[p[1]] = int.Parse(p[2][6..]);
        }
        byte[] raw = File.ReadAllBytes("out.s16");
        short At(int sample, int side) => BitConverter.ToInt16(raw, 4 * sample + 2 * side);
        double rate = frames[^1] / (frames.Length / 59.8261);
        (int Quiet, double Worst, int Bad) Look(int from, int to, double limit)
        {
            int quiet = 0, bad = 0;
            double worst = 0;
            for (int f = from; f < to; f++)
            {
                int peakL = 0, peakR = 0;
                double most = 0;
                for (int n = Math.Max(1, frames[f - 1]); n < Math.Min(frames[f], frames[^1] - 1); n++)
                {
                    peakL = Math.Max(peakL, Math.Abs((int)At(n, 0)));
                    peakR = Math.Max(peakR, Math.Abs((int)At(n, 1)));
                    most = Math.Max(most, Math.Abs(At(n + 1, 0) + At(n - 1, 0) - 2 * Math.Cos(2 * Math.PI * 601 / rate) * At(n, 0)));
                    most = Math.Max(most, Math.Abs(At(n + 1, 1) + At(n - 1, 1) - 2 * Math.Cos(2 * Math.PI * 1103 / rate) * At(n, 1)));
                }
                if (peakL < 100 || peakR < 100) quiet++;
                worst = Math.Max(worst, most);
                if (most > limit) bad++;
            }
            return (quiet, worst, bad);
        }
        // Before the link: what this player and this emulator sound like by themselves.
        var usual = Look(160, 270, double.MaxValue);
        Console.WriteLine($"     {rate:0} Hz, by itself: {usual.Quiet} quiet frames, step {usual.Worst:0}");
        Check(usual.Quiet == 0, "the song itself");
        foreach (var (a, b) in new[] { ("connected", "compared"), ("compared", "heard"), ("again", "offer") })
        {
            var r = Look(cues[a], cues[b], usual.Worst * 1.5);
            Console.WriteLine($"     {a} to {b}: {cues[b] - cues[a]} frames, {r.Quiet} quiet, {r.Bad} with a step, largest {r.Worst:0}");
            Check(r is { Quiet: 0, Bad: 0 }, $"the sound from {a} to {b}");
        }
        // Files of more than 64 KiB pause the music, as before: it fades out and in again.
        foreach (var (a, b) in new[] { ("heard", "drawer"), ("drawer", "sent") })
        {
            var r = Look(cues[a], cues[b], usual.Worst * 1.5);
            Console.WriteLine($"     {a} to {b}: {cues[b] - cues[a]} frames, {r.Quiet} paused, largest step {r.Worst:0}");
            Check(r.Worst < 100, "a pause without a click");
        }
        Console.WriteLine("PASS the whole player synced while it played: no gap and no step in the sound");
    }
}
