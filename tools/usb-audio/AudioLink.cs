using System;
using System.Collections.Generic;
using System.Diagnostics;
using System.Runtime.InteropServices;
using System.Threading;

namespace DSiMusic
{
    internal static class Devices
    {
        // Hardware identity from PnP, never a substring of a user-editable
        // friendly name. A missing or unfamiliar identity is not a source.
        static bool Matches(Endpoint e, string pid)
        {
            string id = e.HardwareId ?? "";
            const StringComparison ci = StringComparison.OrdinalIgnoreCase;
            int prefix = id.StartsWith(@"USB\", ci) ? 4 : id.StartsWith(@"\\?\USB#", ci) ? 8 : 0;
            if (prefix == 0) return false;
            string pair = "VID_CAFE&PID_" + pid;
            if (id.IndexOf(pair, prefix, ci) != prefix) return false;
            int n = prefix + pair.Length;
            return id.Length == n || id[n] == '&' || id[n] == '\\' || id[n] == '#';
        }

        // The speaker alone, and the speaker with the remote control.
        static bool IsSpeaker(Endpoint e) { return Matches(e, "5D1B") || Matches(e, "5D1C") || Matches(e, "5D1D"); }

        internal static bool IsSource(Endpoint e)
        {
            return e != null && e.Capture && !string.IsNullOrEmpty(e.Id) && Matches(e, "5D1A");
        }

        internal static bool IsOutput(Endpoint e)
        {
            return e != null && !e.Capture && !string.IsNullOrEmpty(e.Id) &&
                   !IsSpeaker(e) && !Matches(e, "5D1A") &&
                   !string.Equals(e.Product, "DSi Music Speaker", StringComparison.OrdinalIgnoreCase);
        }

        public static List<Endpoint> Inputs() { return WindowsAudio.List(true).FindAll(IsSource); }
        public static List<Endpoint> Outputs() { return WindowsAudio.List(false).FindAll(IsOutput); }
        public static bool HasSpeaker()
        {
            return WindowsAudio.List(false).Exists(IsSpeaker);
        }
    }

    internal interface IAudioPort
    {
        int Frames { get; }             // of the endpoint buffer
        int Period { get; }             // taken or delivered by the engine at a time
        WaitHandle Signal { get; }      // set once per period
        IAudioCaptureClient Input { get; }
        void Start();
        void Wait(WaitHandle other);    // for this signal or the other one, 10 ms at most
        int Padding();
        void Write(short[] stereo, int frames);
    }

    // One shared-mode stream per selected device. All COM calls, including
    // buffer releases and destruction, run in the worker's apartment.
    internal sealed class StreamPort : IAudioPort, IDisposable
    {
        const uint ConvertPcm = 0x80000000, HighQualitySrc = 0x08000000, NoPersist = 0x00080000, EventCallback = 0x00040000;
        IAudioClient client;
        object service;
        IAudioRenderClient sink;
        bool started;
        readonly AutoResetEvent signal = new AutoResetEvent(false);
        WaitHandle[] pair;
        public int Frames { get; private set; }
        public int Period { get; private set; }
        public WaitHandle Signal { get { return signal; } }
        public IAudioCaptureClient Input { get; private set; }

        internal static void Check(int hr)
        {
            if (hr < 0) Marshal.ThrowExceptionForHR(hr);
        }

        internal StreamPort(Endpoint e)
        {
            if (!Devices.IsOutput(e) && !Devices.IsSource(e))
                throw new InvalidOperationException("Unsupported audio endpoint");
            try
            {
                Open(e);
                uint capacity;
                Check(client.GetBufferSize(out capacity));
                if (capacity == 0 || capacity > AudioRing.Rate)
                    throw new InvalidOperationException("Unexpected WASAPI buffer size");
                Frames = (int)capacity;
                Check(client.SetEventHandle(signal.SafeWaitHandle.DangerousGetHandle()));
                Guid id = e.Capture ? typeof(IAudioCaptureClient).GUID : typeof(IAudioRenderClient).GUID;
                Check(client.GetService(ref id, out service));
                if (e.Capture) Input = (IAudioCaptureClient)service;
                else sink = (IAudioRenderClient)service;
            }
            catch { Dispose(); throw; }
        }

