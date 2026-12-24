using System.Collections.Concurrent;
using System.Diagnostics;
using System.Net;
using System.Net.Sockets;
using System.Text;
using DSiMusic;
using DsiMusic.Desktop;
using DsiMusic.Wifi;

// SongTests --dsi WORK RUN ROM SONG PART
//   RUN     the emulator with the test's radio (tests/melonds/wifi_bridge.h), a path in WSL
//   ROM     the player with tests/wifi/radio_fixture.inc
//   SONG    601 Hz left, 1103 Hz right, longer than the test
//   PART    song: everything once while the DSi plays, and the sound of it. cuts: 20 sessions end in the middle of a cover. idle: an unused link closes.
//           page, page-en: the page of the remote control with its keys, a note, the drawer and a lost link, in Korean and English
internal static partial class Tests
{
    private sealed class Emulator : IDisposable
    {
        internal readonly DeviceLink Link;
        private readonly Process device;
        private readonly Task<string> log;
        private readonly Task pump;
        private readonly BlockingCollection<byte[]> fresh = [];
        private volatile TcpClient? tcp;
        private Task down = Task.CompletedTask;
        internal Emulator(string run, int limit, params (int At, int Key)[] keys)
        {
            using var paired = Identity.Pair(Path.GetFullPath("key/pc.dat"), "sd", true);
            File.WriteAllBytes("sd/_dsimusic/wifi/beacon.bin", paired.Beacon(IPAddress.Parse("192.168.137.1")));
            Directory.Delete("sd/roms", true);
            File.WriteAllText("limit", limit.ToString());
            File.WriteAllLines("sequence.txt", Enumerable.Range(0, limit + 10).Select(i => keys.FirstOrDefault(k => i >= k.At && i < k.At + 5).Key + " 0 -1 -1 0"));
            Link = new DeviceLink(Path.GetFullPath("key/pc.dat"), Path.GetFullPath("inbox"));
            Link.ListenForTest();
            var start = new ProcessStartInfo("wsl.exe") { CreateNoWindow = true, UseShellExecute = false, RedirectStandardInput = true, RedirectStandardOutput = true, RedirectStandardError = true };
            foreach (string arg in new[] { "-d", "Ubuntu", "--exec", run, "slot" }) start.ArgumentList.Add(arg);
            device = Process.Start(start)!;
            log = device.StandardError.ReadToEndAsync();
            pump = Task.Run(async () =>
            {
                var some = new byte[4096];
                for (int n; (n = await device.StandardOutput.BaseStream.ReadAsync(some)) > 0;)
                {
                    // Without a connection only the first words of a new one count.
                    if (tcp is { } to) try { await to.GetStream().WriteAsync(some.AsMemory(0, n)); } catch (Exception e) when (e is IOException or InvalidOperationException) { }
                    else if (n > 5 && some[0] == 22 && some[1] == 3 && some[5] == 1) fresh.Add(some[..n]);
                }
            });
        }
        internal bool Runs => !device.HasExited;
        // The console calls. On a busy machine it needs its time to get that far.
        internal void Join()
        {
            Check(fresh.TryTake(out var first, 60000), "the console calls");
            var to = new TcpClient { NoDelay = true };
            to.Connect(IPAddress.Loopback, Identity.Port);
            to.GetStream().Write(first!);
            tcp = to;
            down = Task.Run(async () =>
            {
                var some = new byte[4096];
                try { for (int n; (n = await to.GetStream().ReadAsync(some)) > 0; await device.StandardInput.BaseStream.FlushAsync()) await device.StandardInput.BaseStream.WriteAsync(some.AsMemory(0, n)); }
                catch (Exception e) when (e is IOException or InvalidOperationException) { }
            });
            Check(Until(() => Link.View.Connected || !Runs, 60000) && Runs, "connected " + Link.View.LastResult);
        }
        internal void Cut()
        {
            var old = tcp!;
            tcp = null;
            old.Close();
            down.Wait(5000);
            Cue("cut");
            Check(Until(() => !Link.View.Connected, 8000), "cut");
        }
        internal void Cue(string name, int pad = 0)
        {
            File.WriteAllText("cue.new", $"{pad} {name}\n");
            File.Move("cue.new", "cue");
            Check(Until(() => !File.Exists("cue") || !Runs, 30000) && Runs, "cue " + name);
        }
        internal string End()
        {
            Link.Stop();
            Link.Service!.Wait(8000);
            tcp?.Close();
            down.Wait(5000);
            device.StandardInput.Close();
            if (!device.WaitForExit(60000)) device.Kill(true);
            pump.Wait(5000);
            File.WriteAllText("emulator.log", log.Result);
            return log.Result;
        }
        public void Dispose() { if (Runs) device.Kill(true); Link.Dispose(); }
    }
    private static (string Name, Dictionary<string, long> Is)[] Cues(string log) => [.. log.Split('\n').Where(l => l.StartsWith("cue ")).Select(l => l.TrimEnd().Split(' ')).Select(p =>
        (p[1], p.Skip(2).Select(v => v.Split('=')).ToDictionary(v => v[0], v => long.Parse(v[1]))))];
    private static uint Crc(byte[] data)
    {
        uint crc = ~0u;
        foreach (byte b in data) { crc ^= b; for (int i = 0; i < 8; i++) crc = crc >> 1 ^ (0u - (crc & 1) & 0xEDB88320u); }
        return ~crc;
    }
    private static uint Sum(int picture) => Picture(picture).Aggregate(1u, (sum, p) => sum * 31 + (ushort)(p | 0x8000));
    private static readonly double frame = 1000 / 59.8261;

