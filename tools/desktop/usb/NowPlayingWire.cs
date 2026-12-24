// The song of this PC on a DSi: the messages, version 1. Nothing here calls
// Windows or knows of a cable, so another road can carry the same pieces.
// One thread at a time; whoever owns the road does the locking.
#nullable enable
using System;
using System.Buffers.Binary;
using System.Collections.Generic;
using System.Text;

namespace DSiMusic
{
    internal enum WireKind : byte { None, Hello, State, Song, Cover, Lyrics, Note, Bye }
    internal enum ReplyKind : byte { None, Hello, Retry, Seek, Pause, Play, NoteDone, Want, Next, Previous, Volume, Mute }
    internal enum SongStatus : byte { None, Playing, Paused, Stopped }
    [Flags]
    internal enum SongCan : byte { None = 0, Seek = 1, Next = 2, Previous = 4, Pause = 8 }
    /// <summary>What became of a note. The last two are never sent by a DSi.</summary>
    internal enum NoteResult : byte { Saved, Shown, Refused, NoAnswer = 254, Lost = 255 }

    internal readonly record struct WireLine(uint Ms, string Text);
    /// <summary>What the DSi asks for. Value: milliseconds of a SEEK, a NoteResult or the steps of a VOLUME.</summary>
    internal readonly record struct SongCommand(ReplyKind Kind, uint Value = 0)
    {
        /// <summary>Presses of a volume key, less than 0: down.</summary>
        public int Steps => (int)Value;
    }

    /// <summary>The objects, as bytes.</summary>
    internal static class Wire
    {
        internal const int Report = 63, Head = 7, Piece = 56, Reply = 15;
        internal const int SongLimit = 480, LyricsLimit = 24000, NoteLimit = 400, CoverSide = 96;
        internal const int CoverBytes = 4 + 2 * CoverSide * CoverSide;
        internal const uint Untimed = 0xffffffff;
        internal const byte Version = 1;

        internal static byte[] Hello(string name, bool counts = false)
        {
            // Notes and seeking; 4: what is heard is written down here. The DSi has room for 32 bytes of name.
            byte[] text = Cut(Clean(name, false), 32);
            return [Version, (byte)(counts ? 7 : 3), .. text];
        }

        internal static byte[] State(SongStatus status, SongCan can, byte song, uint position, uint length, uint localTime)
        {
            var data = new byte[16];
            data[0] = (byte)status;
            data[1] = (byte)can;
            data[2] = song;
            BinaryPrimitives.WriteUInt32LittleEndian(data.AsSpan(4), position);
            BinaryPrimitives.WriteUInt32LittleEndian(data.AsSpan(8), length);
            BinaryPrimitives.WriteUInt32LittleEndian(data.AsSpan(12), localTime);
            return data;
        }

        internal static byte[] Song(string title, string artist, string album, string player)
        {
            string[] fields = [Clean(title, false), Clean(artist, false), Clean(album, false), Clean(player, false)];
            // Only when all of it does not fit, the title keeps the most room.
            int all = 4;
            foreach (string f in fields) all += Encoding.UTF8.GetByteCount(f);
            int[] room = all <= SongLimit ? [SongLimit, SongLimit, SongLimit, SongLimit] : [220, 120, 100, 36];
            var data = new List<byte>(Math.Min(all, SongLimit));
            for (int i = 0; i < 4; i++)
            {
                data.AddRange(Cut(fields[i], room[i]));
                data.Add(0);
            }
            return data.ToArray();
        }

        internal static byte[] Cover(ReadOnlySpan<ushort> pixels)
        {
            if (pixels.Length != CoverSide * CoverSide) throw new ArgumentException("A cover has 96 x 96 pixels.", nameof(pixels));
            var data = new byte[CoverBytes];
            BinaryPrimitives.WriteUInt16LittleEndian(data, CoverSide);
            BinaryPrimitives.WriteUInt16LittleEndian(data.AsSpan(2), CoverSide);
            for (int i = 0; i < pixels.Length; i++) BinaryPrimitives.WriteUInt16LittleEndian(data.AsSpan(4 + 2 * i), (ushort)(pixels[i] | 0x8000));
            return data;
        }

