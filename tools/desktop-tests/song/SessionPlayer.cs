using System.Collections.Concurrent;
using System.Runtime.InteropServices;
using DsiMusic.Desktop;

// A player that makes no sound, with a hidden window, as Windows sees any other
// one. The same small COM layer as the app, from the other side.
internal sealed unsafe class SessionPlayer : IDisposable
{
    internal const int Playing = 3, Paused = 4;    // MediaPlaybackStatus
    internal readonly ConcurrentQueue<string> Wishes = new();
    private System.Windows.Forms.Form? window;
    private Com controls, more;
    private readonly List<nint> handlers = [];

    internal SessionPlayer()
    {
        using var ready = new ManualResetEventSlim();
        Exception? fault = null;
        var loop = new Thread(() =>
        {
            try
            {
                window = new() { ShowInTaskbar = false };
                using var windows = Com.Factory("Windows.Media.SystemMediaTransportControls", new("ddb0472d-c911-4a1f-86d9-dc3d71a95f5a"));
                var type = new Guid("99fa3ff4-1742-42a6-902e-087d41f965ec");
                nint made = 0;
                Com.Ok(((delegate* unmanaged<nint, nint, Guid*, nint*, int>)(*(void***)windows.Pointer)[6])(windows.Pointer, window.Handle, &type, &made));
                controls = new(made);
                more = controls.As(new("ea98d2f6-7f3c-4af2-a586-72889808efb1"));
                Listen(controls, 32, new Button(this), typeof(IButtonPressed));
                Listen(more, 13, new Place(this), typeof(IPlaceWanted));
            }
            catch (Exception e) { fault = e; }
            ready.Set();
            if (fault == null) System.Windows.Forms.Application.Run();
        }) { IsBackground = true };
        loop.SetApartmentState(ApartmentState.STA);
        loop.Start();
        Tests.Check(ready.Wait(5000) && fault == null, "a window for the pretended player: " + fault);
        foreach (int place in new[] { 11, 13, 17, 27 }) Put(controls, place, 1);     // enabled, play, pause, next
    }

    internal void Status(int status) => Put(controls, 7, status);
    internal void Enabled(bool on) => Put(controls, 11, on ? 1 : 0);
    internal void Song(string title, byte[]? picture)
    {
        using var show = controls.Get(8);
        show.Do(16);
        Put(show, 7, 1);
        using (var music = show.Get(12))
        {
            Put(music, 7, title);
            Put(music, 11, "Pretended Artist");
            using var album = music.As(new("00368462-97d3-44b9-b00f-008afcefaf18"));
            Put(album, 7, "Pretended Album");
        }
        if (picture != null)
        {
            using var stop = new ManualResetEvent(false);
            using var streams = Com.Factory("Windows.Storage.Streams.InMemoryRandomAccessStream", new("00000035-0000-0000-c000-000000000046"));
            using var made = streams.Get(6);
            using var stream = made.As(new("905a0fe1-bc53-11df-8c49-001e4fc686da"));
            using var output = made.As(new("905a0fe6-bc53-11df-8c49-001e4fc686da"));
            using var factory = Com.Factory("Windows.Storage.Streams.Buffer", new("71af914d-c10f-484b-bc50-14bc623b3a27"));
            using var room = factory.Get(6, (uint)picture.Length);
            using (var memory = room.As(new("905a0fef-bc53-11df-8c49-001e4fc686da"))) Marshal.Copy(picture, 0, memory.Value<nint>(3), picture.Length);
            Put(room, 8, picture.Length);
            nint operation = 0;
            Com.Ok(output.Ask(6, (void*)room.Pointer, &operation));
            using (var writing = new Com(operation)) writing.Finish(2000, stop);
            Put(stream, 11, 0);
            using var references = Com.Factory("Windows.Storage.Streams.RandomAccessStreamReference", new("857309dc-3fbf-4e7d-986f-ef3b1a07a964"));
            nint reference = 0;
            Com.Ok(references.Ask(8, (void*)stream.Pointer, &reference));
            using var thumbnail = new Com(reference);
            Put(show, 11, thumbnail.Pointer);
        }
        show.Do(17);
    }
    internal void Time(double at, double length)
    {
        using var factory = Com.Factory("Windows.Media.SystemMediaTransportControlsTimelineProperties", new("00000035-0000-0000-c000-000000000046"));
        using var made = factory.Get(6);
        using var line = made.As(new("5125316a-c3a2-475b-8507-93534dc88f15"));
        foreach (var (place, seconds) in new[] { (7, 0), (9, length), (11, 0), (13, length), (15, at) }) Put(line, place, (nint)(seconds * 10_000_000));
        Put(more, 12, line.Pointer);
    }

    // On x64 a number, a switch and a reference are handed over in the same way.
    private static void Put(Com to, int place, nint value) => Com.Ok(((delegate* unmanaged<nint, nint, int>)(*(void***)to.Pointer)[place])(to.Pointer, value));
    private static void Put(Com to, int place, string text)
    {
        fixed (char* first = text)
        {
            Com.Ok(WindowsCreateString(first, text.Length, out nint made));
            try { Put(to, place, made); }
            finally { WindowsDeleteString(made); }
        }
    }
    private void Listen(Com to, int place, object handler, Type type)
    {
        nint mine = Marshal.GetComInterfaceForObject(handler, type);
        handlers.Add(mine);
        long token = 0;
        Com.Ok(to.Ask(place, (void*)mine, &token));
    }

    // TypedEventHandler of the two events. The ids are made from the names of their types.
    [ComImport, Guid("0557e996-7b23-5bae-aa81-ea0d671143a4"), InterfaceType(ComInterfaceType.InterfaceIsIUnknown)]
    private interface IButtonPressed { [PreserveSig] int Invoke(nint sender, nint args); }
    [ComImport, Guid("44e34f15-bdc0-50a7-ace4-39e91fb753f1"), InterfaceType(ComInterfaceType.InterfaceIsIUnknown)]
    private interface IPlaceWanted { [PreserveSig] int Invoke(nint sender, nint args); }
    private static T Read<T>(nint args) where T : unmanaged
    {
        T value = default;
        Com.Ok(((delegate* unmanaged<nint, T*, int>)(*(void***)args)[6])(args, &value));
        return value;
    }
    private sealed class Button(SessionPlayer of) : IButtonPressed
    {
        public int Invoke(nint sender, nint args) { of.Wishes.Enqueue(Read<int>(args) switch { 0 => "Play", 1 => "Pause", 6 => "Next", 7 => "Previous", var other => other.ToString() }); return 0; }
    }
    private sealed class Place(SessionPlayer of) : IPlaceWanted
    {
        public int Invoke(nint sender, nint args) { of.Wishes.Enqueue("Seek " + Read<long>(args) / 10000); return 0; }
    }

    public void Dispose()
    {
        window!.Invoke(() => { more.Dispose(); controls.Dispose(); window.Dispose(); System.Windows.Forms.Application.ExitThread(); });
        foreach (nint h in handlers) Marshal.Release(h);
    }

    [DllImport("combase.dll", ExactSpelling = true)]
    private static extern int WindowsCreateString(char* text, int length, out nint made);
    [DllImport("combase.dll", ExactSpelling = true)]
    private static extern int WindowsDeleteString(nint text);
}
