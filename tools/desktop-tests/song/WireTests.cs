using System.Text;
using DSiMusic;
using DsiMusic.Desktop;

internal static partial class Tests
{
    private static ushort[] Picture(int seed)
    {
        var p = new ushort[96 * 96];
        var r = new Random(seed);
        for (int i = 0; i < p.Length; i++) p[i] = (ushort)r.Next(0x8000);
        return p;
    }
    private static List<WireLine> Words(int lines) => Enumerable.Range(0, lines).Select(i => new WireLine((uint)(i * 2500), $"줄 {i} 노래하는 가사 line")).ToList();

    // One clock for both sides. took: how long a report is under way.
    private sealed class Bench(int seed = 1, int first = 250)
    {
        public readonly SongSender Pc = new("DSi Music", first);
        public readonly PretendedDsi Dsi = new();
        public readonly List<SongCommand> Commands = [];
        public readonly Random Rng = new(seed);
        public long Now = 1000;
        public double Drop, Fail, LoseAnswers;
        public Func<int> Took = () => 0;
        public void Run(long ms, Func<bool>? until = null)
        {
            var report = new byte[63];
            long end = Now + ms;
            while (Now < end && until?.Invoke() != true)
            {
                while (Dsi.Out.TryDequeue(out var reply))
                    if (Rng.NextDouble() >= LoseAnswers && Pc.Received(reply, Now, out var c) && c.Kind != ReplyKind.None) Commands.Add(c);
                if (Pc.Overdue(Now, out var late)) Commands.Add(late);
                Array.Fill(report, (byte)0xee);
                if (Pc.Next(Now, 12345, report))
                {
                    int took = Took();
                    bool ok = Rng.NextDouble() >= Fail;
                    if (ok) Dsi.Take(report, Now, Rng.NextDouble() < Drop);
                    Now += took;
                    Pc.Sent(ok, Now);
                }
                int wait = Pc.Wait(Now);
                Check(wait is >= 0 and <= 1000, "a wait is never endless");
                // Answers are looked for every 8 ms.
                Now += Math.Clamp(wait, 1, 8);
            }
        }
        public byte[] Data(int kind) => Dsi.Objects[kind].Data;
        public bool All(int song) => Dsi.Songs.Count == song && Dsi.Has(4) && Dsi.Has(5);
    }

    private static void WireObjects()
    {
        var song = Wire.Song("제목", "가수", "앨범", "Player");
        Check(Encoding.UTF8.GetString(song) == "제목\0가수\0앨범\0Player\0", "four fields");
        Check(Encoding.UTF8.GetString(Wire.Song("a\0b\r\nc\u200b", " x ", "", "")) == "a b c\0x\0\0\0", "no control characters inside");
        Check(Encoding.UTF8.GetString(Wire.Song("e\u0301 \u1112\u1161\u11ab", "\ud800x", "", "")) == "é 한\0x\0\0\0", "composed, no half characters");
        for (int n = 0; n < 700; n += 7)
        {
            var s = Wire.Song(new string('가', n), new string('é', n), new string('x', n), string.Concat(Enumerable.Repeat("🎵", n / 2)));
            Check(s.Length <= 480, "a song has 480 bytes at most");
            var f = new UTF8Encoding(false, true).GetString(s).Split('\0');
            Check(f.Length == 5 && f[4] == "", "cut between characters");
        }
        // A long title alone keeps what fits.
        Check(Wire.Song(new string('a', 400), "b", "c", "d").Length == 407, "nothing is cut without need");
        Check(Wire.Hello(new string('한', 90)).Length <= 56 && Wire.Hello("DSi Music")[0] == 1, "HELLO is one piece");
        Check(Wire.Hello("a")[1] == 3 && Wire.Hello("a", true)[1] == 7, "HELLO says who counts");
        var note = Wire.Note(9, "첫 줄\r\n둘째\t줄\0");
        Check(note[0] == 4 && note[1] == 0 && Encoding.UTF8.GetString(note.AsSpan(2)) == "첫 줄\n둘째 줄", "a note keeps its lines");
        Check(Wire.Note(0, new string('가', 500)).Length == 2 + 399 && Wire.NoteBytes("가a\r\n") == 4, "400 bytes of note");
        var lyrics = Wire.Lyrics([new(5, ""), new(Wire.Untimed, "a")]);
        Check(lyrics.SequenceEqual(new byte[] { 5, 0, 0, 0, 0, 255, 255, 255, 255, 1, (byte)'a' }), "lyric lines");
        Check(Wire.Lyrics(Words(5000)).Length is > 23900 and <= 24000, "lyrics end at 24,000 bytes");
        Check(Wire.Cover(new ushort[96 * 96]).Length == 18436 && Wire.Cover(new ushort[96 * 96])[5] == 0x80, "cover");
    }

