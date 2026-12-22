using System.Runtime.InteropServices;

namespace DsiMusic.Desktop;

// What the display panel shows while music plays. Every value comes from the
// samples of the song itself, never from a microphone or another program.
internal interface IMeter
{
    /// <summary>Levels at this time, 0..1. False while there is nothing to show yet.</summary>
    bool Read(double seconds, Span<float> bands, out float left, out float right);
    /// <summary>One trace of the waveform at this time, -1..1.</summary>
    bool Wave(double seconds, Span<float> points);
}

internal static class Meter
{
    internal const int Bands = 20, Points = 64;
    private const double Low = 45, High = 15500, Floor = -62, Top = -9;

    // Band levels of one block of mono samples. Loudness falls with frequency
    // in music: a gentle tilt keeps the upper bands alive, as on real units.
    internal static void Analyze(ReadOnlySpan<float> mono, int rate, Span<float> bands, Fft fft)
    {
        fft.Transform(mono);
        double step = rate / (double)fft.Size;
        for (int b = 0; b < Bands; b++)
        {
            double from = Low * Math.Pow(High / Low, b / (double)Bands), to = Low * Math.Pow(High / Low, (b + 1d) / Bands);
            int first = Math.Max(1, (int)Math.Round(from / step)), last = Math.Max(first, (int)Math.Round(to / step) - 1);
            double peak = 0;
            for (int k = first; k <= Math.Min(last, fft.Size / 2 - 1); k++) peak = Math.Max(peak, fft.Power[k]);
            double db = 10 * Math.Log10(peak + 1e-12) + 9 * (b / (Bands - 1d)) - 3;
            bands[b] = (float)Math.Clamp((db - Floor) / (Top - Floor), 0, 1);
        }
    }

    /// <summary>A peak sample value (0..1) on the scale of the L/R level bars.</summary>
    internal static float Level(double peak) => (float)Math.Clamp(1 + Math.Log10(Math.Max(peak, 1e-6)) / 2.4, 0, 1);

    internal sealed class Fft
    {
        internal readonly int Size;
        internal readonly double[] Power;
        private readonly double[] re, im, window, cos, sin;
        internal Fft(int size)
        {
            Size = size;
            Power = new double[size / 2];
            re = new double[size]; im = new double[size];
            window = new double[size]; cos = new double[size / 2]; sin = new double[size / 2];
            for (int i = 0; i < size; i++) window[i] = .5 - .5 * Math.Cos(2 * Math.PI * i / size);
            for (int i = 0; i < size / 2; i++) (sin[i], cos[i]) = Math.SinCos(-2 * Math.PI * i / size);
        }
        // Radix 2. A full-scale sine reads 1 (0 dB) in its own bin.
        internal void Transform(ReadOnlySpan<float> x)
        {
            for (int i = 0, j = 0; i < Size; i++)
            {
                re[j] = i < x.Length ? x[i] * window[i] : 0;
                im[j] = 0;
                int bit = Size >> 1;
                for (; (j & bit) != 0 && bit > 0; bit >>= 1) j ^= bit;
                j |= bit;
            }
            for (int span = 2; span <= Size; span <<= 1)
                for (int at = 0, half = span / 2, turn = Size / span; at < Size; at += span)
                    for (int k = 0; k < half; k++)
                    {
                        int p = at + k, q = p + half;
                        double c = cos[k * turn], s = sin[k * turn];
                        double r = re[q] * c - im[q] * s, m = re[q] * s + im[q] * c;
                        re[q] = re[p] - r; im[q] = im[p] - m;
                        re[p] += r; im[p] += m;
                    }
            double unit = 16d / ((double)Size * Size);
            for (int k = 0; k < Power.Length; k++) Power[k] = (re[k] * re[k] + im[k] * im[k]) * unit;
        }
    }
}

// Decodes the current song once, faster than it plays, with the codecs of
// Windows and keeps 30 small frames for every second. The player itself does
// not hand out samples. Seeking needs nothing more: the table is by time.
internal sealed class SongSpectrum : IMeter, IDisposable
{
    internal const int Rate = 30;
    private const int Frame = Meter.Bands + 2 + Meter.Points, Block = 1024, Limit = Rate * 60 * 60 * 4;
    private readonly byte[]?[] blocks = new byte[(Limit + Block - 1) / Block][];
    private readonly CancellationTokenSource stop = new();
    private volatile int count;
    internal Task Work { get; }
    internal int Count => count;
    internal bool Finished => Work.IsCompleted;

    internal SongSpectrum(string path)
    {
        var token = stop.Token;
        Work = Task.Factory.StartNew(() =>
        {
            Thread.CurrentThread.Priority = ThreadPriority.BelowNormal;
            try { Decode(path, token); }
            // No codec or a damaged file: the player reports it, the panel stays idle.
            catch (Exception e) when (e is COMException or IOException or InvalidCastException or InvalidDataException
                                      or OperationCanceledException or UnauthorizedAccessException) { }
        }, CancellationToken.None, TaskCreationOptions.LongRunning, TaskScheduler.Default);
    }