        // Lines that no longer fit are left out at the end, never in the middle.
        internal static byte[] Lyrics(IEnumerable<WireLine> lines)
        {
            var data = new List<byte>();
            Span<byte> head = stackalloc byte[4];
            foreach (var line in lines)
            {
                byte[] text = Cut(Clean(line.Text, false), 255);
                if (data.Count + 5 + text.Length > LyricsLimit) break;
                BinaryPrimitives.WriteUInt32LittleEndian(head, line.Ms);
                data.AddRange(head);
                data.Add((byte)text.Length);
                data.AddRange(text);
            }
            return data.ToArray();
        }

        internal static byte[] Note(int colour, string text) => [(byte)Math.Clamp(colour, 0, 4), 0, .. Cut(Clean(text, true), NoteLimit)];
        /// <summary>Bytes of the 400 that a note takes.</summary>
        internal static int NoteBytes(string text) => Encoding.UTF8.GetByteCount(Clean(text, true));

        // One spelling for composed Hangul and accents, no control characters and
        // no halves of a character. A note keeps its line ends.
        internal static string Clean(string text, bool lines)
        {
            var clean = new StringBuilder(text.Length);
            bool gap = false;
            foreach (var rune in text.Replace("\r\n", "\n").Replace('\r', '\n').EnumerateRunes())
            {
                int c = rune.Value;
                if (c == 0xfffd || c is 0xfeff or 0x200b or >= 0x202a and <= 0x202e or >= 0x2066 and <= 0x2069) continue;
                if (lines && c == '\n') { clean.Append('\n'); gap = false; continue; }
                if (c < 32 || c is >= 127 and < 160) { gap = true; continue; }
                if (gap && clean.Length > 0 && clean[^1] is not (' ' or '\n')) clean.Append(' ');
                gap = false;
                clean.Append(rune.ToString());
            }
            return clean.ToString().Normalize(NormalizationForm.FormC).Trim();
        }

        /// <summary>UTF-8 of at most this many bytes, cut between characters.</summary>
        internal static byte[] Cut(string text, int most)
        {
            byte[] all = Encoding.UTF8.GetBytes(text);
            if (all.Length <= most) return all;
            int n = most;
            while (n > 0 && (all[n] & 0xc0) == 0x80) n--;
            return all[..n];
        }
    }

    /// <summary>Milliseconds between two reports, between two pieces of a cover, and after a RETRY until older answers are in.</summary>
    internal readonly record struct SongPace(int Gap, int Cover, int Drain)
    {
        // The sound comes first.
        internal static readonly SongPace Cable = new(4, 8, 24);
    }

    /// <summary>
    /// The side of the PC: what is to be sent, in which order and when, and what
    /// the answers mean. Time is in milliseconds of any steady clock.
    /// </summary>
    internal sealed class SongSender
    {
        internal const int HelloFirst = 1000, HelloLater = 5000, StateEvery = 5000, StateOdd = 1000;
        // The DSi forgets the song after 12 s without a message.
        internal const int Forgotten = 10000, NoteWait = 2700, NoteTimes = 3, SeekCheck = 1100;
        private const int Stubborn = 24, Restart = 4000;

        private sealed class Item(byte first)
        {
            public byte Serial = first;
            public byte[]? Data;            // null: not known yet, nothing is said
            public int At;
            public bool Open;               // pieces are left
            public long Hold, Began = long.MinValue / 2, Ended = long.MinValue / 2;
            public int Asked, Tries;
            public void Start(bool fresh)
            {
                if (fresh) Serial = Serial == 255 ? (byte)1 : (byte)(Serial + 1);
                At = Tries = 0;
                Asked = -1;
                Hold = 0;
                Open = Data != null;
            }
        }

        private readonly Item[] items = new Item[8];
        private readonly byte[] hello;
        private long helloAt, stateAt, seekAt, spoken = -1, noteSent = -1, pacing = long.MinValue / 2;
        private bool stateDue, bye, heard;
        private byte lastHeard;
        private WireKind current;
        private int currentSize;
        private SongStatus status;
        private SongCan can;
        private double position, rate = 1;
        private uint length;
        private long positionAt;
        private int noteTimes;

        public SongSender(string name, int? firstSerial = null)
        {
            hello = Wire.Hello(name);
            // A restarted program must not repeat the number the DSi still remembers.
            for (int i = 0; i < items.Length; i++) items[i] = new((byte)(firstSerial ?? Random.Shared.Next(1, 256)));
        }

