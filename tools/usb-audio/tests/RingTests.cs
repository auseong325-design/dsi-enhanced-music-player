// Pure C# checks for AudioRing and the Devices endpoint filter.
// No WASAPI, COM, device, network or recording access: every clock,
// packet and endpoint here is simulated.
// Target: .NET Framework 4.8 x64, csc /langversion:5 /warnaserror.

using System;

namespace DSiMusic
{
    internal static class RingTests
    {
        const int Packet = 480;       // 10 ms at 48 kHz
        const int Goal = 1440;        // the longest render queue AudioLink uses
        const int Room = 16384 - 40;  // AudioRing Capacity - Taps

        internal static void Run()
        {
            Arguments();
            DeviceFilter();
            Silence();
            Channels();
            Attenuation();
            Overflow();
            Discontinuity();
            Underflow();
            Backlog(480);
            Backlog(144);
            // Occupancy is compared with the 0 ppm run, so the test does not
            // depend on how AudioRing chooses its target.
            double baseline = Drift(0, 1234, 0);
            int[] drifts = { 500, -500, 1000, -1000 };
            for (int i = 0; i < drifts.Length; ++i)
                for (int seed = 1234; seed < 1234 + (Math.Abs(drifts[i]) == 1000 ? 3 : 1); ++seed)
                    Drift(drifts[i], seed, baseline);
            Console.WriteLine("Ring tests passed");
        }

        static void Expect(bool condition, string message)
        {
            if (!condition) throw new InvalidOperationException("RingTests: " + message);
        }

        static void Throws(Action action, string message)
        {
            try { action(); }
            catch (ArgumentException) { return; }
            throw new InvalidOperationException("RingTests: expected rejection, " + message);
        }

        delegate int Wave(long frame);

        static void Fill(short[] buf, long first, int frames, Wave left, Wave right)
        {
            for (int i = 0; i < frames; ++i)
            {
                buf[2 * i] = (short)left(first + i);
                buf[2 * i + 1] = (short)right(first + i);
            }
        }

        static Wave Dc(int value) { return delegate(long n) { return value; }; }

        static Wave Sine(double amplitude, double hz)
        {
            return delegate(long n) { return (int)Math.Round(amplitude * Math.Sin(2 * Math.PI * hz * n / AudioRing.Rate)); };
        }

        // Lockstep harness: one 480-frame packet in, one 480-frame pull out,
        // with the render endpoint holding a steady 960 frames.
        sealed class Lockstep
        {
            internal readonly AudioRing Ring = new AudioRing(AudioRing.MaxTarget);
            internal readonly short[] In = new short[Packet * 2];
            internal readonly short[] Out = new short[Packet * 2];
            long frame;

            internal void Push(Wave l, Wave r, bool silent, bool discontinuity)
            {
                if (!silent) Fill(In, frame, Packet, l, r);
                Ring.Push(silent ? null : In, Packet, silent, discontinuity);
                frame += Packet;
            }

            internal void Pull(int volume) { Ring.Pull(Out, Packet, 960, volume); }

            internal void Prime(Wave l, Wave r)
            {
                while (!Ring.CanStart) Push(l, r, false, false);
            }

            internal void Step(Wave l, Wave r, int volume)
            {
                Push(l, r, false, false);
                Pull(volume);
            }
        }

        static void Arguments()
        {
            var ring = new AudioRing(AudioRing.MaxTarget);
            var buf = new short[Packet * 2];
            Throws(delegate { ring.Push(buf, -1, false, false); }, "negative push");
            Throws(delegate { ring.Push(null, Packet, false, false); }, "null audible push");
            Throws(delegate { ring.Push(new short[10], Packet, false, false); }, "short source");
            Throws(delegate { ring.Push(null, Room + 1, true, false); }, "oversized push");
            Throws(delegate { ring.Pull(new short[10], Packet, 0, 100); }, "short destination");
            Throws(delegate { ring.Pull(new short[6000], AudioRing.MaxPull + 1, 0, 100); }, "oversized pull");
            Throws(delegate { ring.Pull(buf, Packet, -1, 100); }, "negative padding");
            ring.Push(null, Packet, true, false);
            Expect(ring.Level == Packet, "silent push without buffer is accepted");
            Console.WriteLine("Ring arguments: ok");
        }

