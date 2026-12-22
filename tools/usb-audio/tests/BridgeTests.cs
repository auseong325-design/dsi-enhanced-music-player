// Replay real ROM output from the synthetic USB host through AudioLink.Pump.
// Only the two WASAPI endpoint buffers are replaced. No audio device is used.
using System;
using System.IO;
using System.Runtime.InteropServices;
using System.Threading;

namespace DSiMusic
{
    internal sealed partial class AudioLink
    {
        AudioLink() { Volume = 25; }

        sealed class SimulatedPorts : IAudioPort, IAudioCaptureClient, IDisposable
        {
            readonly AudioLink owner;
            readonly byte[] pcm = File.ReadAllBytes("test-stereo.s16");
            readonly IntPtr buffer = Marshal.AllocHGlobal(1440 * 4);
            readonly short[] rendered = new short[49000 * 2];
            int starts, packets, frames;
            bool wait, borrowed;
            const int Packet = 480;

            internal SimulatedPorts(AudioLink link) { owner = link; }
            public int Frames { get { return 2880; } }
            public IAudioCaptureClient Input { get { return this; } }
            public int Period { get { return Packet; } }
            public WaitHandle Signal { get { return null; } }
            public void Wait(WaitHandle other) { }
            public void Start() { starts++; }
            public int Padding() { return starts == 1 ? 0 : 240; }
            public int GetNextPacketSize(out uint count)
            {
                // One 10 ms capture packet per pump iteration, including startup.
                count = wait ? 0u : Packet;
                wait = !wait;
                return 0;
            }

            public int GetBuffer(out IntPtr data, out uint count, out uint flags, out ulong pos, out ulong time)
            {
                if (borrowed || starts == 0) throw new Exception("Capture ownership");
                borrowed = true;
                bool tail = packets >= 100;
                data = tail ? IntPtr.Zero : buffer;
                if (!tail) Marshal.Copy(pcm, packets * Packet * 4, data, Packet * 4);
                flags = tail ? 2u : 0u;
                count = Packet;
                pos = (ulong)packets * Packet;
                time = pos * 10000000 / 48000;
                return 0;
            }
            public int ReleaseBuffer(uint count)
            {
                if (!borrowed || count != Packet) throw new Exception("Capture release");
                borrowed = false;
                packets++;
                return 0;
            }

            public void Write(short[] stereo, int count)
            {
                if (borrowed || count != (frames == 0 ? 720 : Packet)) throw new Exception("Render request");
                Array.Copy(stereo, 0, rendered, frames * 2, count * 2);
                frames += count;
                if (frames >= 48000) owner.cancel = true;
            }

            public void Dispose() { Marshal.FreeHGlobal(buffer); }

            internal void Verify()
            {
                if (starts != 2 || frames < 48000 || borrowed || owner.Rebuffers != 0 || !owner.Playing)
                    throw new Exception("Unexpected bridge state");
                int[] tones = { 997, 1499 };
                for (int channel = 0; channel < 2; ++channel)
                {
                    double a = 0, b = 0, source = 0, result = 0;
                    int longest = 0, quiet = 0;
                    for (int i = 480; i < 47520; ++i)
                    {
                        double sample = rendered[i * 2 + channel];
                        double input = BitConverter.ToInt16(pcm, 4 * i + 2 * channel);
                        double t = i * 2 * Math.PI * tones[channel] / 48000;
                        a += sample * Math.Cos(t);
                        b += sample * Math.Sin(t);
                        source += input * input;
                        result += sample * sample;
                        quiet = Math.Abs(sample) <= 10 ? quiet + 1 : 0;
                        longest = Math.Max(longest, quiet);
                    }
                    double gain = Math.Sqrt(result / source);
                    double coherence = (a * a + b * b) * 2 / (47040 * result);
                    if (!(coherence > 0.85 && Math.Abs(gain - 0.25) < 0.005 && longest < 16))
                        throw new Exception(string.Format("Bridge {0} Hz: gain {1:F5} tone {2:F5} quiet {3}", tones[channel], gain, coherence, longest));
                    Console.WriteLine("ROM to monitor {0} Hz: gain {1:F4}, tone energy {2:F3}, longest quiet {3}",
                                      tones[channel], gain, coherence, longest);
                }
            }
        }

        internal static void TestBridge()
        {
            var link = new AudioLink();
            using (var ports = new SimulatedPorts(link))
            {
                link.Pump(ports, ports, new Reserve());
                ports.Verify();
            }
            Simulate("shared, 10 ms", 480, 300, 0.001, 0, 1, 66, 0);
            Simulate("shared, 10 ms", 480, -300, 0.001, 0, 2, 66, 0);
            Simulate("shared, 3 ms", 144, 300, 0.001, 0, 3, 48, 0);
            Simulate("shared, 3 ms", 144, -300, 0.001, 0, 4, 48, 0);
            Simulate("busy, 10 ms", 480, 300, 0.001, 0.012, 5, 85, 6);
            Simulate("busy, 3 ms", 144, -300, 0.001, 0.012, 6, 75, 9);
        }

