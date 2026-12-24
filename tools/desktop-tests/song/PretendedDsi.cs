using System.Buffers.Binary;
using System.Text;
using DSiMusic;

// The other side of the protocol, written from its description and not from
// the sender: every rule that is broken ends the test.
internal sealed class PretendedDsi
{
    internal sealed class Whole { public byte Serial; public byte[] Data = []; public int Got; public bool Done; public long At; }
    internal readonly Dictionary<int, Whole> Objects = [];
    internal readonly List<(long At, int Kind)> Log = [];
    internal readonly List<string> Songs = [];
    internal readonly List<(int Colour, string Text)> Notes = [];
    internal readonly Queue<byte[]> Out = new();
    internal readonly Dictionary<int, HashSet<byte>> Seen = [];
    internal byte Own;                                  // the number of its last own message
    internal bool Answers = true, KeepsNotes = true, AnswersNotes = true, RefusesNotes;
    internal bool Lossy; // a STATE may be missing
    internal bool Air;                                  // Wi-Fi: many reports at once, and a pause for files
    internal bool Gone;                                 // forgotten, after 12 s of silence
    internal int Hellos, Retries, Reports;
    internal long Last = -1000;
    internal (int Status, int Can, int Song, uint Position, uint Length, uint Clock) State;
    private long lastRetry = -1000;
    private readonly HashSet<byte> done = [];

    internal static void Rule(bool kept, string rule) { if (!kept) throw new InvalidOperationException("rule broken: " + rule); }
    internal void Say(int kind, params byte[] data)
    {
        Own = Own == 255 ? (byte)1 : (byte)(Own + 1);
        var r = new byte[15];
        r[0] = (byte)kind; r[1] = Own;
        data.CopyTo(r, 2);
        Out.Enqueue(r);
    }
    internal void Want(int kind) => Say(7, (byte)kind);
    // The rest of what has begun, or all of it.
    internal void Missing(int kind, long now)
    {
        if (Objects.TryGetValue(kind, out var o) && !o.Done) Retry(kind, o, now);
        else Want(kind);
    }
    private void Retry(int kind, Whole o, long now)
    {
        lastRetry = now;
        Retries++;
        Out.Enqueue([2, o.Serial, (byte)kind, 0, (byte)o.Got, (byte)(o.Got >> 8), 0, 0, 0, 0, 0, 0, 0, 0, 0]);
    }
    internal void Seek(uint ms) { var d = new byte[4]; BinaryPrimitives.WriteUInt32LittleEndian(d, ms); Say(3, d); }

    // lost: the report was on the wire, but this side did not get to it.
    internal void Take(ReadOnlySpan<byte> r, long now, bool lost = false)
    {
        Rule(r.Length == 63, "a report has 63 bytes");
        Rule(Air || now - Last >= 4, "one report every 4 ms at most");
        Rule(Air || Last < 0 || now - Last <= 12000 || Gone, "not silent for 12 s");
        if (Air && Last >= 0 && now - Last > 12000) Objects.Clear();
        Last = now;
        Reports++;
        int kind = r[0], serial = r[1], total = BinaryPrimitives.ReadUInt16LittleEndian(r[2..]), at = BinaryPrimitives.ReadUInt16LittleEndian(r[4..]), n = r[6];
        Rule(kind is >= 1 and <= 7, "a known kind");
        Rule(serial != 0, "a serial is 1..255");
        Rule(n <= 56 && at + n <= total, "a piece lies inside its object");
        Rule(total == 0 ? at == 0 && n == 0 : n > 0, "no empty piece of something");
        Rule(at + n == total || n == 56, "only the last piece is short");
        Rule(r[(7 + n)..].IndexOfAnyExcept((byte)0) < 0, "nothing behind the data");
        Rule(total <= (kind switch { 1 => 56, 2 => 16, 3 => 480, 4 => 18436, 5 => 24000, 6 => 402, _ => 0 }), "no larger than agreed");
        Rule(Answers && Hellos > 0 || kind == 1, "only HELLO before the answer");
        if (lost) { Lossy = true; return; }
        Log.Add((now, kind));
        var o = Objects.TryGetValue(kind, out var old) && old.Serial == serial ? old : null;
        if (o == null || at == 0 && o.Done)
        {
            // Another object of the kind, or the same one from the start again.
            o = Objects[kind] = new Whole { Serial = (byte)serial, Data = new byte[total] };
        }
        Rule(o.Data.Length == total, "an object keeps its size");
        if (at != o.Got)
        {
            // Whole already: a piece that went twice is no news.
            if (o.Done || at < o.Got) return;
            if (now - lastRetry < 10) return;
            Retry(kind, o, now);
            return;
        }
        r.Slice(7, n).CopyTo(o.Data.AsSpan(at));
        o.Got += n;
        if (o.Got < total) return;
        o.Done = true;
        o.At = now;
        Finished(kind, o);
    }

