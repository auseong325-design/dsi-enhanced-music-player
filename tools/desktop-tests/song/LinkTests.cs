using System.Collections.Concurrent;
using System.Diagnostics;
using DSiMusic;
using DsiMusic.Desktop;

internal static partial class Tests
{
    private static bool Until(Func<bool> done, int ms = 6000)
    {
        var t = Stopwatch.StartNew();
        while (!done()) { if (t.ElapsedMilliseconds > ms) return false; Thread.Sleep(5); }
        return true;
    }

    private static void LinkThread()
    {
        var cable = new PretendedCable();
        var asked = new ConcurrentQueue<SongCommand>();
        using var link = new SongLink(cable, "DSi Music");
        link.Asked += asked.Enqueue;
        link.Song("하나", "가수", "", "Player");
        link.Status(SongStatus.Playing, SongCan.Seek, 1000, 200000, 1, SongLink.Now);
        link.Cover(Picture(1));
        link.Lyrics(Words(60));
        Thread.Sleep(100);
        Check(link.State == SongLinkState.Searching && !link.Note(0, "x"), "no DSi");
        cable.Plugged = cable.Refuses = true;
        link.LookNow();
        Check(Until(() => link.State == SongLinkState.Refused), "a refusal is told");
        cable.Refuses = false;
        cable.Dsi.Answers = false;
        link.LookNow();
        Check(Until(() => link.State == SongLinkState.Calling), "there, but silent");
        var time = Stopwatch.StartNew();
        lock (cable.Dsi) cable.Dsi.Answers = true;
        Check(Until(() => link.State == SongLinkState.Linked) && link.KeepsNotes, "linked");
        Check(Until(() => { lock (cable.Dsi) return cable.Dsi.Has(3); }), "the song");
        long title = time.ElapsedMilliseconds;
        Check(Until(() => { lock (cable.Dsi) return cable.Dsi.Has(4) && cable.Dsi.Has(5); }), "cover and words");
        Check(title < 1300 && time.ElapsedMilliseconds < 6000, "in time");
        var gaps = cable.Times.ToArray();
        double mean = gaps.Skip(20).Zip(gaps.Skip(21), (a, b) => b - a).Take(250).Average();
        Console.WriteLine($"  link: title after {title} ms (HELLO goes once a second), all after {time.ElapsedMilliseconds} ms, {mean:0.0} ms from piece to piece");
        Check(mean < 11, $"the waits are short enough ({mean:0.0} ms)");
        // Held for both: on a busy PC the DSi had answered the first one before the second was tried.
        lock (cable.Dsi) Check(link.Note(3, "안녕") && !link.Note(3, "zwei"), "a note");
        Check(Until(() => asked.Any(a => a is { Kind: ReplyKind.NoteDone, Value: 0 })) && !link.NoteUnderWay, "and its answer");
        cable.Tell(d => d.Seek(90000));
        cable.Tell(d => d.Say(4));
        time.Restart();
        Check(Until(() => asked.Contains(new(ReplyKind.Seek, 90000)) && asked.Contains(new(ReplyKind.Pause))) && time.ElapsedMilliseconds < 200, "wishes of the DSi come at once");
        // A few that are not taken do not end the connection.
        cable.Stalls = 5;
        link.Song("둘", "", "", "Player");
        Check(Until(() => { lock (cable.Dsi) return cable.Dsi.Songs[^1].StartsWith("둘"); }) && cable.Opened == 1, "five refusals, then it goes on");
        // Pulled in the middle of a cover, back a little later.
        link.Cover(Picture(2));
        Thread.Sleep(300);
        link.Note(1, "weg");
        cable.Dsi.AnswersNotes = false;
        cable.Pull();
        Check(Until(() => link.State == SongLinkState.Searching) && Until(() => !link.NoteUnderWay), "pulled");
        cable.Plugged = true;
        link.LookNow();
        Check(Until(() => { lock (cable.Dsi) return link.State == SongLinkState.Linked && cable.Dsi.Has(4) && cable.Dsi.Has(3); }), "and back again");
        Check(cable.Opened == 2 && cable.Dsi.Songs[^1].StartsWith("둘"), "with the song of now");
        // It takes nothing any more: closed and looked for again.
        cable.Stalls = 1000;
        link.Status(SongStatus.Paused, SongCan.Seek, 1000, 200000, 1, SongLink.Now);
        Check(Until(() => link.State == SongLinkState.Unsteady, 9000), "unsteady");
        cable.Stalls = 0;
        link.LookNow();
        Check(Until(() => link.State == SongLinkState.Linked), "it recovers");
        // A report that takes long does not hold up the window.
        cable.Hold = 300;
        time.Restart();
        for (int i = 0; i < 200; i++) link.Status(SongStatus.Playing, SongCan.Seek, i * 1000, 200000, 1, SongLink.Now);
        Check(time.ElapsedMilliseconds < 100, "nobody waits for the cable");
        cable.Hold = 0;
        Check(Until(() => { lock (cable.Dsi) return cable.Dsi.State.Position >= 199000; }), "the last state counts");
        link.Dispose();
        lock (cable.Dsi) Check(cable.Dsi.Log[^1].Kind == 7, "BYE at the end");
        // Closing while a report hangs does not hang the program.
        var other = new PretendedCable { Plugged = true, Hold = 3000 };
        var second = new SongLink(other, "DSi Music");
        Thread.Sleep(100);
        time.Restart();
        second.Dispose();
        Check(time.ElapsedMilliseconds < 1000, "closing does not wait long");
    }

    // Looks for a real DSi and must not find one here. Nothing is sent.
    private static void RealWindows()
    {
        var roads = new HidRoads();
        var time = Stopwatch.StartNew();
        using var road = roads.Open(out var fault);
        if (road == null) Check(fault is RoadFault.None or RoadFault.Refused, "no DSi is no fault");
        Console.WriteLine($"  windows: looked through the HID devices in {time.ElapsedMilliseconds} ms, DSi {(road == null ? "not there" : "found")}");
        // A key without a meaning, not one that changes the volume of this PC.
        Check(SongVolume.Send(0xE8, 2) == 4, "Windows takes keys");
        using var pause = new ShortWait();
        using var a = new ManualResetEvent(false);
        using var b = new ManualResetEvent(false);
        time.Restart();
        for (int i = 0; i < 50; i++) pause.Wait(4, a, b);
        double each = time.Elapsed.TotalMilliseconds / 50;
        Console.WriteLine($"  windows: a wait of 4 ms takes {each:0.0} ms");
        Check(each is >= 3.8 and < 8, "short waits are short");
        b.Set();
        time.Restart();
        pause.Wait(1000, a, b);
        Check(time.ElapsedMilliseconds < 100, "a set event ends the wait");
    }
}
