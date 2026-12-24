using System.Collections.Concurrent;
using System.Diagnostics;
using System.Net;
using System.Net.Sockets;
using System.Runtime.InteropServices;
using System.Text;
using DSiMusic;
using DsiMusic.Desktop;
using DsiMusic.Wifi;

// SongTests --link WORK CLIENT PLAIN
//   CLIENT  the console's end of the link in WSL with its song (tests/wifi/song_client.c)
//   PLAIN   the same without it (client.c): a player that does not know LINK_SONG
// TLS, requests, files and the song are the real ones on both sides. Only the radio is a pipe.
internal static partial class Tests
{
    private sealed class Console0(DeviceLink link, string program, int slow = 0) : IDisposable
    {
        private readonly TcpClient tcp = new() { NoDelay = true };
        private Process process = null!;
        private Task pipes = Task.CompletedTask;
        internal volatile int Slow = slow;      // milliseconds for each KiB on its way to the console
        internal string Log = "";
        private async Task Relay(Stream from, Stream to, bool down)
        {
            var some = new byte[1024];
            try
            {
                for (int n; (n = await from.ReadAsync(some)) > 0; await to.FlushAsync())
                {
                    if (down && Slow > 0) await Task.Delay(Slow);
                    await to.WriteAsync(some.AsMemory(0, n));
                }
            }
            catch (Exception e) when (e is IOException or ObjectDisposedException) { }
            finally { try { to.Close(); } catch (IOException) { } }
        }
        internal Console0 Start()
        {
            tcp.Connect(IPAddress.Loopback, Identity.Port);
            var start = new ProcessStartInfo("wsl.exe") { CreateNoWindow = true, UseShellExecute = false, RedirectStandardInput = true, RedirectStandardOutput = true, RedirectStandardError = true };
            foreach (string arg in new[] { "-d", "Ubuntu", "--exec", program, "card/" }) start.ArgumentList.Add(arg);
            process = Process.Start(start)!;
            var log = process.StandardError.ReadToEndAsync();
            pipes = Task.WhenAll(Relay(process.StandardOutput.BaseStream, tcp.GetStream(), false), Relay(tcp.GetStream(), process.StandardInput.BaseStream, true), log.ContinueWith(t => Log = t.Result, TaskScheduler.Default));
            Check(Until(() => link.View.Connected || process.HasExited, 20000) && !process.HasExited, "no connection: " + link.View.LastResult);
            return this;
        }
        public void Dispose()
        {
            tcp.Close();
            if (!process.WaitForExit(8000)) process.Kill(true);
            Check(pipes.Wait(8000) && Until(() => !link.View.Connected, 8000), "the end of a session");
            Check(!Log.Contains("Sanitizer") && !Log.Contains("runtime error"), Log);
        }
    }
    // What the console shows now.
    private static (string[] Lines, byte[] Cover, string Words) Look()
    {
        File.WriteAllText("look", "");
        Check(Until(() => !File.Exists("look"), 5000), "the console looks");
        return (File.ReadAllLines("seen"), File.ReadAllBytes("cover"), File.ReadAllText("words"));
    }