        public SongPace Pace { get; set; } = SongPace.Cable;
        /// <summary>This PC keeps the history of its songs: the DSi must not count them as well. Told at once.</summary>
        public bool Counts
        {
            get => (hello[1] & 4) != 0;
            set
            {
                if (value == Counts) return;
                hello[1] ^= 4;
                helloAt = 0;
            }
        }
        /// <summary>The DSi has answered a HELLO of this connection.</summary>
        public bool Answered { get; private set; }
        /// <summary>The DSi can keep notes, not only show them.</summary>
        public bool KeepsNotes { get; private set; }
        public bool Done { get; private set; }
        public byte SongSerial => items[(int)WireKind.Song].Serial;
        public bool NoteUnderWay => items[(int)WireKind.Note].Open || noteSent >= 0;
        /// <summary>How much of the song, its words and its picture is over there, 0 to 1.</summary>
        public double Share
        {
            get
            {
                int all = 0, done = 0;
                foreach (var kind in new[] { WireKind.Song, WireKind.Lyrics, WireKind.Cover })
                {
                    var i = items[(int)kind];
                    if (i.Data == null) continue;
                    all += i.Data.Length;
                    done += i.Open ? i.At : i.Data.Length;
                }
                return all == 0 ? 1 : (double)done / all;
            }
        }
        /// <summary>How much of an object is over there, 0 to 1. Nothing to send counts as 1.</summary>
        public double Progress(WireKind kind)
        {
            var i = items[(int)kind];
            return i.Data == null || !i.Open || i.Data.Length == 0 ? 1 : (double)i.At / i.Data.Length;
        }

        // ---- What is there to say ------------------------------------------

        /// <summary>A new song. Words and picture of the last one are not sent any further.</summary>
        public void Song(string title, string artist, string album, string player)
        {
            Put(WireKind.Song, Wire.Song(title, artist, album, player));
            foreach (var kind in new[] { WireKind.Lyrics, WireKind.Cover })
            {
                items[(int)kind].Data = null;
                items[(int)kind].Open = false;
            }
            stateDue = true;
        }
        /// <summary>Null: this song has none.</summary>
        public void Lyrics(IEnumerable<WireLine>? lines) => Put(WireKind.Lyrics, lines == null ? [] : Wire.Lyrics(lines));
        /// <summary>96 x 96 pixels BGR555. Null: this song has none.</summary>
        public void Cover(ushort[]? pixels) => Put(WireKind.Cover, pixels == null ? [] : Wire.Cover(pixels));

        public void State(SongStatus now, SongCan controls, double ms, uint total, double speed, long at)
        {
            speed = speed is > 0 and < 16 ? speed : 1;
            // What the DSi believes by its own clock.
            bool jump = now != SongStatus.None && Math.Abs(Position(at) - ms) > 350;
            if (now != status || controls != can || total != length || speed != rate || jump) stateDue = true;
            (status, can, position, length, rate, positionAt) = (now, controls, ms, total, speed, at);
        }

        /// <summary>False: the last one is still under way.</summary>
        public bool Note(int colour, string text)
        {
            if (!Answered || NoteUnderWay) return false;
            Put(WireKind.Note, Wire.Note(colour, text));
            noteTimes = 0;
            return true;
        }
        public void Bye() => bye = true;

        private double Position(long now)
        {
            double ms = position + (status == SongStatus.Playing ? (now - positionAt) * rate : 0);
            return Math.Clamp(ms, 0, length > 0 ? length : 0xfffffffe);
        }

        private void Put(WireKind kind, byte[] data)
        {
            items[(int)kind].Data = data;
            items[(int)kind].Start(true);
        }

        /// <summary>A new connection: nobody has heard anything yet. True: a note got lost.</summary>
        public bool Reset()
        {
            bool lost = NoteUnderWay;
            Answered = heard = Done = bye = KeepsNotes = false;
            helloAt = stateAt = seekAt = 0;
            spoken = noteSent = -1;
            items[(int)WireKind.Note].Open = false;
            items[(int)WireKind.Note].Data = null;
            current = WireKind.None;
            Renew();
            return lost;
        }
        private void Renew()
        {
            foreach (var kind in new[] { WireKind.Song, WireKind.Lyrics, WireKind.Cover }) items[(int)kind].Start(true);
            stateDue = true;
        }

        // ---- Sending ---------------------------------------------------------