    public void Dispose() => stop.Cancel();

    private ReadOnlySpan<byte> At(double seconds)
    {
        int n = seconds >= 0 ? (int)(seconds * Rate) : 0;
        return n < count ? blocks[n / Block].AsSpan(n % Block * Frame, Frame) : default;
    }
    public bool Read(double seconds, Span<float> bands, out float left, out float right)
    {
        left = right = 0;
        var row = At(seconds);
        if (row.IsEmpty) return false;
        for (int i = 0; i < Meter.Bands && i < bands.Length; i++) bands[i] = row[i] / 255f;
        left = row[Meter.Bands] / 255f;
        right = row[Meter.Bands + 1] / 255f;
        return true;
    }
    public bool Wave(double seconds, Span<float> points)
    {
        var row = At(seconds);
        if (row.IsEmpty) return false;
        row = row[(Meter.Bands + 2)..];
        for (int i = 0; i < points.Length; i++) points[i] = (sbyte)row[i * Meter.Points / points.Length] / 127f;
        return true;
    }

    private void Decode(string path, CancellationToken token)
    {
        using var song = new Media.Reader(path);
        int rate = song.SampleRate, channels = song.Channels;
        var fft = new Meter.Fft(rate > 50000 ? 4096 : 2048);
        // Half a window before and after the moment it stands for.
        var left = new float[fft.Size + rate / Rate + 1];
        var right = new float[left.Length];
        var mono = new float[fft.Size];
        int filled = fft.Size / 2, frame = 0;
        double next = 0;
        Span<float> bands = stackalloc float[Meter.Bands];
        long consumed = 0;      // song frame at index 0 of the buffer, plus half a window
        void Emit(Span<float> levels)
        {
            for (int i = 0; i < mono.Length; i++) mono[i] = (left[i] + right[i]) * .5f;
            Meter.Analyze(mono, rate, levels, fft);
            var block = blocks[frame / Block] ??= new byte[Block * Frame];
            var row = block.AsSpan(frame % Block * Frame, Frame);
            for (int i = 0; i < Meter.Bands; i++) row[i] = (byte)(levels[i] * 255);
            float l = 0, r = 0;
            int middle = fft.Size / 2, around = rate / Rate / 2;
            for (int i = middle - around; i < middle + around; i++)
            {
                l = Math.Max(l, Math.Abs(left[i]));
                r = Math.Max(r, Math.Abs(right[i]));
            }
            row[Meter.Bands] = (byte)(Meter.Level(l) * 255);
            row[Meter.Bands + 1] = (byte)(Meter.Level(r) * 255);
            // A trace of about 12 ms that starts on a rising edge stands still.
            int stride = Math.Max(1, rate * 12 / 1000 / Meter.Points), from = middle - Meter.Points * stride / 2;
            for (int i = from; i < middle; i++) if (mono[i] <= 0 && mono[i + 1] > 0) { from = i; break; }
            for (int i = 0; i < Meter.Points; i++)
                row[Meter.Bands + 2 + i] = (byte)(sbyte)Math.Clamp(mono[from + i * stride] * 127, -127, 127);
            count = ++frame;
        }
        void Advance(Span<float> levels)
        {
            while (filled >= fft.Size)
            {
                // Slide so that the window is centred on the next moment.
                int skip = (int)Math.Min(Math.Round(next) - consumed, filled);
                if (skip > 0)
                {
                    Array.Copy(left, skip, left, 0, filled - skip);
                    Array.Copy(right, skip, right, 0, filled - skip);
                    filled -= skip;
                    consumed += skip;
                    if (filled < fft.Size) return;
                }
                if (frame >= Limit) return;
                Emit(levels);
                next += rate / (double)Rate;
            }
        }
        while (frame < Limit && song.Read(out var pcm))
        {
            token.ThrowIfCancellationRequested();
            for (int at = 0; at + channels <= pcm.Length;)
            {
                int take = Math.Min(left.Length - filled, (pcm.Length - at) / channels);
                for (int i = 0; i < take; i++, at += channels)
                {
                    left[filled] = pcm[at] / 32768f;
                    right[filled++] = pcm[at + (channels > 1 ? 1 : 0)] / 32768f;
                }
                Advance(bands);
            }
        }
        // The last half window is silence.
        while (filled < left.Length) { left[filled] = right[filled] = 0; filled++; }
        Advance(bands);
    }
}