    private static void Linked(string work, string client, string plain)
    {
        Directory.CreateDirectory(work);
        Directory.SetCurrentDirectory(work);
        foreach (string d in new[] { "card/roms", "card/_dsimusic", "inbox" }) Directory.CreateDirectory(d);
        File.WriteAllText("card/roms/dsi_music.nds", "fixture");
        using var paired = Identity.Pair(Path.GetFullPath("key/pc.dat"), "card", true);
        using var link = new DeviceLink(Path.GetFullPath("key/pc.dat"), Path.GetFullPath("inbox"));
        link.ListenForTest();
        File.WriteAllBytes("beacon.bin", paired.Beacon(IPAddress.Parse("192.168.137.1")));
        var asked = new ConcurrentQueue<SongCommand>();
        var song = new SongLink(new SongRoads(new PretendedCable(), new AirRoads(link)), "DSi Music");
        song.Asked += asked.Enqueue;
        void Play(string title, int picture, int words)
        {
            song.Song(title, "가수", "앨범", "Player");
            song.Status(SongStatus.Playing, SongCan.Seek | SongCan.Next, 1000, 200000, 1, SongLink.Now);
            song.Lyrics(Words(words));
            song.Cover(Picture(picture));
        }
        bool Whole(string title, int picture)
        {
            var (lines, cover, _) = Look();
            return lines.Length > 4 && lines[1] == title && lines[0].StartsWith("1 3 1 1 ") && cover.AsSpan().SequenceEqual(MemoryMarshal.AsBytes<ushort>(Picture(picture).Select(p => (ushort)(p | 0x8000)).ToArray()));
        }
        void Shows(string title, int picture, int ms, string what) => Check(Until(() => song.Progress >= 1 && Whole(title, picture), ms), what + ": " + string.Join(" / ", Look().Lines) + " " + song.State);

        Play("하나", 1, 60);
        using (new Console0(link, plain).Start())
        {
            song.LookNow();
            Check(Until(() => song.State == SongLinkState.Old), "an older player is told " + song.State);
            link.Control(Transport.Toggle);
            Check(Until(() => link.View.PositionMs == 1000), "its remote control still works");
            byte[] some = [.. Enumerable.Range(0, 70_000).Select(i => (byte)(i * 7))];
            File.WriteAllBytes("one.txt", some);
            link.Send([Path.GetFullPath("one.txt")], "inbox");
            Check(Until(() => Directory.EnumerateFiles("card", "one.txt", SearchOption.AllDirectories).Any(f => new FileInfo(f).Length == some.Length)), "and files " + link.View.LastResult);
        }
        Console.WriteLine("  link: a player without LINK_SONG is asked once, the rest of its session goes on");

        var time = new Stopwatch();
        using (var one = new Console0(link, client).Start())
        {
            time.Start();
            song.LookNow();
            Shows("하나", 1, 6000, "the first song");
            Console.WriteLine($"  link: title, words and cover over TLS after {time.ElapsedMilliseconds} ms");
            var (lines, _, words) = Look();
            Check(lines[2] == "가수" && lines[3] == "앨범" && lines[4] == "Player" && lines[0].EndsWith("DSi Music") && words.Split('\n').Length == 61, string.Join('/', lines));
            time.Restart();
            File.WriteAllText("say.new", "8 0");        // next
            File.Move("say.new", "say");
            Check(Until(() => asked.Contains(new(ReplyKind.Next))), "a key of the console");
            long next = time.ElapsedMilliseconds;
            File.WriteAllText("say.new", "3 65432");
            File.Move("say.new", "say");
            Check(Until(() => asked.Contains(new(ReplyKind.Seek, 65432))), "a place in the song");
            Check(song.Note(2, "우산\n챙기기") && Until(() => asked.Any(a => a is { Kind: ReplyKind.NoteDone, Value: 0 })) && Look().Lines[5..] is ["1 2 우산", "챙기기"], "a note");
            Console.WriteLine($"  link: a key of the console is at the PC after {next} ms");

            // Files in the middle of a cover, first short, then long enough to be forgotten.
            one.Slow = 12;
            byte[] file = new byte[130_000];
            new Random(5).NextBytes(file);
            string[] files = [.. Enumerable.Range(0, 3).Select(i => Path.GetFullPath($"f{i}.txt"))];
            foreach (string f in files) File.WriteAllBytes(f, file);
            Play("둘", 2, 300);
            Check(Until(() => song.Progress is > .3 and < .9), "half a cover");
            link.Send(files, "inbox");
            Check(Until(() => link.View.Busy) && song.Progress < 1, "files in the middle of it");
            time.Restart();
            Check(Until(() => !link.View.Busy && link.View.Pending == 0, 40000), "sent " + link.View.LastResult);
            long took = time.ElapsedMilliseconds;
            Shows("둘", 2, 6000, "whole behind three files");
            Check(Directory.EnumerateFiles("card", "f?.txt", SearchOption.AllDirectories).Count(f => File.ReadAllBytes(f).AsSpan().SequenceEqual(file)) == 3, "the files");
            Console.WriteLine($"  link: three files in {took} ms in the middle of a cover, all whole");
            one.Slow = 30;
            byte[] large = new byte[450_000];
            File.WriteAllBytes("large.txt", large);
            link.Send([Path.GetFullPath("large.txt")], "inbox");
            Check(Until(() => link.View.Busy), "a long file");
            time.Restart();
            Check(Until(() => !link.View.Busy && link.View.Pending == 0, 60000), "sent " + link.View.LastResult);
            took = time.ElapsedMilliseconds;
            one.Slow = 0;
            Check(took > 12500, $"longer than the console remembers: {took}");
            time.Restart();
            Shows("둘", 2, 6000, "again behind a long file");
            Console.WriteLine($"  link: a file of {took} ms, the song is back {time.ElapsedMilliseconds} ms later");
        }

        // Cut in the middle of a cover. The client counts its memory at its end.
        int half = 0;
        for (int i = 0; i < 20; i++)
        {
            var one = new Console0(link, client, 8).Start();
            song.LookNow();
            Play("Cut " + i, 10 + i, 20);
            double part = .1 + .04 * i;
            Check(Until(() => song.State == SongLinkState.Linked && song.Progress > part), "some of it");
            one.Dispose();
            Check(Until(() => song.State == SongLinkState.Searching), "no link");
            if (one.Log.Contains("without a cover")) half++;
        }
        Check(half >= 12, $"in the middle: {half}");
        Console.WriteLine($"  link: 20 sessions cut, {half} of them with half a cover, no memory lost there");

        File.WriteAllText("crowded", "");
        Console0 last;
        using (last = new Console0(link, client).Start())
        {
            song.LookNow();
            Check(Until(() => song.State == SongLinkState.Full), "no memory " + song.State);
            link.Control(Transport.Toggle);
            Check(Until(() => link.View.PositionMs == 1000), "the link goes on without the song");
            File.Delete("crowded");
            time.Restart();
            Shows("Cut 19", 29, 20000, "when there is room");
            Console.WriteLine($"  link: without memory the link goes on, the song came {time.ElapsedMilliseconds} ms after there was room");
            song.Dispose();
        }
        Check(last.Log.Contains("no song"), "BYE " + last.Log);
        link.Stop();
        link.Service!.Wait(5000);
    }
}