        static Endpoint Ep(bool capture, string id, string hw, string product)
        {
            var e = new Endpoint();
            e.Capture = capture;
            e.Id = id;
            e.HardwareId = hw;
            e.Product = product;
            e.Name = product;
            return e;
        }

        static void DeviceFilter()
        {
            const string src = @"USB\VID_CAFE&PID_5D1A&MI_01\6&1A2B3C&0&0001";
            Expect(Devices.IsSource(Ep(true, "{0.0.1}.{a}", src, "Anything")), "DSi USB capture is a source");
            Expect(Devices.IsSource(Ep(true, "{0.0.1}.{b}", @"\\?\USB#VID_CAFE&PID_5D1A&MI_01#7&x#{guid}\wave", null)), "interface path source");
            Expect(Devices.IsSource(Ep(true, "{0.0.1}.{c}", @"usb\vid_cafe&pid_5d1a", null)), "case-insensitive bare id");
            Expect(!Devices.IsSource(Ep(true, "{0.0.1}.{d}", @"USB\VID_CAFE&PID_5D1AB\1", null)), "longer PID rejected");
            Expect(!Devices.IsSource(Ep(true, "{0.0.1}.{e}", @"USB\VID_CAFF&PID_5D1A\1", null)), "other vendor rejected");
            Expect(!Devices.IsSource(Ep(true, "{0.0.1}.{f}", @"XUSB\VID_CAFE&PID_5D1A\1", null)), "foreign prefix rejected");
            Expect(!Devices.IsSource(Ep(true, "{0.0.1}.{g}", @"USB\VID_1234&PID_0001\VID_CAFE&PID_5D1A", null)), "id later in path rejected");
            Expect(!Devices.IsSource(Ep(true, "{0.0.1}.{h}", @"SWD\MMDEVAPI\{0.0.1}.{h}", "DSi Music USB Audio Lab")), "friendly name alone rejected");
            Expect(!Devices.IsSource(Ep(true, "{0.0.1}.{i}", null, "DSi Music USB Audio Lab")), "missing hardware id rejected");
            Expect(!Devices.IsSource(Ep(false, "{0.0.0}.{j}", src, null)), "render endpoint is not a source");
            Expect(!Devices.IsSource(Ep(true, "", src, null)), "empty id rejected");
            Expect(!Devices.IsSource(null), "null rejected");

            Expect(Devices.IsOutput(Ep(false, "{0.0.0}.{k}", @"HDAUDIO\FUNC_01&VEN_10EC", "Speakers")), "ordinary output");
            Expect(Devices.IsOutput(Ep(false, "{0.0.0}.{l}", null, null)), "output without hardware id");
            Expect(!Devices.IsOutput(Ep(false, "{0.0.0}.{m}", @"USB\VID_CAFE&PID_5D1B&MI_00\1", "Renamed")), "DSi speaker by id rejected");
            Expect(!Devices.IsOutput(Ep(false, "{0.0.0}.{q}", @"USB\VID_CAFE&PID_5D1C&MI_00\1", "Renamed")), "DSi speaker with remote rejected");
            Expect(!Devices.IsOutput(Ep(false, "{0.0.0}.{s}", @"USB\VID_CAFE&PID_5D1D&MI_00\1", "Renamed")), "DSi speaker with song rejected");
            Expect(!Devices.IsSource(Ep(true, "{0.0.1}.{r}", @"USB\VID_CAFE&PID_5D1C&MI_00\1", null)), "DSi speaker is not a source");
            Expect(!Devices.IsOutput(Ep(false, "{0.0.0}.{n}", @"USB\VID_CAFE&PID_5D1A&MI_00\1", null)), "DSi source render side rejected");
            Expect(!Devices.IsOutput(Ep(false, "{0.0.0}.{o}", @"BTHENUM\x", "dsi music speaker")), "speaker product name rejected");
            Expect(!Devices.IsOutput(Ep(true, "{0.0.1}.{p}", @"HDAUDIO\x", "Mic")), "capture is not an output");
            Expect(!Devices.IsOutput(Ep(false, null, @"HDAUDIO\x", "Speakers")), "null id rejected");
            Expect(!Devices.IsOutput(null), "null rejected");
            Console.WriteLine("Device filter: ok");
        }