// The same panel for sound that arrives over USB: the newest block the
// monitor has sent to the output.
internal sealed class LiveSpectrum(Func<short[], int> latest) : IMeter
{
    private readonly short[] pcm = new short[2048 * 2];
    private readonly float[] mono = new float[2048];
    private readonly Meter.Fft fft = new(2048);
    private int Fill()
    {
        int n = latest(pcm);
        for (int i = 0; i < mono.Length; i++) mono[i] = i < n ? (pcm[2 * i] + pcm[2 * i + 1]) / 65536f : 0;
        return n;
    }
    public bool Read(double seconds, Span<float> bands, out float left, out float right)
    {
        left = right = 0;
        int n = Fill();
        if (n == 0) return false;
        Meter.Analyze(mono, 48000, bands, fft);
        int l = 0, r = 0;
        for (int i = Math.Max(0, n - 1600); i < n; i++)
        {
            l = Math.Max(l, Math.Abs((int)pcm[2 * i]));
            r = Math.Max(r, Math.Abs((int)pcm[2 * i + 1]));
        }
        left = Meter.Level(l / 32768d);
        right = Meter.Level(r / 32768d);
        return true;
    }
    public bool Wave(double seconds, Span<float> points)
    {
        int n = Fill();
        if (n < mono.Length) return false;
        const int stride = 9;
        int from = 256;
        for (int i = from; i < from + 512; i++) if (mono[i] <= 0 && mono[i + 1] > 0) { from = i; break; }
        for (int i = 0; i < points.Length; i++) points[i] = Math.Clamp(mono[from + i * Meter.Points / points.Length * stride], -1, 1);
        return true;
    }
}

// The few calls of the Media Foundation source reader that turn a song into
// 16-bit PCM. The interfaces list their methods in vtable order.
internal static class Media
{
    [DllImport("mfplat.dll", ExactSpelling = true)] private static extern int MFStartup(uint version, uint flags);
    [DllImport("mfplat.dll", ExactSpelling = true)] private static extern int MFShutdown();
    [DllImport("mfplat.dll", ExactSpelling = true)] private static extern int MFCreateMediaType(out IMFMediaType type);
    [DllImport("mfreadwrite.dll", ExactSpelling = true, CharSet = CharSet.Unicode)]
    private static extern int MFCreateSourceReaderFromURL(string url, nint attributes, out IMFSourceReader reader);
    private const int FirstAudio = unchecked((int)0xfffffffd), All = unchecked((int)0xfffffffe);
    private static readonly Guid MajorType = new("48eba18e-f8c9-4687-bf11-0a74c9f96a8f"), Subtype = new("f7e34c9a-42e8-4714-b74b-cb29d72c35e5"),
        Audio = new("73647561-0000-0010-8000-00aa00389b71"), Pcm = new("00000001-0000-0010-8000-00aa00389b71"),
        Channels = new("37e48bf5-645e-4c5b-89de-ada9e29b696a"), SamplesPerSecond = new("5faeeae7-0290-4c31-9e8a-c534f68d9dba"),
        BitsPerSample = new("f2deb57f-40fa-4764-aa33-ed4f2d1ff669");

    internal sealed class Reader : IDisposable
    {
        private readonly IMFSourceReader? reader;
        private readonly int width;
        private short[] pcm = [];
        internal int SampleRate { get; }
        internal int Channels { get; }
        internal Reader(string path)
        {
            Marshal.ThrowExceptionForHR(MFStartup(0x20070, 1));
            try
            {
                Marshal.ThrowExceptionForHR(MFCreateSourceReaderFromURL(path, 0, out var opened));
                reader = opened;
                Marshal.ThrowExceptionForHR(reader.SetStreamSelection(All, false));
                Marshal.ThrowExceptionForHR(reader.SetStreamSelection(FirstAudio, true));
                // A 24-bit FLAC may only come out as it is. Convert it below.
                if (Choose(16) < 0) Marshal.ThrowExceptionForHR(Choose(0));
                Marshal.ThrowExceptionForHR(reader.GetCurrentMediaType(FirstAudio, out var actual));
                actual.GetUINT32(Media.Channels, out int channels);
                actual.GetUINT32(SamplesPerSecond, out int rate);
                actual.GetUINT32(BitsPerSample, out int bits);
                Marshal.ReleaseComObject(actual);
                if (channels is < 1 or > 8 || rate is < 8000 or > 384000 || bits is not (16 or 24 or 32))
                    throw new InvalidDataException("Unexpected PCM format");
                Channels = channels;
                SampleRate = rate;
                width = bits / 8;
            }
            catch { Dispose(); throw; }
        }

        private int Choose(int bits)
        {
            Marshal.ThrowExceptionForHR(MFCreateMediaType(out var wanted));
            try
            {
                wanted.SetGUID(MajorType, Audio);
                wanted.SetGUID(Subtype, Pcm);
                if (bits != 0) wanted.SetUINT32(BitsPerSample, bits);
                return reader!.SetCurrentMediaType(FirstAudio, 0, wanted);
            }
            finally { Marshal.ReleaseComObject(wanted); }
        }