    private static void SendOrder()
    {
        var b = new Bench();
        b.Dsi.Answers = false;
        b.Run(5000);
        Check(b.Dsi.Reports == 5 && b.Dsi.Log.All(l => l.Kind == 1), "HELLO once a second until there is an answer");
        b.Dsi.Answers = true;
        b.Pc.Song("하나", "가수", "앨범", "Player");
        b.Pc.State(SongStatus.Playing, SongCan.Seek | SongCan.Next, 61000, 180000, 1, b.Now);
        b.Pc.Cover(Picture(1));
        b.Pc.Lyrics(Words(60));
        b.Run(1500, () => b.Dsi.Hellos > 5);
        long start = b.Now;
        b.Run(20, () => b.Dsi.Has(3));
        Check(b.Dsi.Songs.SequenceEqual(["하나|가수|앨범|Player"]) && b.Dsi.State.Song == b.Dsi.Objects[3].Serial, "STATE, then SONG, at once");
        Check(b.Dsi.State.Status == 1 && b.Dsi.State.Can == 3 && b.Dsi.State.Length == 180000 && b.Dsi.State.Clock == 12345, "the state");
        Check(Math.Abs(b.Dsi.State.Position - (61000 + b.Dsi.Objects[2].At - 6000)) < 60, "the position is that of the moment it is sent");
        b.Run(8000, () => b.All(1));
        Check(b.All(1) && b.Now - start < 5000, $"cover and lyrics within 5 s ({b.Now - start} ms)");
        Check(b.Data(4).AsSpan().SequenceEqual(Wire.Cover(Picture(1))) && b.Data(5).AsSpan().SequenceEqual(Wire.Lyrics(Words(60))), "nothing is changed on the way");
        Check(b.Dsi.Objects[5].At < b.Dsi.Objects[4].At && b.Dsi.Retries == 0, "words before the picture");
        // Then only a sign of life.
        int before = b.Dsi.Reports;
        b.Run(60000);
        Check(b.Dsi.Reports - before is >= 23 and <= 26, $"HELLO and STATE every 5 s ({b.Dsi.Reports - before})");
        // The same place by the clock is no news, another one is.
        before = b.Dsi.Reports;
        long at = b.Now;
        double place = 61000 + (at - 6000);
        b.Pc.State(SongStatus.Playing, SongCan.Seek | SongCan.Next, b.Dsi.State.Position + (b.Now - b.Dsi.Objects[2].At) + 100, 180000, 1, b.Now);
        b.Run(100);
        Check(b.Dsi.Reports - before <= 1, "a small difference is not sent");
        b.Pc.State(SongStatus.Playing, SongCan.Seek | SongCan.Next, 5000, 180000, 1, b.Now);
        b.Run(20);
        Check(b.Dsi.State.Position is >= 5000 and < 5030, "a jump is sent at once");
        b.Pc.State(SongStatus.Paused, SongCan.Next, 7000, 180000, 1, b.Now);
        b.Run(30);
        Check(b.Dsi.State is { Status: 2, Can: 2, Position: 7000 }, "a pause is sent at once");
        b.Run(3000);
        Check(b.Dsi.State.Position == 7000, "and stands still");
        b.Pc.State(SongStatus.Playing, SongCan.None, 179000, 180000, 1, b.Now);
        b.Run(9000);
        Check(b.Dsi.State.Position == 180000, "never behind the end");
        // Another song in the middle of a cover.
        b.Pc.Song("둘", "", "", "Player");
        b.Pc.Cover(Picture(2));
        b.Run(700);
        Check(!b.Dsi.Has(4) || b.Data(4).AsSpan().SequenceEqual(Wire.Cover(Picture(1))), "half a cover");
        b.Pc.Song("셋", "", "", "Player");
        b.Pc.State(SongStatus.Playing, SongCan.None, 0, 0, 1, b.Now);
        at = b.Now;
        b.Run(100, () => b.Dsi.Songs.Count == 3);
        Check(b.Dsi.Songs[^1] == "셋|||Player" && b.Now - at < 40, "the next song does not wait for the picture of the last one");
        int covers = b.Dsi.Log.Count(l => l.Kind == 4);
        b.Run(300);
        Check(b.Dsi.Log.Count(l => l.Kind == 4) == covers, "the old picture is not sent further");
        b.Pc.Cover(null);
        b.Pc.Lyrics(null);
        b.Run(100);
        Check(b.All(3) && b.Data(4).Length == 0 && b.Data(5).Length == 0, "0 bytes: this song has none");
        // STATE goes between the pieces of a cover.
        b.Pc.Cover(Picture(3));
        b.Run(500);
        b.Pc.State(SongStatus.Paused, SongCan.None, 500, 0, 1, b.Now);
        at = b.Now;
        b.Run(60, () => b.Dsi.State.Status == 2);
        Check(b.Now - at <= 12 && !b.Dsi.Has(4), "a pause in the middle of a cover");
        b.Pc.State(SongStatus.None, SongCan.None, 0, 0, 1, b.Now);
        b.Run(50);
        Check(b.Dsi.State is { Status: 0, Song: 0, Can: 0 }, "nothing is playing");
        b.Pc.Bye();
        b.Run(50);
        Check(b.Dsi.Log[^1].Kind == 7 && b.Pc.Done, "BYE is the last");
        int last = b.Dsi.Reports;
        b.Run(20000);
        Check(b.Dsi.Reports == last, "nothing after BYE");
        // Serials go round without 0.
        var c = new Bench(first: 253);
        for (int i = 0; i < 300; i++)
        {
            c.Pc.Song("s" + i, "", "", "");
            c.Pc.State(SongStatus.Playing, SongCan.None, 0, 0, 1, c.Now);
            c.Pc.Lyrics(null);
            c.Run(2000, () => c.Dsi.Songs.Count > 0 && c.Dsi.Songs[^1].StartsWith($"s{i}|"));
            Check(c.Dsi.Songs[^1].StartsWith($"s{i}|"), "300 songs in a row");
        }
    }

