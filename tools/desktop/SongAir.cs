// The paired Wi-Fi link as another road for the song of this PC. In the quiet
// moments between its own requests the link takes one batch of messages along;
// the answer brings what the DSi has to say. The cable comes first.
using DSiMusic;
using DsiMusic.Wifi;

namespace DsiMusic.Desktop;

internal sealed class AirRoads : ISongRoads, ILinkGuest, IDisposable
{
    // Milliseconds between two questions when there is nothing to say: no key of the DSi waits longer.
    internal const int Every = 250;
    // Messages in one batch, 4 KiB. The DSi has them within a frame or two, also while it plays a song of its own.
    internal const int Most = 64;
    // Until a DSi without memory is asked again, and how long the link waits for the messages.
    private const int Crowded = 15000, Come = 150, Build = 2000;
    private static readonly byte[] farewell = Farewell();
    private readonly IDeviceLink link;
    private readonly object gate = new();
    private Road? road;
    private long next, crowded = long.MinValue;
    private bool old, goodbye;

    internal AirRoads(IDeviceLink link) { this.link = link; link.Guest = this; }
    public void Dispose()
    {
        if (link.Guest == this) link.Guest = null;
        Left();
    }

    private static byte[] Farewell()
    {
        var report = new byte[DSiMusic.Wire.Report];
        (report[0], report[1]) = ((byte)WireKind.Bye, 1);
        return report;
    }

    public ISongRoad? Open(out RoadFault fault)
    {
        fault = RoadFault.None;
        if (!link.View.Connected) return null;
        lock (gate)
        {
            if (old) fault = RoadFault.Old;
            else if (SongLink.Now < crowded) fault = RoadFault.Full;
            else return road = new Road(this);
            return null;
        }
    }

    // ---- On the thread of the link -------------------------------------------

    public bool Due { get { lock (gate) return goodbye || road != null && (road.Urgent || SongLink.Now >= next); } }

    public async Task Turn(Func<ReadOnlyMemory<byte>, Task<byte[]>> song)
    {
        Road? to;
        bool leaving;
        lock (gate)
        {
            to = road;
            leaving = goodbye && to == null;
            goodbye = false;
        }
        try
        {
            byte[]? batch = leaving ? farewell : to == null ? null : await to.Invite().ConfigureAwait(false);
            if (batch == null) return;
            byte[] said = await song(batch).ConfigureAwait(false);
            to?.Answer(said);
        }
        catch (DeviceError e)
        {
            // Only this request was refused. The link goes on without the song.
            lock (gate)
            {
                if (e.Invalid) old = true;
                else crowded = SongLink.Now + Crowded;
                if (road == to) road = null;
            }
            to?.Fail(e.Invalid ? RoadFault.Old : RoadFault.Full);
        }
        catch
        {
            to?.Fail(RoadFault.Gone);
            throw;
        }
        finally { lock (gate) next = SongLink.Now + Every; }
    }

    public void Left()
    {
        Road? was;
        lock (gate)
        {
            was = road;
            road = null;
            old = goodbye = false;
            crowded = long.MinValue;
        }
        was?.Fail(RoadFault.Gone);
    }

    private void Close(Road which, bool silent)
    {
        lock (gate)
        {
            if (road != which) return;
            road = null;
            goodbye = silent;
        }
    }

    // ---- On the thread of the song --------------------------------------------

    private sealed class Road(AirRoads roads) : ISongRoad
    {
        private readonly ManualResetEvent arrived = new(false);
        private readonly ManualResetEventSlim over = new(false);
        private readonly Queue<byte[]> letters = new();
        private TaskCompletionSource<byte[]?>? turn;
        private bool taken, bye;
        private RoadFault fault;
        private volatile bool urgent;

        internal bool Urgent => urgent;
        public int Most => AirRoads.Most;
        public bool Air => true;
        // The link neither loses a message nor changes their order.
        public SongPace Pace => default;
        public WaitHandle Arrived => arrived;

        /// <summary>The next batch. Null: nobody came for the turn.</summary>
        internal async Task<byte[]?> Invite()
        {
            TaskCompletionSource<byte[]?> mine = new(TaskCreationOptions.RunContinuationsAsynchronously);
            lock (letters)
            {
                if (fault != RoadFault.None) return null;
                turn = mine;
                taken = false;
                over.Reset();
                arrived.Set();
            }
            foreach (int wait in new[] { Come, Build })
            {
                if (await Task.WhenAny(mine.Task, Task.Delay(wait)).ConfigureAwait(false) == mine.Task) break;
                lock (letters)
                    if (!taken || wait == Build) { turn = null; mine.TrySetResult(null); }
            }
            return await mine.Task.ConfigureAwait(false);
        }

        public bool Turn(bool hurry)
        {
            lock (letters)
            {
                if (turn == null || fault != RoadFault.None) { urgent = hurry; return false; }
                urgent = false;
                return taken = true;
            }
        }

        public RoadFault Send(ReadOnlySpan<byte> reports)
        {
            for (int at = 0; at < reports.Length; at += DSiMusic.Wire.Report) bye |= reports[at] == (byte)WireKind.Bye;
            lock (letters)
            {
                if (fault != RoadFault.None) return fault;
                if (turn == null || !turn.TrySetResult(reports.ToArray())) return RoadFault.Gone;
            }
            over.Wait();
            lock (letters) return fault;
        }

        internal void Answer(byte[] said)
        {
            lock (letters)
            {
                for (int at = 0; at + DSiMusic.Wire.Reply <= said.Length; at += DSiMusic.Wire.Reply) letters.Enqueue(said[at..(at + DSiMusic.Wire.Reply)]);
                turn = null;
            }
            over.Set();
        }

        internal void Fail(RoadFault why)
        {
            lock (letters)
            {
                if (fault == RoadFault.None) fault = why;
                turn?.TrySetResult(null);
                turn = null;
                arrived.Set();
            }
            over.Set();
        }

        public bool Receive(Span<byte> reply, out RoadFault why)
        {
            lock (letters)
            {
                why = fault;
                if (letters.TryDequeue(out var letter)) { letter.CopyTo(reply); return true; }
                if (turn == null && fault == RoadFault.None) arrived.Reset();
                return false;
            }
        }

        public void Dispose()
        {
            bool silent;
            lock (letters) silent = fault == RoadFault.None && !bye;
            roads.Close(this, silent);
            Fail(RoadFault.Gone);
        }
    }
}

/// <summary>Both roads to a DSi. With a cable there Wi-Fi stays quiet.</summary>
internal sealed class SongRoads(ISongRoads cable, AirRoads air) : ISongRoads, IDisposable
{
    public ISongRoad? Open(out RoadFault fault)
    {
        if (cable.Open(out var first) is { } road) { fault = first; return road; }
        if (air.Open(out fault) is { } other) return other;
        if (first != RoadFault.None) fault = first;
        return null;
    }
    public ISongRoad? Better(ISongRoad now) => now.Air ? cable.Open(out _) : null;
    public void Dispose() => air.Dispose();
}
