using System.Collections.Concurrent;
using System.Diagnostics;
using DSiMusic;
using DsiMusic.Desktop;

internal static partial class Tests
{
    // The song over the paired link: batches, the cable first, files between, and a link that is cut.
    private static void AirThread()
    {
        using var air = new PretendedAir { Delay = 25 };
        var cable = new PretendedCable();
        var asked = new ConcurrentQueue<SongCommand>();
        var link = new SongLink(new SongRoads(cable, new AirRoads(air)), "DSi Music");
        link.Asked += asked.Enqueue;
        link.Song("하나", "가수", "", "Player");
        link.Status(SongStatus.Playing, SongCan.Seek, 1000, 200000, 1, SongLink.Now);
        link.Cover(Picture(1));
        link.Lyrics(Words(60));
        Thread.Sleep(100);
        Check(link.State == SongLinkState.Searching && air.Turns == 0, "no link, no song");

        var time = Stopwatch.StartNew();
        air.Up = true;
        link.LookNow();
        Check(Until(() => air.Ask(d => d.Has(3))), "the song");
        long title = time.ElapsedMilliseconds;
        Check(Until(() => air.Ask(d => d.Has(4) && d.Has(5))), "cover and words");
        Check(link.State == SongLinkState.Linked && link.OnAir && link.KeepsNotes && air.Dsi.Retries == 0, "linked over the air, nothing twice");
        Console.WriteLine($"  air: title after {title} ms, all after {time.ElapsedMilliseconds} ms in {air.Turns} requests of {air.Largest} bytes at most, 25 ms each");
        Check(title < 1000 && time.ElapsedMilliseconds < 3000 && air.Turns < 20, "in few requests");

        // Nothing new: a question now and then.
        int before = air.Turns;
        Thread.Sleep(2000);
        Check(air.Turns - before is >= 5 and <= 10, $"quiet: {air.Turns - before} questions in 2 s");
        air.Tell(d => { d.Seek(90000); d.Say(4); });
        time.Restart();
        Check(Until(() => asked.Contains(new(ReplyKind.Seek, 90000)) && asked.Contains(new(ReplyKind.Pause))) && time.ElapsedMilliseconds < 420, $"wishes of the DSi {time.ElapsedMilliseconds}");
        time.Restart();
        link.Status(SongStatus.Paused, SongCan.Seek, 90000, 200000, 1, SongLink.Now);
        Check(Until(() => air.Ask(d => d.State.Status == 2)) && time.ElapsedMilliseconds < 250, $"a pause of the PC does not wait for the next question {time.ElapsedMilliseconds}");
        Check(link.Note(3, "안녕") && !link.Note(3, "zwei") && Until(() => asked.Any(a => a is { Kind: ReplyKind.NoteDone, Value: 0 })) && air.Ask(d => d.Notes[^1] == (3, "안녕")), "a note");

        // Files go first. The rest of the cover comes behind them.
        air.Delay = 60;
        link.Cover(Picture(2));
        Check(Until(() => air.Ask(d => d.Objects.TryGetValue(4, out var o) && !o.Done && o.Got > 0)), "half a cover");
        air.Files = true;
        Thread.Sleep(100);
        before = air.Turns;
        int got = 0;
        air.Tell(d => got = d.Objects[4].Got);
        link.Song("둘", "", "", "Player");
        link.Cover(Picture(3));
        Thread.Sleep(900);
        Check(air.Turns == before && got > 0 && link.State == SongLinkState.Linked, "quiet while files are sent");
        air.Files = false;
        time.Restart();
        Check(Until(() => air.Ask(d => d.Songs[^1].StartsWith("둘") && d.Has(4))) && time.ElapsedMilliseconds < 1500, "it goes on behind them");

        // The cable comes first, and Wi-Fi is told goodbye.
        cable.Plugged = true;
        Check(Until(() => link.State == SongLinkState.Linked && !link.OnAir), "the cable takes over");
        Check(Until(() => air.Ask(d => d.Log[^1].Kind == 7)), "BYE over Wi-Fi");
        before = air.Turns;
        Check(Until(() => { lock (cable.Dsi) return cable.Dsi.Has(4) && cable.Dsi.Songs[^1].StartsWith("둘"); }) && air.Turns == before, "all of it over the cable, Wi-Fi is quiet");
        cable.Pull();
        Check(Until(() => link.State == SongLinkState.Linked && link.OnAir), "and back");

        // Cut in the middle of a cover, again and again.
        air.Delay = 3;
        link.Lyrics(Words(60));
        for (int i = 0; i < 20; i++)
        {
            link.Cover(Picture(4 + i));
            air.CutAfter = i % 7;
            Check(Until(() => !air.Up), "cut " + i);
            Check(Until(() => link.State == SongLinkState.Searching), "no link any more");
            air.Up = true;
            link.LookNow();
            Check(Until(() => link.State == SongLinkState.Linked), "linked again");
        }
        Check(Until(() => air.Ask(d => d.Has(4) && d.Has(3) && d.Has(5))), "whole after 20 cuts");

        // A player that does not know the song is asked once in a session.
        air.Up = false;
        Check(Until(() => link.State == SongLinkState.Searching), "off");
        air.Old = true;
        air.Up = true;
        Check(Until(() => link.State == SongLinkState.Old), "an older player");
        before = air.Turns;
        link.LookNow();
        Thread.Sleep(2500);
        Check(air.Turns == before && air.Up, "asked once, the link stays");
        air.Up = air.Old = false;
        Check(Until(() => link.State == SongLinkState.Searching), "the next session");
        air.Full = air.Up = true;
        Check(Until(() => link.State == SongLinkState.Full), "no memory over there");
        before = air.Turns;
        link.LookNow();
        Thread.Sleep(2500);
        Check(air.Turns == before && air.Up, "not asked all the time");
        air.Up = air.Full = false;
        Thread.Sleep(50);
        air.Up = true;
        Check(Until(() => air.Ask(d => d.Has(4))), "there is room again");

        // Off: a goodbye, and nothing more.
        link.Dispose();
        Check(Until(() => air.Guest == null) && air.Ask(d => d.Log[^1].Kind == 7), "BYE at the end");
        before = air.Turns;
        Thread.Sleep(400);
        Check(air.Turns == before, "quiet when it is off");
        // An answer that does not come holds up nobody.
        var second = new SongLink(new SongRoads(cable, new AirRoads(air)), "DSi Music");
        air.Delay = 3000;
        Thread.Sleep(300);
        time.Restart();
        for (int i = 0; i < 200; i++) second.Status(SongStatus.Playing, SongCan.Seek, i * 1000, 200000, 1, SongLink.Now);
        second.Dispose();
        Check(time.ElapsedMilliseconds < 1000, "closing does not wait for Wi-Fi");
        air.Delay = 1;
    }
}