    private static void Losses()
    {
        long worst = 0;
        for (int seed = 0; seed < 60; seed++)
        {
            var b = new Bench(seed, 1 + seed * 4) { Drop = seed % 6 * .06, Fail = seed % 4 * .05, LoseAnswers = seed % 5 * .05 };
            b.Took = () => b.Rng.Next(0, 6);
            for (int song = 0; song < 3; song++)
            {
                b.Pc.Song($"곡 {song}", "a", "b", "c");
                b.Pc.State(SongStatus.Playing, SongCan.Seek, song * 1000, 200000, 1, b.Now);
                b.Pc.Lyrics(Words(40 + song));
                b.Pc.Cover(Picture(seed * 3 + song));
                long at = b.Now;
                // Nobody notices a loss at the very end, so a DSi that waits for something asks after a while.
                for (int i = 0; i < 60; i++)
                {
                    b.Run(1000, () => Is(3) && Is(5) && Is(4));
                    if (Is(3) && Is(5) && Is(4)) break;
                    if (b.Dsi.Log.Count == 0 || b.Now - b.Dsi.Log.FindLast(l => l.Kind is 3 or 4 or 5).At > 200)
                        foreach (int kind in new[] { 3, 5, 4 }) if (!Is(kind) && b.Dsi.Hellos > 0) b.Dsi.Missing(kind, b.Now);
                }
                Check(Is(3) && Is(4) && Is(5), $"everything arrives in the end (seed {seed}, song {song})");
                worst = Math.Max(worst, b.Now - at);
                bool Is(int kind) => b.Dsi.Has(kind) && b.Data(kind).AsSpan().SequenceEqual(kind switch
                { 3 => Wire.Song($"곡 {song}", "a", "b", "c"), 4 => Wire.Cover(Picture(seed * 3 + song)), _ => Wire.Lyrics(Words(40 + song)) });
            }
        }
        Check(worst < 60000, "in a sensible time");
        Console.WriteLine($"  losses: up to 30 % dropped, 15 % failed and 20 % of the answers lost, slowest song {worst} ms");
    }