        static void Silence()
        {
            var t = new Lockstep();
            for (int i = 0; i < 6; ++i) t.Push(null, null, true, false);
            Expect(!t.Ring.CanStart, "empty render path needs startup headroom");
            for (int i = 0; i < 2; ++i) t.Push(null, null, true, false);
            Expect(t.Ring.CanStart, "silent packets prime the ring");
            for (int i = 0; i < 50; ++i)
            {
                t.Push(null, null, true, false);
                t.Pull(100);
                for (int k = 0; k < t.Out.Length; ++k) Expect(t.Out[k] == 0, "silence stays silent");
            }
            Expect(t.Ring.Running && t.Ring.Rebuffers == 0, "silence keeps running");
            Expect(t.Ring.Left == 0 && t.Ring.Right == 0, "silent meters");
            // Audible packet surrounded by silent ones: interior matches, flanks die out.
            Wave dc = Dc(8000);
            t.Push(dc, dc, false, false);
            t.Pull(100);
            for (int i = 0; i < 20; ++i) { t.Push(null, null, true, false); t.Pull(100); }
            for (int k = 0; k < t.Out.Length; ++k) Expect(t.Out[k] == 0, "silence after audible packet");
            Console.WriteLine("Silence: ok");
        }

        static void Channels()
        {
            Wave tone = Sine(12000, 997), zero = Dc(0);
            var t = new Lockstep();
            t.Prime(tone, zero);
            int maxRight = 0, maxLeft = 0;
            for (int i = 0; i < 100; ++i)
            {
                t.Step(tone, zero, 100);
                for (int k = 0; k < Packet; ++k)
                {
                    maxLeft = Math.Max(maxLeft, Math.Abs((int)t.Out[2 * k]));
                    maxRight = Math.Max(maxRight, Math.Abs((int)t.Out[2 * k + 1]));
                }
            }
            Expect(maxRight == 0, "left-only input leaks into right: " + maxRight);
            Expect(maxLeft > 11800 && maxLeft <= 12010, "left level " + maxLeft);

            t = new Lockstep();
            t.Prime(zero, tone);
            maxRight = maxLeft = 0;
            for (int i = 0; i < 100; ++i)
            {
                t.Step(zero, tone, 100);
                for (int k = 0; k < Packet; ++k)
                {
                    maxLeft = Math.Max(maxLeft, Math.Abs((int)t.Out[2 * k]));
                    maxRight = Math.Max(maxRight, Math.Abs((int)t.Out[2 * k + 1]));
                }
            }
            Expect(maxLeft == 0, "right-only input leaks into left: " + maxLeft);
            Expect(maxRight > 11800 && maxRight <= 12010, "right level " + maxRight);

            t = new Lockstep();
            Wave l = Dc(5000), r = Dc(-3000);
            t.Prime(l, r);
            for (int i = 0; i < 20; ++i) t.Step(l, r, 100);
            Expect(Math.Abs(t.Out[0] - 5000) <= 1 && Math.Abs(t.Out[1] + 3000) <= 1, "channel order");
            Console.WriteLine("Channels: ok");
        }