        // Both Windows engines and the wake-up of the worker on a simulated
        // clock. The device takes a period at every tick of its own, the DSi
        // delivers 10 ms packets up to 2 ms late, and the worker wakes up
        // after a signal by up to 'usual' seconds, sometimes by up to 'rare'.
        sealed class World : IAudioCaptureClient, IDisposable
        {
            internal readonly AudioLink Link;
            internal readonly int Period;
            internal double Now, Gap;       // time of the last interruption
            internal int Gaps, Heard;
            readonly Random rnd;
            readonly double packet, usual, rare, until;
            readonly IntPtr buffer = Marshal.AllocHGlobal(480 * 4);
            readonly short[] pcm = new short[480 * 2];
            double tick = 0.0031, due;
            long delivered, taken;
            int queue;
            bool playing, lost;

            internal World(AudioLink link, int period, int ppm, double usual, double rare, int seed, double until)
            {
                Link = link; Period = period; this.usual = usual; this.rare = rare; this.until = until;
                packet = 0.01 / (1 + ppm * 1e-6);
                rnd = new Random(seed);
                due = packet;
            }
            void Interrupted() { if (playing && Now > 0.2) { ++Gaps; Gap = Now; } }
            void Advance(double to)
            {
                while (due <= to)
                {
                    ++delivered;
                    due = (delivered + 1) * packet + rnd.NextDouble() * 0.002;
                    if (delivered - taken > 6) { taken = delivered - 1; lost = true; }
                }
                while (tick <= to)
                {
                    Now = tick;
                    tick += Period / 48000.0;
                    if (!playing) continue;
                    if (queue < Period) Interrupted();
                    queue = Math.Max(0, queue - Period);
                }
                Now = to;
            }
            internal void Wait()
            {
                double late = 0.00005 + rnd.NextDouble() * usual;
                if (rare > 0 && rnd.Next(400) == 0) late += rnd.NextDouble() * rare;
                Advance(Math.Min(Math.Min(due, tick), Now + 0.01) + late);
                if (Now > until) Link.cancel = true;
            }
            internal int Padding { get { return queue; } }
            internal void Play() { playing = true; }
            internal void Write(short[] stereo, int frames)
            {
                if (queue + frames > 2880) throw new Exception("Render overflow");
                queue += frames;
                Heard += frames;
            }
            public int GetNextPacketSize(out uint count) { count = delivered > taken ? 480u : 0u; return 0; }
            public int GetBuffer(out IntPtr data, out uint count, out uint flags, out ulong pos, out ulong time)
            {
                for (int i = 0; i < 480; ++i)
                    pcm[2 * i] = pcm[2 * i + 1] = (short)Math.Round(9000 * Math.Sin(2 * Math.PI * 997 * (taken * 480 + i) / 48000.0));
                Marshal.Copy(pcm, 0, buffer, pcm.Length);
                data = buffer; count = 480; flags = lost ? 1u : 0u; pos = 0; time = 0;
                lost = false;
                return 0;
            }
            public int ReleaseBuffer(uint count) { ++taken; return 0; }
            public void Dispose() { Marshal.FreeHGlobal(buffer); }
        }

        sealed class WorldPort : IAudioPort
        {
            readonly World world;
            readonly bool capture;
            internal WorldPort(World world, bool capture) { this.world = world; this.capture = capture; }
            public int Frames { get { return 2880; } }
            public int Period { get { return capture ? 480 : world.Period; } }
            public WaitHandle Signal { get { return null; } }
            public IAudioCaptureClient Input { get { return capture ? world : null; } }
            public void Start() { if (!capture) world.Play(); }
            public void Wait(WaitHandle other) { world.Wait(); }
            public int Padding() { return world.Padding; }
            public void Write(short[] stereo, int frames) { world.Write(stereo, frames); }
        }

        // 'delay' is the most the link may report in ms at the end, everything
        // included. It was 113 before the queue followed the computer. 'gaps' may happen while the reserve grows.
        static void Simulate(string name, int period, int ppm, double usual, double rare, int seed, int delay, int gaps)
        {
            const double Seconds = 180;
            var link = new AudioLink();
            var reserve = new Reserve();
            using (var world = new World(link, period, ppm, usual, rare, seed, Seconds))
            {
                link.Pump(new WorldPort(world, true), new WorldPort(world, false), reserve);
                int total = world.Gaps + link.Rebuffers;
                string text = string.Format("{0} {1:+0;-0} ppm: {2} ms, {3} gaps, last at {4:F0} s, reserve {5}+{6}",
                                            name, ppm, link.Delay, total, world.Gap, reserve.Late, reserve.Dry);
                if (total > gaps || link.Delay > delay || !link.Playing || world.Heard < (Seconds - 1) * 48000)
                    throw new Exception("Link simulation, " + text);
                Console.WriteLine("Link simulation, " + text);
            }
        }
    }
}