        /// <summary>The next interleaved samples. False at the end. The memory is reused.</summary>
        internal bool Read(out ReadOnlySpan<short> samples)
        {
            samples = default;
            Marshal.ThrowExceptionForHR(reader!.ReadSample(FirstAudio, 0, out _, out int flags, out _, out var sample));
            if ((flags & 0x21) != 0) throw new InvalidDataException("The stream changed");
            if (sample == null) return (flags & 2) == 0;
            try
            {
                Marshal.ThrowExceptionForHR(sample.ConvertToContiguousBuffer(out var buffer));
                try
                {
                    Marshal.ThrowExceptionForHR(buffer.Lock(out nint data, out _, out int bytes));
                    try
                    {
                        int n = bytes / width;
                        if (pcm.Length < n) pcm = new short[n];
                        if (width == 2) Marshal.Copy(data, pcm, 0, n);
                        else for (int i = 0; i < n; i++) pcm[i] = Marshal.ReadInt16(data, i * width + width - 2);
                        samples = pcm.AsSpan(0, n);
                    }
                    finally { buffer.Unlock(); }
                }
                finally { Marshal.ReleaseComObject(buffer); }
            }
            finally { Marshal.ReleaseComObject(sample); }
            return true;
        }
        public void Dispose()
        {
            if (reader != null) Marshal.ReleaseComObject(reader);
            _ = MFShutdown();
        }
    }

    // Unused slots only hold their place in the table.
    [ComImport, Guid("44ae0fa8-ea31-4109-8d2e-4cae4997c555"), InterfaceType(ComInterfaceType.InterfaceIsIUnknown)]
    private interface IMFMediaType
    {
        void GetItem(); void GetItemType(); void CompareItem(); void Compare();
        [PreserveSig] int GetUINT32(in Guid key, out int value);
        void GetUINT64(); void GetDouble(); void GetGUID(); void GetStringLength(); void GetString(); void GetAllocatedString();
        void GetBlobSize(); void GetBlob(); void GetAllocatedBlob(); void GetUnknown(); void SetItem(); void DeleteItem(); void DeleteAllItems();
        [PreserveSig] int SetUINT32(in Guid key, int value);
        void SetUINT64(); void SetDouble();
        [PreserveSig] int SetGUID(in Guid key, in Guid value);
    }

    [ComImport, Guid("70ae66f2-c809-4e4f-8915-bdcb406b7993"), InterfaceType(ComInterfaceType.InterfaceIsIUnknown)]
    private interface IMFSourceReader
    {
        void GetStreamSelection();
        [PreserveSig] int SetStreamSelection(int stream, [MarshalAs(UnmanagedType.Bool)] bool selected);
        void GetNativeMediaType();
        [PreserveSig] int GetCurrentMediaType(int stream, out IMFMediaType type);
        [PreserveSig] int SetCurrentMediaType(int stream, nint reserved, IMFMediaType type);
        void SetCurrentPosition();
        [PreserveSig] int ReadSample(int stream, int control, out int actual, out int flags, out long time, out IMFSample? sample);
    }

    [ComImport, Guid("c40a00f2-b93a-4d80-ae8c-5a1c634f58e4"), InterfaceType(ComInterfaceType.InterfaceIsIUnknown)]
    private interface IMFSample
    {
        void GetItem(); void GetItemType(); void CompareItem(); void Compare(); void GetUINT32(); void GetUINT64(); void GetDouble();
        void GetGUID(); void GetStringLength(); void GetString(); void GetAllocatedString(); void GetBlobSize(); void GetBlob();
        void GetAllocatedBlob(); void GetUnknown(); void SetItem(); void DeleteItem(); void DeleteAllItems(); void SetUINT32();
        void SetUINT64(); void SetDouble(); void SetGUID(); void SetString(); void SetBlob(); void SetUnknown(); void LockStore();
        void UnlockStore(); void GetCount(); void GetItemByIndex(); void CopyAllItems();
        void GetSampleFlags(); void SetSampleFlags(); void GetSampleTime(); void SetSampleTime(); void GetSampleDuration();
        void SetSampleDuration(); void GetBufferCount(); void GetBufferByIndex();
        [PreserveSig] int ConvertToContiguousBuffer(out IMFMediaBuffer buffer);
    }

    [ComImport, Guid("045fa593-8799-42b8-bc8d-8968c6453507"), InterfaceType(ComInterfaceType.InterfaceIsIUnknown)]
    private interface IMFMediaBuffer
    {
        [PreserveSig] int Lock(out nint data, out int capacity, out int length);
        [PreserveSig] int Unlock();
    }
}