        static void Attenuation()
        {
            Wave l = Dc(10000), r = Dc(-10000);
            int[] volumes = { 100, 50, 25, 0, 150, -5, 100 };
            int[] expect = { 10000, 5000, 2500, 0, 10000, 0, 10000 };
            var t = new Lockstep();
            t.Prime(l, r);
            // Ramp up from zero gain at start: no click.
            t.Step(l, r, 100);
            Expect(Math.Abs((int)t.Out[0]) <= 10000 / 240 + 2, "start ramps from zero: " + t.Out[0]);
            int previous = t.Out[2 * Packet - 2];
            for (int v = 0; v < volumes.Length; ++v)
            {
                int maxJump = 0;
                for (int i = 0; i < 4; ++i)
                {
                    t.Step(l, r, volumes[v]);
                    for (int k = 0; k < Packet; ++k)
                    {
                        maxJump = Math.Max(maxJump, Math.Abs(t.Out[2 * k] - previous));
                        previous = t.Out[2 * k];
                    }
                }
                Expect(maxJump <= 10000 / 240 + 2, "volume step is ramped, jump " + maxJump);
                Expect(Math.Abs(t.Out[2 * Packet - 2] - expect[v]) <= 2 &&
                       Math.Abs(t.Out[2 * Packet - 1] + expect[v]) <= 2,
                       "volume " + volumes[v] + " gives " + t.Out[2 * Packet - 2]);
                Expect(Math.Abs(t.Ring.Left - expect[v]) <= 2 && Math.Abs(t.Ring.Right - expect[v]) <= 2, "meters at volume " + volumes[v]);
            }
            Console.WriteLine("Attenuation: ok");
        }

        // After a reset the ring may only play silence until re-primed, then
        // only the new signal (negative DC); any positive sample is stale audio.
        static void ExpectFreshRecovery(Lockstep t, int rebuffers, string what)
        {
            Wave fresh = Dc(-7000);
            bool restarted = false;
            for (int i = 0; i < 60; ++i)
            {
                t.Step(fresh, fresh, 100);
                for (int k = 0; k < t.Out.Length; ++k)
                    Expect(t.Out[k] <= 0, what + ": stale audio " + t.Out[k] + " at pull " + i);
                if (!t.Ring.Running)
                {
                    Expect(!restarted, what + ": stopped again");
                    for (int k = 0; k < t.Out.Length; ++k) Expect(t.Out[k] == 0, what + ": output while refilling");
                }
                else restarted = true;
            }
            Expect(restarted, what + ": did not restart");
            Expect(t.Ring.Rebuffers == rebuffers, what + ": rebuffers " + t.Ring.Rebuffers);
            Expect(Math.Abs(t.Out[0] + 7000) <= 2 && Math.Abs(t.Out[1] + 7000) <= 2, what + ": recovered level " + t.Out[0]);
        }

        static void Overflow()
        {
            Wave old = Dc(12000);
            var t = new Lockstep();
            t.Prime(old, old);
            for (int i = 0; i < 20; ++i) t.Step(old, old, 100);
            Expect(t.Out[0] == 12000, "steady before overflow");
            // The output side stops; the source keeps writing.
            while (t.Ring.Level + Packet <= Room) t.Push(old, old, false, false);
            Expect(t.Ring.Rebuffers == 0, "no reset before the ring is full");
            Wave fresh = Dc(-7000);
            t.Push(fresh, fresh, false, false);
            Expect(t.Ring.Rebuffers == 1 && !t.Ring.Running, "overflow resets the ring");
            Expect(t.Ring.Level == Packet, "overflow keeps only the newest packet, level " + t.Ring.Level);
            ExpectFreshRecovery(t, 1, "overflow");
            Console.WriteLine("Overflow: ok");
        }

        static void Discontinuity()
        {
            Wave old = Dc(12000), fresh = Dc(-7000);
            var t = new Lockstep();
            t.Prime(old, old);
            for (int i = 0; i < 20; ++i) t.Step(old, old, 100);
            t.Push(fresh, fresh, false, true);
            Expect(t.Ring.Rebuffers == 1 && !t.Ring.Running && t.Ring.Level == Packet, "discontinuity resets the ring");
            t.Pull(100);
            for (int k = 0; k < t.Out.Length; ++k) Expect(t.Out[k] == 0, "discontinuity drops queued audio");
            ExpectFreshRecovery(t, 1, "discontinuity");

            // A discontinuity before playback starts is not a rebuffer.
            var u = new Lockstep();
            u.Push(old, old, false, false);
            u.Push(fresh, fresh, false, true);
            Expect(u.Ring.Rebuffers == 0 && u.Ring.Level == Packet, "discontinuity while priming");
            Console.WriteLine("Discontinuity: ok");
        }