    private static void Silence()
    {
        // The PC sleeps for an hour: everything is told again.
        var b = new Bench();
        b.Pc.Song("하나", "", "", "");
        b.Pc.State(SongStatus.Paused, SongCan.None, 5000, 60000, 1, b.Now);
        b.Pc.Lyrics(Words(3));
        b.Pc.Cover(Picture(1));
        b.Run(8000, () => b.All(1));
        b.Now += 3600_000;
        b.Dsi.Objects.Clear();
        b.Dsi.Gone = true;
        b.Run(8000, () => b.All(2));
        Check(b.All(2) && b.Dsi.State.Position == 5000, "after a sleep the song is there again");
        // The cable was pulled in the middle of a cover.
        b.Pc.Song("둘", "", "", "");
        b.Pc.Cover(Picture(2));
        b.Pc.Lyrics(null);
        b.Run(900);
        b.Pc.Reset();
        b.Dsi.Forget();
        b.Dsi.Songs.Clear();
        b.Run(8000, () => b.All(1));
        Check(b.All(1) && b.Data(4).AsSpan().SequenceEqual(Wire.Cover(Picture(2))) && b.Dsi.Songs[0].StartsWith("둘"), "after the cable came back");
        // The DSi forgot everything and asks for the name only: words and picture come too.
        b.Pc.Lyrics(Words(4));
        b.Run(8000, () => b.Dsi.Has(5));
        b.Run(12000);
        b.Dsi.Objects.Clear();
        b.Dsi.Want(3);
        b.Run(8000, () => b.Dsi.Has(4));
        Check(b.Dsi.Has(3) && b.Dsi.Has(5) && b.Dsi.Has(4), "asked for the name of an old song");
        // Only the name was lost: the picture is not sent twice.
        int pieces = b.Dsi.Log.Count(l => l.Kind == 4);
        b.Run(5000);
        b.Dsi.Want(3);
        b.Run(3000);
        Check(b.Dsi.Log.Count(l => l.Kind == 4) == pieces, "asked for the name of a new one");
        // A wish the player does not follow: the true place comes after a second, not after five.
        b.Pc.State(SongStatus.Playing, SongCan.Seek, 20000, 60000, 1, b.Now);
        b.Run(100);
        int states = b.Dsi.Log.Count(l => l.Kind == 2);
        b.Dsi.Seek(50000);
        b.Run(1000);
        Check(b.Dsi.Log.Count(l => l.Kind == 2) == states, "nothing new at first");
        b.Run(200);
        Check(b.Dsi.Log.Count(l => l.Kind == 2) == states + 1 && b.Dsi.State.Position is > 21000 and < 21500, "a wish that was not followed");
    }