    private static void Emulated(string work, string run, string rom, string file, string part)
    {
        Directory.CreateDirectory(work);
        Directory.SetCurrentDirectory(work);
        foreach (string d in new[] { "sd/roms", "sd/_dsimusic", "inbox" }) Directory.CreateDirectory(d);
        File.WriteAllText("sd/roms/dsi_music.nds", "fixture");
        File.Copy(rom, "dsi_music.nds");
        File.Copy(file, "sd/A" + Path.GetExtension(file));
        if (part == "idle") File.WriteAllText("idle", "6");
        if (part == "page-en")
        {
            byte[] english = "english=1\n"u8.ToArray();
            File.WriteAllBytes("sd/_dsimusic.cfg", [.. Encoding.ASCII.GetBytes($"#DSM1 {english.Length:X8} {Crc(english):X8}\n"), .. english]);
        }
        // A plays the song, X and Y lead to the link, A joins. An unused link has no music.
        (int, int)[] keys = [(120, 1), (170, 1024), (220, 2048), (275, 1)];
        using var dsi = new Emulator(run, part == "song" ? 7000 : part == "cuts" ? 30000 : 5000, part == "idle" ? keys[1..] : keys);
        var asked = new ConcurrentQueue<SongCommand>();
        using var song = new SongLink(new SongRoads(new PretendedCable(), new AirRoads(dsi.Link)), "DSi Music");
        song.Asked += asked.Enqueue;
        void Play(string title, int picture, SongStatus status = SongStatus.Playing)
        {
            song.Song(title, "가수", "앨범", "Player");
            song.Status(status, SongCan.Seek | SongCan.Next, 1000, 200000, 1, SongLink.Now);
            song.Lyrics(Words(300));
            song.Cover(Picture(picture));
        }
        bool There() => song.State == SongLinkState.Linked && song.Progress >= 1;

        dsi.Join();
        song.LookNow();
        Check(Until(() => song.State == SongLinkState.Linked, 20000), "the song has a road " + song.State);
        if (part == "song") Once();
        else if (part == "cuts") Cuts();
        else if (part.StartsWith("page")) Page();
        else Idle();

        void Once()
        {
            Thread.Sleep(1500);
            dsi.Cue("linked");
            dsi.Cue("send");
            Play("하나", 1);
            Check(Until(There, 40000), "the first song");
            Thread.Sleep(200);
            dsi.Cue("whole");
            Thread.Sleep(3000);
            dsi.Cue("quiet");
            for (int i = 0; i < 4; i++)
            {
                dsi.Cue($"say:3:{40000 + i}");
                Check(Until(() => asked.Contains(new(ReplyKind.Seek, (uint)(40000 + i)))), "a place in the song");
                dsi.Cue("heard");
            }
            dsi.Cue("say:8:0");
            Check(Until(() => asked.Contains(new(ReplyKind.Next))), "next");
            dsi.Cue("keys");
            // A file goes in between. It pauses the music of the console, as always.
            var bytes = new byte[600_000];
            new Random(3).NextBytes(bytes);
            File.WriteAllBytes("large.txt", bytes);
            Play("둘", 2);
            Check(Until(() => song.Progress is > .3 and < .8), "half a cover");
            dsi.Link.Send([Path.GetFullPath("large.txt")], "inbox");
            Check(Until(() => dsi.Link.View.Busy) && !There(), "a file in the middle");
            dsi.Cue("file");
            Check(Until(() => !dsi.Link.View.Busy && dsi.Link.View.Pending == 0, 60000), "sent " + dsi.Link.View.LastResult);
            dsi.Cue("sent");
            Check(Until(There, 40000), "whole behind it");
            Thread.Sleep(200);
            dsi.Cue("again");
            Thread.Sleep(1500);
            dsi.Cue("end");
            string log = dsi.End();
            var all = Cues(log);
            Dictionary<string, long> At(string name) => all.Last(c => c.Name == name).Is;
            Check(At("whole")["known"] == 1 && At("whole")["picture"] == Sum(1) && At("whole")["lines"] == 300, "title, words and cover are there, dot for dot");
            Check(At("again")["known"] == 1 && At("again")["picture"] == Sum(2) && At("again")["lines"] == 300, "and those of the second");
            var got = Directory.EnumerateFiles("sd", "large.txt", SearchOption.AllDirectories).Single();
            Check(File.ReadAllBytes(got).AsSpan().SequenceEqual(bytes), "the file is whole");
            long[] keyed = [.. all.Zip(all.Skip(1)).Where(p => p.First.Name.StartsWith("say:3")).Select(p => p.Second.Is["frame"] - p.First.Is["frame"])];
            Console.WriteLine($"  dsi: all of a song after {(At("whole")["frame"] - At("send")["frame"]) * frame - 200:0} ms, a key at the PC after {keyed.Max() * frame:0} ms at most");
            Console.WriteLine($"  dsi: longest turn {all.Max(c => c.Is["turn"]) / 33513.982:0.00} ms of {At("end")["turns"]}; from malloc {At("linked")["used"]} before a song, at most {At("end")["most"]}, largest free block {At("end")["block"]}");
            Sounds(all);
        }

        void Cuts()
        {
            const int times = 20;
            for (int i = 0; i < times; i++)
            {
                Play("Cut " + i, 10 + i);
                double some = .15 + .03 * i;
                Check(Until(() => song.State == SongLinkState.Linked && song.Progress > some, 20000), "some of it");
                Check(!There(), "not all of it");
                dsi.Cut();
                Check(Until(() => song.State == SongLinkState.Searching), "no link");
                // The panel says that it is over. A connects again.
                Thread.Sleep(900);
                dsi.Cue("again", 1);
                dsi.Join();
                song.LookNow();
            }
            Play("whole", 40);
            Check(Until(() => song.State == SongLinkState.Linked && There(), 40000), "the last one");
            Thread.Sleep(300);
            dsi.Cue("end");
            var all = Cues(dsi.End());
            Check(all[^1].Is["picture"] == Sum(40) && all[^1].Is["known"] == 1, "whole after all");
            long[] before = [.. all.Where(c => c.Name == "cut").Select(c => c.Is["before"]).Append(all[^1].Is["before"])];
            Console.WriteLine($"  dsi: {times} sessions cut in the middle of a cover, from malloc before each: {string.Join(' ', before)}");
            Check(before[1..].Distinct().Count() == 1, "no byte is lost");
        }

        // Everything with the keys of the console, which goes on with its own song.
        void Page()
        {
            const int a = 1, b = 2, start = 8, up = 64, down = 128, r = 256, l = 512, x = 1024;
            void Press(string name, int pad, SongCommand wish)
            {
                int before = asked.Count(c => c == wish);
                dsi.Cue(name, pad);
                Check(Until(() => asked.Count(c => c == wish) == before + 1), name);
            }
            // The bridge takes a picture every 45 frames.
            void Look(string name) { Thread.Sleep(300); dsi.Cue(name); for (int i = 0; i < 6; i++) dsi.Cue("-"); }
            Play("바다로 가는 길", 1);
            song.Status(SongStatus.Playing, SongCan.Seek | SongCan.Next | SongCan.Previous | SongCan.Pause, 1000, 200000, 1, SongLink.Now);
            Check(Until(There, 40000), "the song");
            Look("panel");
            dsi.Cue("opens", x);
            Look("open");
            Press("pause", start, new(ReplyKind.Pause));
            song.Status(SongStatus.Paused, SongCan.Seek | SongCan.Next | SongCan.Previous | SongCan.Pause, 2000, 200000, 1, SongLink.Now);
            Look("paused");
            Press("play", start, new(ReplyKind.Play));
            song.Status(SongStatus.Playing, SongCan.Seek | SongCan.Next | SongCan.Previous | SongCan.Pause, 2000, 200000, 1, SongLink.Now);
            Press("next", r, new(ReplyKind.Next));
            Press("previous", l, new(ReplyKind.Previous));
            int Steps() => asked.Where(c => c.Kind == ReplyKind.Volume).Sum(c => (int)c.Value);
            for (int i = 0; i < 3; i++) { dsi.Cue("louder", up); dsi.Cue("-"); }
            dsi.Cue("softer", down);
            Check(Until(() => Steps() == 2), "volume " + Steps());
            Press("mute", a, new(ReplyKind.Mute));
            dsi.Cue("keys");
            Check(song.Note(3, "우유와 건전지") && Until(() => asked.Any(c => c.Kind == ReplyKind.NoteDone)), "a note");
            Check(asked.Single(c => c.Kind == ReplyKind.NoteDone).Value == (uint)NoteResult.Saved, "is kept");
            Look("note");
            dsi.Cue("read", b);
            Look("noted");
            dsi.Cue("drawer", x);
            Look("in-drawer");
            dsi.Cut();
            Look("lost");
            dsi.Cue("back", b);
            Look("panel-again");
            dsi.Cue("again", a);
            dsi.Join();
            song.LookNow();
            Check(Until(() => song.State == SongLinkState.Linked && There(), 40000), "linked again");
            Look("second");
            dsi.Cue("opens-again", x);
            Look("second-open");
            dsi.Cue("closes", b);
            Look("second-closed");
            dsi.Cue("end");
            var all = Cues(dsi.End());
            // The page, and the mode of the player above it: it needs one that shows songs.
            long At(string name) => all.Last(c => c.Name == name).Is["page"];
            Check(At("panel") % 2 == 0 && At("open") % 2 == 1 && At("mute") == At("open") && At("noted") == At("open"), "the page opens and stays");
            Check(At("in-drawer") % 2 == 1 && At("in-drawer") != At("open"), "the drawer over it");
            Check(At("second") % 2 == 0 && At("second-open") == At("open") && At("second-closed") % 2 == 0, "not by itself after a cut, and B closes it");
            string[] kept = [.. Directory.EnumerateFiles("sd/Drawer", "*.txt", SearchOption.AllDirectories).Where(f => File.ReadAllText(f).Contains("우유와 건전지"))];
            string about = kept.Length == 1 ? File.ReadAllText(Path.Combine(Path.GetDirectoryName(kept[0])!, "month.ini")) : "";
            Check(about.Contains("title=바다로 가는 길") && about.Contains("pin=song"), "the note lies in the drawer, at its song");
            foreach (string name in new[] { "panel", "open", "paused", "note", "noted", "in-drawer", "lost", "panel-again", "second-open", "second-closed" })
            {
                long at = all.Last(c => c.Name == name).Is["frame"];
                string shot = Enumerable.Range(0, 60).Select(i => $"shot-{at + i}.raw").First(File.Exists);
                File.Copy(shot, name + ".raw");
            }
            Sounds(all, ("panel", "open"), ("open", "keys"), ("keys", "in-drawer"));
        }

        // Six seconds in the place of 300. A question of the PC is no use of the console, a song that plays is.
        void Idle()
        {
            Play("하나", 1);
            Thread.Sleep(200);
            Check(Until(There, 40000), "a song");
            int from = 0;
            void Seconds(double s) { for (dsi.Cue("wait" + ++from); s > 0; s -= .25) for (int f = 0; f < 2; f++) dsi.Cue("wait" + from); }
            Seconds(12);
            Check(dsi.Link.View.Connected, "a song of the PC keeps the link");
            song.Status(SongStatus.Paused, SongCan.Seek, 2000, 200000, 1, SongLink.Now);
            Check(Until(() => !dsi.Link.View.Connected, 60000), "a paused one does not");
            string log = dsi.End();
            var all = Cues(log);
            Console.WriteLine($"  dsi: used while the PC plays ({(all[^1].Is["frame"] - all.First(c => c.Name == "wait1").Is["frame"]) * frame / 1000:0} s), closed after 6 s when it pauses");
        }
    }