        static void Underflow()
        {
            Wave old = Dc(12000);
            var t = new Lockstep();
            t.Prime(old, old);
            for (int i = 0; i < 20; ++i) t.Step(old, old, 100);
            // Source stops; output keeps pulling.
            int pulls = 0;
            while (t.Ring.Running)
            {
                t.Pull(100);
                Expect(++pulls < 20, "underflow never detected");
            }
            Expect(t.Ring.Rebuffers == 1 && t.Ring.Level == 0, "underflow resets, level " + t.Ring.Level);
            for (int k = 0; k < t.Out.Length; ++k) Expect(t.Out[k] == 0, "underflow output is silent");
            for (int i = 0; i < 5; ++i)
            {
                t.Pull(100);
                for (int k = 0; k < t.Out.Length; ++k) Expect(t.Out[k] == 0, "silent while starved");
            }
            Expect(t.Ring.Rebuffers == 1, "starved pulls do not count again");
            ExpectFreshRecovery(t, 1, "underflow");
            Console.WriteLine("Underflow: ok");
        }

        // The computer stalls for 100 ms and the source keeps writing. The
        // queue must come back to its target soon and without a click.
        static void Backlog(int block)
        {
            int goal = AudioRing.Goal(block, 2880), target = AudioRing.Need(Packet, goal);
            var ring = new AudioRing(target);
            var input = new short[Packet * 2];
            var output = new short[block * 2];
            Wave tone = Sine(9000, 997);
            long pushed = 0, pulled = 0;
            int previous = 0, step = 0, settled = -1, padding = goal - block;
            while (pulled < 4 * AudioRing.Rate)
            {
                bool stalled = pulled >= AudioRing.Rate && pushed - pulled < target + 4800;
                while (pushed - pulled < (stalled || pulled >= AudioRing.Rate ? target + 4800 : target))
                {
                    Fill(input, pushed, Packet, tone, tone);
                    ring.Push(input, Packet, false, false);
                    pushed += Packet;
                }
                ring.Pull(output, block, padding, 100);
                pulled += block;
                for (int k = 0; k < block; ++k)
                {
                    step = Math.Max(step, Math.Abs(output[2 * k] - previous));
                    previous = output[2 * k];
                }
                if (pulled > AudioRing.Rate + block && settled < 0 && ring.Level + padding < target + 960) settled = (int)(pulled - AudioRing.Rate);
            }
            string tag = "backlog, blocks of " + block + ": ";
            Expect(ring.Cuts == 1 && ring.Rebuffers == 0 && ring.Running, tag + "cuts " + ring.Cuts + ", rebuffers " + ring.Rebuffers);
            Expect(settled > 0 && settled < AudioRing.Rate / 2, tag + "settled after " + settled);
            Expect(step < 1300, tag + "click, sample step " + step);
            Console.WriteLine(tag + "ok, back after " + settled * 1000 / AudioRing.Rate + " ms, max step " + step);
        }

