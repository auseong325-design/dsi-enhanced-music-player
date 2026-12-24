using DsiMusic.Wifi;

// A paired link with a DSi at its end, without a network: it can be slow, cut,
// busy with files, too old or without memory.
internal sealed class PretendedAir : IDeviceLink
{
    public event Action<LinkView>? Changed { add { } remove { } }
    public readonly PretendedDsi Dsi = new() { Air = true };
    public ILinkGuest? Guest { get => guest; set => guest = value; }
    private volatile ILinkGuest? guest;
    public volatile bool Up, Old, Full, Files;
    public volatile int Delay = 2, CutAfter = -1, Turns, Largest;
    private volatile bool over;
    private readonly Task session;

    public PretendedAir() => session = Task.Run(Session);
    private async Task Session()
    {
        for (bool was = false; !over; )
        {
            if (Up != was)
            {
                was = Up;
                if (was) lock (Dsi) Dsi.Forget();
                else guest?.Left();
            }
            if (Up && !Files && guest is { Due: true } g)
                try { await g.Turn(Exchange); }
                catch (IOException) { Up = false; }
            else await Task.Delay(Up && !Files ? 60 : 5);
        }
    }
    private async Task<byte[]> Exchange(ReadOnlyMemory<byte> reports)
    {
        Turns++;
        Largest = Math.Max(Largest, reports.Length);
        PretendedDsi.Rule(reports.Length <= 15872 && reports.Length % 63 == 0, "whole reports in one request");
        await Task.Delay(Delay);
        if (Old) throw new DeviceError("old", status: 2);
        if (Full) throw new DeviceError("full", status: 8);
        if (CutAfter >= 0 && CutAfter-- == 0) throw new IOException("cut");
        lock (Dsi)
        {
            for (int at = 0; at < reports.Length; at += 63) Dsi.Take(reports.Span.Slice(at, 63), DSiMusic.SongLink.Now);
            byte[] said = [.. Dsi.Out.SelectMany(r => r)];
            Dsi.Out.Clear();
            return said;
        }
    }
    public void Tell(Action<PretendedDsi> say) { lock (Dsi) say(Dsi); }
    public bool Ask(Func<PretendedDsi, bool> ask) { lock (Dsi) return ask(Dsi); }
    public LinkView View => new(true, Up, true, "", "", "", "", "", 0, 0, "", [], "", 0, 0, 0, 0, "", Files, "");
    public IReadOnlyList<Adapter> Adapters() => [];
    public void Start(Adapter adapter) { }
    public void Pair(string root) { }
    public void Stop() => Up = false;
    public void Browse(string folder) { }
    public void Receive(RemoteEntry[] entries) { }
    public void Control(Transport command) { }
    public void Seek(uint milliseconds) { }
    public void SetVolume(int decibels) { }
    public void ApplyTheme(string id) { }
    public void Tracks(RemoteEntry[] entries, bool play) { }
    public void Send(string[] localFiles, string target, IReadOnlyCollection<string>? photoResults = null) { }
    public void Cancel() { }
    public void SetInbox(string folder) { }
    public void Dispose()
    {
        over = true;
        session.Wait(5000);
        if (session.IsFaulted) throw session.Exception!;
    }
}