        // Short messages go between the pieces of long ones. A cover comes last.
        private static readonly WireKind[] order = [WireKind.Song, WireKind.Note, WireKind.Lyrics, WireKind.Cover];

        private bool Ready(WireKind kind, long now)
        {
            var i = items[(int)kind];
            return i.Open && now >= i.Hold && (kind != WireKind.Cover || now >= pacing + Pace.Cover);
        }

        /// <summary>
        /// The next report, if one is due. Call Sent with its fate before asking again.
        /// localTime: seconds since 2000 on the clock of this PC.
        /// </summary>
        public bool Next(long now, uint localTime, Span<byte> report)
        {
            if (Done || now < pacing + Pace.Gap) return false;
            // A sleep of the PC or a long stall: over there the song is forgotten.
            if (Answered && spoken >= 0 && now - spoken > Forgotten) { Renew(); helloAt = now; spoken = now; }
            if (bye) return Whole(WireKind.Bye, [], report);
            if (now >= helloAt) return Whole(WireKind.Hello, hello, report);
            if (!Answered) return false;
            if (stateDue || now >= stateAt)
                return Whole(WireKind.State, Wire.State(status, status == SongStatus.None ? SongCan.None : can,
                    status == SongStatus.None ? (byte)0 : SongSerial, (uint)Position(now), length, localTime), report);
            foreach (var kind in order)
            {
                // Without a song there is nothing that words or a picture belong to.
                if (!Ready(kind, now) || (status == SongStatus.None && kind != WireKind.Note)) continue;
                Fill(kind, items[(int)kind], report);
                return true;
            }
            return false;
        }

        private bool Whole(WireKind kind, byte[] data, Span<byte> report)
        {
            var i = items[(int)kind];
            i.Data = data;
            i.Start(true);
            Fill(kind, i, report);
            return true;
        }

        private void Fill(WireKind kind, Item i, Span<byte> report)
        {
            report = report[..Wire.Report];
            report.Clear();
            int n = Math.Min(Wire.Piece, i.Data!.Length - i.At);
            report[0] = (byte)kind;
            report[1] = i.Serial;
            BinaryPrimitives.WriteUInt16LittleEndian(report[2..], (ushort)i.Data.Length);
            BinaryPrimitives.WriteUInt16LittleEndian(report[4..], (ushort)i.At);
            report[6] = (byte)n;
            i.Data.AsSpan(i.At, n).CopyTo(report[Wire.Head..]);
            current = kind;
            currentSize = n;
        }

        /// <summary>What became of the report from Next. One that failed comes again.</summary>
        public void Sent(bool ok, long now)
        {
            pacing = now;
            if (current == WireKind.None) return;
            var kind = current;
            current = WireKind.None;
            if (!ok) return;
            spoken = now;
            var i = items[(int)kind];
            switch (kind)
            {
                case WireKind.Hello: helloAt = now + (Answered ? HelloLater : HelloFirst); i.Open = false; return;
                case WireKind.State: 
                    stateAt = now + (rate == 1 ? StateEvery : StateOdd);
                    if (now < seekAt) stateAt = Math.Min(stateAt, seekAt);
                    stateDue = i.Open = false;
                    return;
                case WireKind.Bye: Done = true; return;
            }
            if (i.At == 0) i.Began = now;
            i.At += currentSize;
            if (i.At < i.Data!.Length) return;
            i.Open = false;
            i.Ended = now;
            if (kind == WireKind.Note) noteSent = now;
        }

        /// <summary>Milliseconds until Next can have something, at most a second.</summary>
        public int Wait(long now)
        {
            if (Done) return 1000;
            long at = helloAt;
            if (bye || (Answered && stateDue)) at = now;
            else if (Answered)
            {
                at = Math.Min(at, stateAt);
                foreach (var kind in order)
                {
                    var i = items[(int)kind];
                    if (!i.Open || (status == SongStatus.None && kind != WireKind.Note)) continue;
                    at = Math.Min(at, Math.Max(i.Hold, kind == WireKind.Cover ? pacing + Pace.Cover : now));
                }
                if (noteSent >= 0) at = Math.Min(at, noteSent + NoteWait);
            }
            return (int)Math.Clamp(Math.Max(at, pacing + Pace.Gap) - now, 0, 1000);
        }