        // Event simulation of two free-running clocks. The source delivers
        // 480-frame packets at 48 kHz * (1 + ppm), with up to 6 ms of jitter
        // and occasional 12 ms bursts. The render device drains at exactly
        // 48 kHz; the worker polls every 8-12 ms and tops up to 1440 frames.
        static double Drift(int ppm, int seed, double baseline)
        {
            const double Seconds = 150, Tail = 30;
            var rnd = new Random(seed);
            var ring = new AudioRing(AudioRing.MaxTarget);
            var input = new short[Packet * 2];
            var output = new short[Goal * 2];
            Wave left = Sine(9000, 997), right = Sine(6000, 441);
            double period = Packet / (AudioRing.Rate * (1 + ppm * 1e-6));
            long packets = 0;
            double arrival = 0, poll = 0.01, now = 0, queue = 0;
            bool started = false;
            int underruns = 0, prevLeft = 0, maxDiff = 0, outputs = 0;
            double sum = 0, sumL2 = 0, sumR2 = 0;
            int samples = 0, tailMin = int.MaxValue, tailMax = int.MinValue, minLevel = int.MaxValue;
            int rmsCount = 0;
            while (now < Seconds)
            {
                bool push = arrival <= poll;
                double next = push ? arrival : poll;
                if (started)
                {
                    queue -= (next - now) * AudioRing.Rate;
                    if (queue < 0) { ++underruns; queue = 0; }
                }
                now = next;
                if (push)
                {
                    Fill(input, packets * Packet, Packet, left, right);
                    ring.Push(input, Packet, false, false);
                    ++packets;
                    double jitter = rnd.NextDouble() * 0.006 + (rnd.Next(20) == 0 ? 0.012 : 0);
                    arrival = Math.Max(arrival, packets * period + jitter);
                    continue;
                }
                poll = now + 0.008 + rnd.NextDouble() * 0.004;
                if (!ring.CanStart && !started) continue;
                int padding = (int)queue;
                int count = Goal - padding;
                if (count <= 0) continue;
                int occupancy = ring.Level + padding;
                if (started) minLevel = Math.Min(minLevel, ring.Level);
                ring.Pull(output, count, padding, 100);
                queue += count;
                started = true;
                if (now > Seconds - Tail)
                {
                    sum += occupancy;
                    ++samples;
                    tailMin = Math.Min(tailMin, occupancy);
                    tailMax = Math.Max(tailMax, occupancy);
                }
                for (int k = 0; k < count; ++k, ++outputs)
                {
                    int l = output[2 * k];
                    if (outputs > 480) maxDiff = Math.Max(maxDiff, Math.Abs(l - prevLeft));
                    prevLeft = l;
                    if (now > Seconds - 2)
                    {
                        sumL2 += (double)l * l;
                        sumR2 += (double)output[2 * k + 1] * output[2 * k + 1];
                        ++rmsCount;
                    }
                }
            }
            double mean = sum / samples;
            double rmsL = Math.Sqrt(sumL2 / rmsCount), rmsR = Math.Sqrt(sumR2 / rmsCount);
            string tag = "drift " + ppm + " ppm seed " + seed + ": ";
            Expect(ring.Rebuffers == 0 && ring.Running, tag + "rebuffers " + ring.Rebuffers);
            Expect(underruns == 0, tag + "render underruns " + underruns);
            // Keep at least one 10 ms packet of headroom above a pull.
            Expect(minLevel >= Packet, tag + "ring headroom too small, min level " + minLevel);
            // Proportional control: 8e-6 per frame of error, so the steady
            // offset against the 0 ppm run is ppm / 8 frames.
            Expect(ppm == 0 || Math.Abs(mean - baseline - ppm / 8.0) < 100,
                   tag + "steady occupancy offset " + (mean - baseline).ToString("F0"));
            Expect(tailMax - tailMin < 1500, tag + "occupancy wanders " + tailMin + ".." + tailMax);
            // A 997 Hz, 9000-peak sine moves at most ~1175 per sample.
            Expect(maxDiff < 1300, tag + "click, sample step " + maxDiff);
            Expect(Math.Abs(rmsL / (9000 / Math.Sqrt(2)) - 1) < 0.01, tag + "left rms " + rmsL.ToString("F0"));
            Expect(Math.Abs(rmsR / (6000 / Math.Sqrt(2)) - 1) < 0.01, tag + "right rms " + rmsR.ToString("F0"));
            Console.WriteLine(tag + "ok, occupancy " + mean.ToString("F0") + " frames, range " + tailMin + ".." + tailMax +
                              ", min level " + minLevel + ", max step " + maxDiff);
            return mean;
        }
    }
}