    private static void NotesWay()
    {
        var b = new Bench();
        Check(!b.Pc.Note(0, "x"), "no note without a DSi");
        b.Run(50);
        Check(b.Pc.KeepsNotes && b.Pc.Note(2, "장보기\n우유") && !b.Pc.Note(1, "zwei"), "one note at a time");
        b.Run(100);
        Check(b.Dsi.Notes.SequenceEqual([(2, "장보기\n우유")]) && b.Commands.Count(c => c is { Kind: ReplyKind.NoteDone, Value: 0 }) == 1, "a note, without any song");
        b.Dsi.RefusesNotes = true;
        Check(b.Pc.Note(1, new string('가', 200)), "the next one");
        b.Run(200);
        Check(b.Commands[^1] is { Kind: ReplyKind.NoteDone, Value: 2 } && b.Dsi.Notes[^1].Text.Length == 133, "refused");
        // Its answer carries the number of the note, whatever the other messages have.
        while (b.Dsi.Objects[6].Serial != b.Dsi.Own) b.Dsi.Say(8);
        b.Run(50);
        int nexts = b.Commands.Count(c => c.Kind == ReplyKind.Next);
        Check(b.Pc.Note(3, "one"), "a note with the next number");
        b.Run(200);
        Check(b.Commands[^1].Kind == ReplyKind.NoteDone && !b.Pc.NoteUnderWay, "answered");
        b.Dsi.Say(8);
        b.Run(20);
        Check(b.Commands.Count(c => c.Kind == ReplyKind.Next) == nexts + 1, "a key with the number of the note");
        b.Dsi.Say(8);
        b.Run(20);
        Check(b.Pc.Note(3, "two") && b.Dsi.Own == b.Dsi.Objects[6].Serial % 255 + 1, "a note with the number of the last key");
        b.Run(200);
        Check(b.Commands[^1].Kind == ReplyKind.NoteDone && !b.Pc.NoteUnderWay && b.Commands.Count(c => c.Kind == ReplyKind.Next) == nexts + 2, "answered too");
        b.Dsi.AnswersNotes = false;
        b.Pc.Note(1, "x");
        b.Run(100);
        b.Dsi.Out.Enqueue([6, (byte)(b.Dsi.Objects[6].Serial - 1), 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0]);
        b.Run(100);
        Check(b.Pc.NoteUnderWay, "a late answer to an old note is not one to this");
        b.Run(9000);
        Check(b.Commands[^1] == new SongCommand(ReplyKind.NoteDone, (uint)NoteResult.NoAnswer) && !b.Pc.NoteUnderWay, "no answer");
        // The answer got lost: the same note once more, under the same number.
        int kept = b.Dsi.Notes.Count;
        Check(b.Pc.Note(4, "again"), "the next note");
        b.Run(1000);
        byte serial = b.Dsi.Objects[6].Serial;
        b.Dsi.AnswersNotes = true;
        b.Dsi.RefusesNotes = false;
        b.Run(2500);
        Check(b.Commands[^1] is { Kind: ReplyKind.NoteDone, Value: 0 } && b.Dsi.Objects[6].Serial == serial && b.Dsi.Notes.Count == kept + 1, "answered the second time, kept once");
        b.Pc.Note(1, "x");
        Check(b.Pc.Reset() && !b.Pc.NoteUnderWay, "lost with the cable");
        // Losses do not make two of one.
        for (int seed = 0; seed < 40; seed++)
        {
            var c = new Bench(seed) { Drop = .3, Fail = .2 };
            c.Run(8000, () => c.Pc.Answered);
            for (int i = 0; i < 5; i++)
            {
                c.Pc.Note(i, $"{i} " + new string('x', 150));
                c.Run(12000, () => !c.Pc.NoteUnderWay);
            }
            Check(c.Dsi.Notes.Select(n => n.Colour).SequenceEqual(c.Dsi.Notes.Select(n => n.Colour).Distinct()), "no note twice");
        }
    }