        /// <summary>A note that nobody has answered. The same number again is answered, but not kept twice.</summary>
        public bool Overdue(long now, out SongCommand command)
        {
            command = new(ReplyKind.NoteDone, (uint)NoteResult.NoAnswer);
            if (noteSent < 0 || now < noteSent + NoteWait) return false;
            noteSent = -1;
            if (++noteTimes >= NoteTimes) return true;
            items[(int)WireKind.Note].Start(false);
            return false;
        }

        // ---- Answers -----------------------------------------------------------

        /// <summary>One report of the DSi. True: the command is for the player or the window.</summary>
        public bool Received(ReadOnlySpan<byte> reply, long now, out SongCommand command)
        {
            command = default;
            if (reply.Length < Wire.Reply) return false;
            var kind = (ReplyKind)reply[0];
            byte serial = reply[1];
            if (kind == ReplyKind.Retry) { Retry((WireKind)reply[2], serial, BinaryPrimitives.ReadUInt16LittleEndian(reply[4..]), now); return false; }
            if (kind is ReplyKind.None or > ReplyKind.Mute) return false;
            if (kind == ReplyKind.NoteDone)
            {
                // Its serial is that of the note, and an old note may be answered late.
                if (!NoteUnderWay || serial != items[(int)WireKind.Note].Serial || reply[2] > (byte)NoteResult.Refused) return false;
                items[(int)WireKind.Note].Open = false;
                noteSent = -1;
                command = new(kind, reply[2]);
                return true;
            }
            // The same report twice is one wish.
            if (heard && serial == lastHeard) return false;
            heard = true;
            lastHeard = serial;
            switch (kind)
            {
                case ReplyKind.Hello:
                    if (reply[2] == 0) return false;
                    KeepsNotes = (reply[3] & 1) != 0;
                    if (Answered) return false;
                    Answered = true;
                    helloAt = now + HelloLater;
                    spoken = now;
                    Renew();
                    return true;
                case ReplyKind.Want:
                    Want((WireKind)reply[2], now);
                    return false;
                case ReplyKind.Volume:
                    command = new(kind, (uint)(sbyte)reply[2]);
                    return command.Steps != 0;
                case ReplyKind.Seek:
                    // It goes by its own wish for a moment. If the player did not follow, this tells.
                    seekAt = now + SeekCheck;
                    stateAt = Math.Min(stateAt, seekAt);
                    command = new(kind, BinaryPrimitives.ReadUInt32LittleEndian(reply[2..]));
                    return true;
                default:
                    command = new(kind);
                    return true;
            }
        }

        private void Retry(WireKind kind, byte serial, int offset, long now)
        {
            if (kind is not (WireKind.Song or WireKind.Cover or WireKind.Lyrics or WireKind.Note)) return;
            var i = items[(int)kind];
            if (i.Data == null || i.Serial != serial || offset > i.Data.Length) return;
            // Nothing is missing over there.
            if (offset == i.Data.Length)
            {
                if (i.Open && kind == WireKind.Note) noteSent = now;
                i.Open = false;
                return;
            }
            // Two pieces that never get through are no reason to try for ever.
            i.Tries = offset > i.Asked ? 0 : i.Tries + 1;
            i.Asked = Math.Max(i.Asked, offset);
            if (i.Tries > Stubborn) { i.Open = false; return; }
            i.At = offset;
            i.Open = true;
            if (kind == WireKind.Note) noteSent = -1;
            if (now >= i.Hold) i.Hold = now + Pace.Drain;
        }

        private void Want(WireKind kind, long now)
        {
            if (kind == WireKind.Hello) { helloAt = now; return; }
            if (kind == WireKind.State) { stateDue = true; return; }
            if (kind is not (WireKind.Song or WireKind.Cover or WireKind.Lyrics)) return;
            var i = items[(int)kind];
            if (i.Data == null) return;
            if (kind == WireKind.Song) stateDue = true;
            // It let the first pieces go by. Asking more often than this must not
            // keep it from ever getting the end.
            if (i.Open && (i.At == 0 || now < i.Began + Restart)) return;
            // What was complete over there long ago is forgotten as well.
            if (kind == WireKind.Song)
                foreach (var other in new[] { items[(int)WireKind.Lyrics], items[(int)WireKind.Cover] })
                    if (other.Data != null && !other.Open && now >= other.Ended + Forgotten) other.Start(true);
            i.Start(kind != WireKind.Song);
        }
    }
}