    // Every frame has to carry both tones without a step. A pure tone obeys
    // x[n+1] + x[n-1] = 2 cos(w) x[n]; the rest is noise, or a break.
    private static void Sounds((string Name, Dictionary<string, long> Is)[] all, params (string, string)[] parts)
    {
        int[] frames = [.. File.ReadAllLines("frames.txt").Select(int.Parse)];
        byte[] raw = File.ReadAllBytes("out.s16");
        double At(int sample, int side) => BitConverter.ToInt16(raw, 4 * sample + 2 * side);
        double rate = frames[^1] / (frames.Length / 59.8261), left = 2 * Math.Cos(2 * Math.PI * 601 / rate), right = 2 * Math.Cos(2 * Math.PI * 1103 / rate);
        (int Quiet, double Worst, int Bad) Look(long from, long to, double limit)
        {
            int quiet = 0, bad = 0;
            double worst = 0;
            for (long f = from; f < to; f++)
            {
                double peakL = 0, peakR = 0, most = 0;
                for (int n = Math.Max(1, frames[f - 1]); n < Math.Min(frames[f], frames[^1] - 1); n++)
                {
                    peakL = Math.Max(peakL, Math.Abs(At(n, 0)));
                    peakR = Math.Max(peakR, Math.Abs(At(n, 1)));
                    most = Math.Max(most, Math.Max(Math.Abs(At(n + 1, 0) + At(n - 1, 0) - left * At(n, 0)), Math.Abs(At(n + 1, 1) + At(n - 1, 1) - right * At(n, 1))));
                }
                if (peakL < 100 || peakR < 100) quiet++;
                worst = Math.Max(worst, most);
                if (most > limit) bad++;
            }
            return (quiet, worst, bad);
        }
        long Frame(string name) => all.First(c => c.Name == name).Is["frame"];
        var usual = Look(170, 270, double.MaxValue);
        Console.WriteLine($"  dsi: {rate:0} Hz, by itself {usual.Quiet} quiet frames, step {usual.Worst:0}");
        Check(usual.Quiet == 0, "the song of the console itself");
        foreach (var (a, b) in parts.Length > 0 ? parts : [("linked", "whole"), ("whole", "quiet"), ("quiet", "keys")])
        {
            var r = Look(Frame(a), Frame(b), usual.Worst * 1.5);
            Console.WriteLine($"  dsi: {a} to {b}: {Frame(b) - Frame(a)} frames, {r.Quiet} quiet, {r.Bad} with a step, largest {r.Worst:0}");
            Check(r is { Quiet: 0, Bad: 0 }, $"the sound from {a} to {b}");
        }
    }
}