        // 16-bit stereo at 48 kHz. Windows converts to the format of the device.
        void Open(Endpoint e)
        {
            client = WindowsAudio.Open(e.Id);
            IntPtr fmt = Marshal.AllocCoTaskMem(18);
            try
            {
                Marshal.WriteInt16(fmt, 0, 1);
                Marshal.WriteInt16(fmt, 2, 2);
                Marshal.WriteInt32(fmt, 4, AudioRing.Rate);
                Marshal.WriteInt32(fmt, 8, AudioRing.Rate * 4);
                Marshal.WriteInt16(fmt, 12, 4);
                Marshal.WriteInt16(fmt, 14, 16);
                Marshal.WriteInt16(fmt, 16, 0);
                Check(client.Initialize(0, ConvertPcm | HighQualitySrc | NoPersist | EventCallback,
                                         600000, 0, fmt, IntPtr.Zero));
            }
            finally { Marshal.FreeCoTaskMem(fmt); }
            long usual, least;
            Period = client.GetDevicePeriod(out usual, out least) >= 0 && usual >= 20000 && usual <= 300000 ?
                     (int)(usual * AudioRing.Rate / 10000000) : AudioRing.Rate / 100;
        }

        public void Start()
        {
            Check(client.Start());
            started = true;
        }
        public void Wait(WaitHandle other)
        {
            if (pair == null) pair = new[] { signal, other };
            WaitHandle.WaitAny(pair, 10);
        }
        public int Padding()
        {
            uint value;
            Check(client.GetCurrentPadding(out value));
            if (value > Frames) throw new InvalidOperationException("Invalid WASAPI padding");
            return (int)value;
        }
        public void Write(short[] stereo, int frames)
        {
            IntPtr data;
            Check(sink.GetBuffer((uint)frames, out data));
            bool written = false;
            try
            {
                Marshal.Copy(stereo, 0, data, frames * 2);
                written = true;
            }
            finally { Check(sink.ReleaseBuffer((uint)frames, written ? 0u : 2u)); }
        }
        public void Dispose()
        {
            if (client != null && started) client.Stop();
            if (service != null) Marshal.ReleaseComObject(service);
            if (client != null) Marshal.ReleaseComObject(client);
            service = null;
            sink = null;
            client = null;
            signal.Dispose();
        }
    }

    internal sealed partial class AudioLink : IDisposable
    {
        readonly Thread worker;
        readonly string source, output;
        readonly AudioRing ring = new AudioRing(AudioRing.MaxTarget);
        volatile int volume, left, right, rebuffers, delay;
        volatile bool playing, cancel;
        volatile string error;
        // What each output has needed on this computer, for the next start.
        sealed class Reserve
        {
            internal int Late;      // frames more in the endpoint: this thread woke up too late
            internal int Dry;       // frames more in the ring: the DSi was too late
        }
        static readonly Dictionary<string, Reserve> learned = new Dictionary<string, Reserve>();
        public bool Playing { get { return playing; } }
        public int Volume { get { return volume; } set { volume = Math.Min(100, Math.Max(0, value)); } }
        public int Left { get { return left; } }
        public int Right { get { return right; } }
        public int Rebuffers { get { return rebuffers; } }
        /// <summary>Estimated time from the speaker of the DSi to this output in ms, 0 before playing.</summary>
        public int Delay { get { return delay; } }
        public string Error { get { return error; } }
        /// <summary>The newest samples sent to the output, for display. Returns the frames copied.</summary>
        public int Latest(short[] stereo) { return ring.Latest(stereo); }

        public AudioLink(Endpoint source, Endpoint output, int volume)
        {
            if (!Devices.IsSource(source) || !Devices.IsOutput(output) || source.Id == output.Id)
                throw new ArgumentException("DSi input and a separate output must both be selected.");
            this.source = source.Id;
            this.output = output.Id;
            Volume = volume;
            worker = new Thread(Run) { IsBackground = true, Name = "DSi Music USB audio" };
            worker.SetApartmentState(ApartmentState.STA);
            worker.Start();
        }

        public void Dispose()
        {
            cancel = true;
            // A wedged driver must not freeze the window. Only the worker
            // releases COM objects, and it checks cancel before each write.
            worker.Join(1500);
        }

        [DllImport("avrt.dll", ExactSpelling = true, CharSet = CharSet.Unicode)]
        static extern IntPtr AvSetMmThreadCharacteristicsW(string task, ref uint index);
        [DllImport("avrt.dll", ExactSpelling = true)]
        static extern bool AvRevertMmThreadCharacteristics(IntPtr handle);

