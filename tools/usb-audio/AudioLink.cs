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

        internal static bool IsSource(Endpoint e)
        {
            return e != null && e.Capture && !string.IsNullOrEmpty(e.Id) && Matches(e, "5D1A");
        }

        internal static bool IsOutput(Endpoint e)
        {
            return e != null && !e.Capture && !string.IsNullOrEmpty(e.Id) &&
                   !Matches(e, "5D1B") && !Matches(e, "5D1A") &&
                   !string.Equals(e.Product, "DSi Music Speaker", StringComparison.OrdinalIgnoreCase);
        }

        public static List<Endpoint> Inputs() { return WindowsAudio.List(true).FindAll(IsSource); }
        public static List<Endpoint> Outputs() { return WindowsAudio.List(false).FindAll(IsOutput); }
        public static bool HasSpeaker()
        {
            return WindowsAudio.List(false).Exists(delegate(Endpoint e) { return Matches(e, "5D1B"); });
        }
    }

    internal interface IAudioPort
    {
        int Frames { get; }
        IAudioCaptureClient Input { get; }
        IAudioRenderClient Output { get; }
        void Start();
        int Padding();
    }

    // One shared-mode stream per selected device. All COM calls, including
    // buffer releases and destruction, run in the worker's apartment.
    internal sealed class StreamPort : IAudioPort, IDisposable
    {
        const uint ConvertPcm = 0x80000000, HighQualitySrc = 0x08000000, NoPersist = 0x00080000;
        IAudioClient client;
        object service;
        bool started;
        public int Frames { get; private set; }
        public IAudioCaptureClient Input { get; private set; }
        public IAudioRenderClient Output { get; private set; }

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
                client = WindowsAudio.Open(e.Id);
                // WAVEFORMATEX, PCM stereo, 16 bit little endian, 48 kHz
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
                    Check(client.Initialize(0, ConvertPcm | HighQualitySrc | NoPersist,
                                             600000, 0, fmt, IntPtr.Zero));
                }
                finally { Marshal.FreeCoTaskMem(fmt); }
                uint capacity;
                Check(client.GetBufferSize(out capacity));
                if (capacity == 0 || capacity > AudioRing.Rate)
                    throw new InvalidOperationException("Unexpected WASAPI buffer size");
                Frames = (int)capacity;
                Guid id = e.Capture ? typeof(IAudioCaptureClient).GUID : typeof(IAudioRenderClient).GUID;
                Check(client.GetService(ref id, out service));
                if (e.Capture) Input = (IAudioCaptureClient)service;
                else Output = (IAudioRenderClient)service;
            }
            catch { Dispose(); throw; }
        }
        public void Start()
        {
            Check(client.Start());
            started = true;
        }
        public int Padding()
        {
            uint value;
            Check(client.GetCurrentPadding(out value));
            if (value > Frames) throw new InvalidOperationException("Invalid WASAPI padding");
            return (int)value;
        }
        public void Dispose()
        {
            if (client != null && started) client.Stop();
            if (service != null) Marshal.ReleaseComObject(service);
            if (client != null) Marshal.ReleaseComObject(client);
            service = null;
            client = null;
        }
    }

    internal sealed partial class AudioLink : IDisposable
    {
        readonly Thread worker;
        readonly string source, output;
        volatile int volume, left, right, rebuffers;
        volatile bool playing, cancel;
        volatile string error;
        public bool Playing { get { return playing; } }
        public int Volume { get { return volume; } set { volume = Math.Min(100, Math.Max(0, value)); } }
        public int Left { get { return left; } }
        public int Right { get { return right; } }
        public int Rebuffers { get { return rebuffers; } }
        public string Error { get { return error; } }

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

        void Run()
        {
            try
            {
                Endpoint src = Devices.Inputs().Find(delegate(Endpoint e) { return e.Id == source; });
                Endpoint dst = Devices.Outputs().Find(delegate(Endpoint e) { return e.Id == output; });
                if (src == null || dst == null) throw new InvalidOperationException("Device disconnected");
                if (cancel) return;
                using (var sink = new StreamPort(dst))
                using (var capture = new StreamPort(src))
                    Pump(capture, sink);
            }
            catch (Exception exc)
            {
                error = "0x" + exc.HResult.ToString("X8") + "  " + exc.Message;
            }
            finally { playing = false; left = right = 0; }
        }

        void Pump(IAudioPort capture, IAudioPort sink)
        {
            var ring = new AudioRing();
            var input = new short[capture.Frames * 2];
            int goal = Math.Min(sink.Frames, 1440); // ~30 ms on the render endpoint
            var output = new short[goal * 2];
            var clock = Stopwatch.StartNew();
            bool started = false, seen = false;
            long lastInput = 0, lastOutput = 0;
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
                    int count = goal - padding;
                    if (count > 0)
                    {
                        ring.Pull(output, count, padding, volume);
                        if (cancel) break;
                        IntPtr data;
                        Check(sink.Output.GetBuffer((uint)count, out data));
                        bool written = false;
                        try
                        {
                            Marshal.Copy(output, 0, data, count * 2);
                            written = true;
                        }
                        finally { Check(sink.Output.ReleaseBuffer((uint)count, written ? 0u : 2u)); }
                        if (!started) { sink.Start(); started = true; }
                        lastOutput = clock.ElapsedMilliseconds;
                        left = Math.Max(ring.Left, left * 9 / 10);
                        right = Math.Max(ring.Right, right * 9 / 10);
                        rebuffers = ring.Rebuffers;
                        playing = ring.Running;
                    }
                }
                Thread.Sleep(2);
            }
        }

        static void Check(int hr) { StreamPort.Check(hr); }
    }
}
