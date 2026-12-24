using System.Runtime.InteropServices;

namespace DsiMusic.Desktop;

// The little of COM and of the Windows Runtime that NowPlaying.cs needs. A method
// is called by its place in its interface; the places and ids are those in the
// metadata of Windows itself (System32\WinMetadata). Places 0 to 2 are IUnknown,
// 3 to 5 IInspectable. One value holds one reference and gives it back in Dispose.
internal readonly unsafe struct Com : IDisposable
{
    internal const int Failed = unchecked((int)0x80004005);
    private const int MaxText = 4096;
    private static int held;
    private readonly nint p;

    internal Com(nint reference)
    {
        p = reference;
        if (p != 0) Interlocked.Increment(ref held);
    }
    public void Dispose()
    {
        if (p == 0) return;
        Interlocked.Decrement(ref held);
        Marshal.Release(p);
    }
    /// <summary>References that nobody has given back yet, for the tests.</summary>
    internal static int Held => Volatile.Read(ref held);
    internal bool None => p == 0;
    internal nint Pointer => p;

    private void* At(int place) => p != 0 ? (*(void***)p)[place] : throw new COMException("nothing there", Failed);
    internal static void Ok(int result) { if (result < 0) throw new COMException(null, result); }

    // Methods with one result, and those with one number before it.
    internal T Value<T>(int place) where T : unmanaged
    {
        T value = default;
        Ok(((delegate* unmanaged<nint, T*, int>)At(place))(p, &value));
        return value;
    }
    internal bool Flag(int place) => Value<byte>(place) != 0;
    internal Com Get(int place) => new(Value<nint>(place));
    internal nint Value(int place, uint number)
    {
        nint value = 0;
        Ok(((delegate* unmanaged<nint, uint, nint*, int>)At(place))(p, number, &value));
        return value;
    }
    internal Com Get(int place, uint number) => new(Value(place, number));
    internal Com Get(int place, long number)
    {
        nint value = 0;
        Ok(((delegate* unmanaged<nint, long, nint*, int>)At(place))(p, number, &value));
        return new(value);
    }
    internal Com Get(int place, Com other, uint number, int kind)
    {
        nint value = 0;
        Ok(((delegate* unmanaged<nint, nint, uint, int, nint*, int>)At(place))(p, other.p, number, kind, &value));
        return new(value);
    }
    internal string Text(int place)
    {
        nint text = Value<nint>(place);
        if (text == 0) return "";
        try
        {
            char* first = WindowsGetStringRawBuffer(text, out uint length);
            return new string(first, 0, (int)Math.Min(length, MaxText));
        }
        finally { WindowsDeleteString(text); }
    }
    internal void Do(int place) => Ok(((delegate* unmanaged<nint, int>)At(place))(p));
    internal int Ask(int place, void* first, void* second) => ((delegate* unmanaged<nint, void*, void*, int>)At(place))(p, first, second);

    internal Com As(in Guid type)
    {
        Ok(Marshal.QueryInterface(p != 0 ? p : throw new COMException("nothing there", Failed), type, out nint other));
        return new(other);
    }

    /// <summary>What makes the objects of a class, or its static methods.</summary>
    internal static Com Factory(string name, in Guid type)
    {
        Ok(WindowsCreateString(name, name.Length, out nint text));
        try
        {
            Ok(RoGetActivationFactory(text, type, out nint factory));
            return new(factory);
        }
        finally { WindowsDeleteString(text); }
    }

    private static readonly Guid asyncInfo = new("00000036-0000-0000-c000-000000000046");
    /// <summary>
    /// Waits for an operation, on a worker only. Its result can be taken after this.
    /// One that takes too long is told to stop.
    /// </summary>
    internal void Finish(int patience, WaitHandle stop)
    {
        const int Status = 7, Error = 8, Cancel = 9;
        using var info = As(asyncInfo);
        long end = Environment.TickCount64 + patience;
        for (int tries = 0; ; tries++)
        {
            switch (info.Value<int>(Status))
            {
                case 1: return;
                case 0: break;
                case 2: throw new COMException("cancelled", Failed);
                default:
                    int error = info.Value<int>(Error);
                    throw new COMException("failed", error < 0 ? error : Failed);
            }
            bool stopped = stop.WaitOne(tries < 10 ? 1 : 10);
            if (!stopped && Environment.TickCount64 < end) continue;
            info.Do(Cancel);
            throw stopped ? new OperationCanceledException() : new TimeoutException();
        }
    }

    [DllImport("combase.dll", ExactSpelling = true)]
    private static extern int RoGetActivationFactory(nint name, in Guid type, out nint factory);
    [DllImport("combase.dll", ExactSpelling = true, CharSet = CharSet.Unicode)]
    private static extern int WindowsCreateString(string text, int length, out nint made);
    [DllImport("combase.dll", ExactSpelling = true)]
    private static extern int WindowsDeleteString(nint text);
    [DllImport("combase.dll", ExactSpelling = true)]
    private static extern char* WindowsGetStringRawBuffer(nint text, out uint length);
}