        void Run()
        {
            uint task = 0;
            IntPtr boost = IntPtr.Zero;
            try
            {
                Endpoint src = Devices.Inputs().Find(delegate(Endpoint e) { return e.Id == source; });
                Endpoint dst = Devices.Outputs().Find(delegate(Endpoint e) { return e.Id == output; });
                if (src == null || dst == null) throw new InvalidOperationException("Device disconnected");
                if (cancel) return;
                // The scheduling class Windows keeps for audio. Without it a
                // busy computer would need a much longer queue.
                try { boost = AvSetMmThreadCharacteristicsW("Pro Audio", ref task); }
                catch (DllNotFoundException) { }
                if (boost == IntPtr.Zero) Thread.CurrentThread.Priority = ThreadPriority.Highest;
                Reserve reserve;
                lock (learned)
                    if (!learned.TryGetValue(output, out reserve)) learned[output] = reserve = new Reserve();
                using (var sink = new StreamPort(dst))
                using (var capture = new StreamPort(src))
                    Pump(capture, sink, reserve);
            }
            catch (Exception exc)
            {
                error = "0x" + exc.HResult.ToString("X8") + "  " + exc.Message;
            }
            finally
            {
                playing = false;
                left = right = delay = 0;
                if (boost != IntPtr.Zero) AvRevertMmThreadCharacteristics(boost);
            }
        }

        const int Step = AudioRing.Rate / 200;

        // Start with the shortest queue that can work. Every time it runs dry
        // the reserve grows by 5 ms, up to the 80 ms every computer had before.
        void Pump(IAudioPort capture, IAudioPort sink, Reserve reserve)
        {
            var input = new short[capture.Frames * 2];
            int period = Math.Max(48, Math.Min(sink.Period, sink.Frames));
            int most = Math.Min(sink.Frames, 3 * AudioRing.Rate / 100);
            int goal = Math.Min(most, AudioRing.Goal(period, sink.Frames) + reserve.Late);
            ring.Target = AudioRing.Need(capture.Period, goal) + reserve.Dry;
            var output = new short[Math.Min(sink.Frames, AudioRing.MaxPull) * 2];
            var clock = Stopwatch.StartNew();
            bool started = false, seen = false;
            long lastInput = 0, lastOutput = 0;
            double average = 0;
            if (cancel) return;
            capture.Start();
            while (!cancel)
            {
                for (int batch = 0; batch < 12 && !cancel; ++batch)
                {
                    uint count, flags;
                    Check(capture.Input.GetNextPacketSize(out count));
                    if (count == 0) break;
                    IntPtr data;
                    ulong position, qpc;
                    int hr = capture.Input.GetBuffer(out data, out count, out flags, out position, out qpc);
                    Check(hr);
                    if (count == 0) break; // AUDCLNT_S_BUFFER_EMPTY
                    try
                    {
                        if (count > capture.Frames) throw new InvalidOperationException("Oversized input packet");
                        bool silent = (flags & 2) != 0;
                        if (!silent) Marshal.Copy(data, input, 0, (int)count * 2);
                        ring.Push(input, (int)count, silent, seen && (flags & 1) != 0);
                        seen = true;
                        lastInput = clock.ElapsedMilliseconds;
                    }
                    finally { Check(capture.Input.ReleaseBuffer(count)); }
                }
                if (cancel) break;
                if (clock.ElapsedMilliseconds - lastInput > 2500 ||
                    (started && clock.ElapsedMilliseconds - lastOutput > 2500))
                    throw new TimeoutException("Audio stream stopped");
                if (ring.CanStart || started)
                {
                    int padding = sink.Padding();
                    int count = Math.Min(goal - padding, output.Length / 2);
                    if (count > 0)
                    {
                        int before = ring.Rebuffers;
                        if (started && ring.Running && padding == 0 && goal + Step <= most)
                        {
                            reserve.Late += Step;
                            goal += Step;
                            ring.Target += Step;
                            count = Math.Min(goal, output.Length / 2);
                        }
                        ring.Pull(output, count, padding, volume);
                        if (ring.Rebuffers != before && ring.Target < AudioRing.MaxTarget)
                        {
                            reserve.Dry += Step;
                            ring.Target += Step;
                        }
                        if (cancel) break;
                        sink.Write(output, count);
                        if (!started) { sink.Start(); started = true; }
                        lastOutput = clock.ElapsedMilliseconds;
                        left = Math.Max(ring.Left, left * 9 / 10);
                        right = Math.Max(ring.Right, right * 9 / 10);
                        rebuffers = ring.Rebuffers;
                        playing = ring.Running;
                        double queue = ring.Level + padding + count;
                        average = average == 0 ? queue : average + (queue - average) / 64;
                        // 13 ms inside the DSi, one step of each mixer.
                        delay = playing ? 13 + (int)((average + capture.Period + period) * 1000 / AudioRing.Rate) : 0;
                    }
                }
                sink.Wait(capture.Signal);
            }
        }

        static void Check(int hr) { StreamPort.Check(hr); }
    }
}
