using System.Collections.Concurrent;
using System.Diagnostics;
using DSiMusic;

// A cable with a DSi at its end that can be pulled, refused and held up.
internal sealed class PretendedCable : ISongRoads
{
    public readonly PretendedDsi Dsi = new();
    public volatile bool Plugged, Refuses;
    public volatile int Hold = 0, Stalls = 0, Opened;
    public readonly ConcurrentQueue<double> Times = new();
    private readonly ManualResetEvent arrived = new(false);
    private Road? road;
    public ISongRoad? Open(out RoadFault fault)
    {
        fault = RoadFault.None;
        if (!Plugged) return null;
        if (Refuses) { fault = RoadFault.Refused; return null; }
        PretendedDsi.Rule(road == null || road.Closed, "the last handle was closed first");
        Opened++;
        lock (Dsi) Dsi.Forget();
        return road = new Road(this);
    }
    public void Pull() { Plugged = false; arrived.Set(); }
    public void Tell(Action<PretendedDsi> say) { lock (Dsi) say(Dsi); arrived.Set(); }
    private sealed class Road(PretendedCable cable) : ISongRoad
    {
        public bool Closed;
        private long last = -1000;
        private int busy;
        public WaitHandle Arrived => cable.arrived;
        public RoadFault Send(ReadOnlySpan<byte> report)
        {
            PretendedDsi.Rule(!Closed && Interlocked.Exchange(ref busy, 1) == 0, "one report at a time");
            try
            {
                if (!cable.Plugged) return RoadFault.Gone;
                if (cable.Hold > 0) Thread.Sleep(cable.Hold);
                if (cable.Stalls > 0) { cable.Stalls--; return RoadFault.Busy; }
                long now = SongLink.Now;
                lock (cable.Dsi)
                {
                    cable.Times.Enqueue(Stopwatch.GetTimestamp() * 1000d / Stopwatch.Frequency);
                    PretendedDsi.Rule(now - last >= 4, "4 ms between two reports");
                    last = now;
                    cable.Dsi.Take(report, now);
                    if (cable.Dsi.Out.Count > 0) cable.arrived.Set();
                }
                return RoadFault.None;
            }
            finally { busy = 0; }
        }
        public bool Receive(Span<byte> reply, out RoadFault fault)
        {
            fault = cable.Plugged ? RoadFault.None : RoadFault.Gone;
            lock (cable.Dsi)
            {
                if (cable.Plugged && cable.Dsi.Out.TryDequeue(out var r)) { r.CopyTo(reply); return true; }
                cable.arrived.Reset();
            }
            return false;
        }
        public void Dispose() => Closed = true;
    }
}
