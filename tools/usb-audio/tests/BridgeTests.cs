// Replay real ROM output from the synthetic USB host through AudioLink.Pump.
// Only the two WASAPI endpoint buffers are replaced. No audio device is used.
using System;
using System.IO;
using System.Runtime.InteropServices;

namespace DSiMusic
{
    internal sealed partial class AudioLink
    {
        AudioLink() { Volume = 25; }

        sealed class SimulatedPorts : IAudioPort, IAudioCaptureClient, IAudioRenderClient, IDisposable
        {
            readonly AudioLink owner;
            readonly byte[] pcm = File.ReadAllBytes("test-stereo.s16");
            readonly IntPtr buffer = Marshal.AllocHGlobal(1440 * 4);
            readonly short[] rendered = new short[48000 * 2];
            int starts, packets, frames;
            bool wait, borrowed;
            const int Packet = 480;

            internal SimulatedPorts(AudioLink link) { owner = link; }
            public int Frames { get { return 2880; } }
            public IAudioCaptureClient Input { get { return this; } }
            public IAudioRenderClient Output { get { return this; } }
            public void Start() { starts++; }
            public int Padding() { return starts == 1 ? 0 : 960; }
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

            public int GetBuffer(uint count, out IntPtr data)
            {
                if (borrowed || count != (frames == 0 ? 1440 : Packet)) throw new Exception("Render ownership");
                borrowed = true;
                data = buffer;
                return 0;
            }
            public int ReleaseBuffer(uint count, uint flags)
            {
                if (!borrowed || flags != 0) throw new Exception("Render release");
                borrowed = false;
                Marshal.Copy(buffer, rendered, frames * 2, (int)count * 2);
                frames += (int)count;
                if (frames == rendered.Length / 2) owner.cancel = true;
                return 0;
            }

            public void Dispose() { Marshal.FreeHGlobal(buffer); }

            internal void Verify()
            {
                if (starts != 2 || frames != 48000 || borrowed || owner.Rebuffers != 0 || !owner.Playing)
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
                link.Pump(ports, ports);
                ports.Verify();
            }
        }
    }
}