    private static void AskedFor()
    {
        var b = new Bench();
        b.Pc.Song("하나", "", "", "");
        b.Pc.State(SongStatus.Playing, SongCan.None, 0, 60000, 1, b.Now);
        b.Run(100);
        b.Dsi.Seek(42000);
        var seek = b.Dsi.Out.Peek();
        b.Dsi.Out.Enqueue(seek);
        b.Dsi.Out.Enqueue(seek);
        foreach (int k in new[] { 4, 5, 8, 9 }) b.Dsi.Say(k);
        b.Run(30);
        Check(b.Commands.SequenceEqual([new(ReplyKind.Seek, 42000), new(ReplyKind.Pause), new(ReplyKind.Play), new(ReplyKind.Next), new(ReplyKind.Previous)]),
            "each wish once, also when its report came three times");
        b.Commands.Clear();
        foreach (int steps in new[] { 3, -2, 0, 127, -128 }) b.Dsi.Say(10, (byte)(sbyte)steps);
        b.Dsi.Say(11);
        b.Dsi.Say(12);
        b.Run(30);
        Check(b.Commands.Select(c => (c.Kind, c.Steps)).SequenceEqual([(ReplyKind.Volume, 3), (ReplyKind.Volume, -2), (ReplyKind.Volume, 127), (ReplyKind.Volume, -128), (ReplyKind.Mute, 0)]), "volume and mute, nothing for no step and for an unknown letter");
        Check(string.Join(' ', b.Commands.Select(SongVolume.Keys)) == "(175, 3) (174, 2) (175, 50) (174, 50) (173, 1)", "as keys of a keyboard");
        // WANT for something that has not been found yet waits for it.
        b.Dsi.Want(4);
        b.Run(100);
        Check(!b.Dsi.Has(4), "nothing yet");
        b.Pc.Cover(Picture(5));
        b.Run(5000, () => b.Dsi.Has(4));
        byte serial = b.Dsi.Objects[4].Serial;
        b.Dsi.Want(4);
        b.Run(300, () => b.Dsi.Objects[4].Serial != serial);
        Check(b.Dsi.Objects[4].Serial != serial, "the picture again, under a new number");
        // It let a part go by and asks in the middle.
        b.Run(5000, () => b.Dsi.Has(4) && b.Pc.Progress(WireKind.Cover) == 1);
        b.Pc.Cover(Picture(6));
        b.Run(300);
        serial = b.Dsi.Objects[4].Serial;
        b.Now += 4000;
        b.Dsi.Want(4);
        b.Run(50);
        Check(b.Dsi.Objects[4].Serial != serial && !b.Dsi.Has(4), "from the start again");
        // A DSi that asks all the time still gets the end.
        for (int i = 0; i < 100 && !b.Dsi.Has(4); i++) { b.Dsi.Want(4); b.Run(50); }
        Check(b.Dsi.Has(4), "asking too often does no harm");
        serial = b.Dsi.Objects[3].Serial;
        b.Dsi.Want(3);
        b.Dsi.Want(2);
        b.Dsi.Want(1);
        int hellos = b.Dsi.Hellos;
        b.Run(100);
        Check(b.Dsi.Songs.Count == 2 && b.Dsi.Objects[3].Serial == serial && b.Dsi.Hellos == hellos + 1, "the same song under the same number");
    }

    private static void Noise()
    {
        // Answers full of nonsense: no crash, no endless sending, no rule broken.
        for (int seed = 0; seed < 200; seed++)
        {
            var b = new Bench(seed);
            b.Pc.Song("하나", "", "", "");
            b.Pc.State(SongStatus.Playing, SongCan.None, 0, 60000, 1, b.Now);
            b.Pc.Lyrics(Words(5));
            b.Pc.Cover(Picture(1));
            b.Run(40);
            for (int i = 0; i < 60; i++)
            {
                var r = new byte[b.Rng.Next(8) == 0 ? b.Rng.Next(15) : 15];
                b.Rng.NextBytes(r);
                if (r.Length > 2 && b.Rng.Next(2) == 0) { r[0] = (byte)b.Rng.Next(12); r[2] = (byte)b.Rng.Next(10); if (r.Length > 5) r[5] = (byte)b.Rng.Next(72); }
                // A RETRY for the object that is under way, with any place.
                if (r.Length == 15 && r[0] == 2 && b.Dsi.Objects.TryGetValue(r[2], out var o)) r[1] = o.Serial;
                // A place that was never asked for tears a hole, which the DSi then reports itself.
                b.Dsi.Out.Enqueue(r);
                b.Run(30);
            }
            b.Run(1000);
        }
        // Always the same piece missing.
        var c = new Bench();
        c.Pc.Song("하나", "", "", "");
        c.Pc.Cover(Picture(1));
        c.Pc.State(SongStatus.Playing, SongCan.None, 0, 60000, 1, c.Now);
        c.Run(300);
        for (int i = 0; i < 100; i++) { c.Dsi.Out.Enqueue([2, c.Dsi.Objects[4].Serial, 4, 0, 56, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0]); c.Run(40); }
        int before = c.Dsi.Log.Count(l => l.Kind == 4);
        c.Dsi.Out.Enqueue([2, c.Dsi.Objects[4].Serial, 4, 0, 56, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0]);
        c.Run(1000);
        Check(c.Dsi.Log.Count(l => l.Kind == 4) == before, "a piece that never gets through is given up");
    }
}