    private void Finished(int kind, Whole o)
    {
        var d = o.Data.AsSpan();
        switch (kind)
        {
            case 1:
                Rule(d[0] == 1 && d.Length > 2, "HELLO has a version and a name");
                Hellos++;
                Gone = false;
                if (Answers) Say(1, 1, (byte)(KeepsNotes ? 1 : 0));
                break;
            case 2:
                Rule(d.Length == 16 && d[0] <= 3 && d[1] <= 15 && d[3] == 0, "STATE has 16 bytes and known values");
                State = (d[0], d[1], d[2], BinaryPrimitives.ReadUInt32LittleEndian(d[4..]), BinaryPrimitives.ReadUInt32LittleEndian(d[8..]), BinaryPrimitives.ReadUInt32LittleEndian(d[12..]));
                Rule(State.Length == 0 || State.Position <= State.Length, "the position lies in the song");
                break;
            case 3:
                var fields = Text(d).Split('\0');
                Rule(fields.Length == 5 && fields[4].Length == 0, "SONG has four fields, each ended by 0");
                Rule(Lossy || Objects.TryGetValue(2, out var s) && s.Data[2] == o.Serial, "STATE names the song before SONG");
                Songs.Add(string.Join("|", fields[..4]));
                break;
            case 4:
                if (d.Length == 0) break;
                Rule(d.Length == 18436 && d[0] == 96 && d[1] == 0 && d[2] == 96 && d[3] == 0, "COVER is 96 x 96");
                for (int i = 5; i < d.Length; i += 2) Rule((d[i] & 0x80) != 0, "every pixel has bit 15");
                break;
            case 5:
                for (int i = 0; i < d.Length;)
                {
                    Rule(i + 5 <= d.Length && i + 5 + d[i + 4] <= d.Length, "LYRICS lines are whole");
                    Text(d.Slice(i + 5, d[i + 4]));
                    i += 5 + d[i + 4];
                }
                break;
            case 6:
                Rule(d.Length > 2 && d[0] <= 4 && d[1] == 0, "NOTE has a colour and a text");
                if (done.Add(o.Serial)) Notes.Add((d[0], Text(d[2..])));
                // The serial of the note, not one of our own.
                if (AnswersNotes) Out.Enqueue([6, o.Serial, (byte)(RefusesNotes ? 2 : KeepsNotes ? 0 : 1), 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0]);
                break;
        }
    }
    private static string Text(ReadOnlySpan<byte> d)
    {
        try { return new UTF8Encoding(false, true).GetString(d); }
        catch (DecoderFallbackException) { throw new InvalidOperationException("rule broken: UTF-8 is cut between characters"); }
    }
    internal bool Has(int kind) => Objects.TryGetValue(kind, out var o) && o.Done;
    internal void Forget() { Objects.Clear(); Out.Clear(); Hellos = 0; Last = -1000; Gone = false; }
}
