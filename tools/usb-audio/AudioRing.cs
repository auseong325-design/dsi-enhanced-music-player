using System;

namespace DSiMusic
{
    // A single WASAPI worker owns the ring, hence no locks or per-period
    // allocation. Bound latency even if one of the two USB clocks stops.
    internal sealed class AudioRing
    {
        internal const int Rate = 48000;
        internal const int MaxPull = 2840;
        // Audio waiting on both sides of a pull: the ring plus the endpoint.
        // Every frame of it is delay, so the caller starts low and raises it
        // only after this computer has shown that it needs more.
        internal const int MinTarget = 600, MaxTarget = 3840;
        // The queue never needs to stay this far above the target. A stall of
        // the computer leaves such a backlog behind, and bending the pitch
        // would take minutes to get rid of it.
        const int Excess = 960;
        // Correction per frame of error. A clock 300 ppm off then settles 38
        // frames from the target: a short queue has no room for much more.
        const double Bend = 0.000008;
        const int Capacity = 16384, Mask = Capacity - 1;
        const int Taps = 40, Phases = 1024, Half = Taps / 2;
        internal const int Reach = Half + 8;    // read beyond the last frame of a pull
        static readonly float[] Kernel = BuildKernel();
        readonly short[] data = new short[Capacity * 2];
        int start, end;
        double phase, gain, error;
        bool running, cut;
        int target;

        internal AudioRing(int target) { Target = target; }
        internal int Target
        {
            get { return target; }
            set { target = Math.Max(MinTarget, Math.Min(MaxTarget, value)); }
        }
        internal int Cuts { get; private set; }
        internal int Rebuffers { get; private set; }
        internal int Left { get; private set; }
        internal int Right { get; private set; }
        internal int Level { get { return end - start; } }
        internal bool Running { get { return running; } }

        // What was sent to the output last, before the volume. For display:
        // the window reads it from its own thread.
        const int Kept = 4096;
        readonly short[] kept = new short[Kept * 2];
        int written;
        internal int Latest(short[] dst)
        {
            lock (kept)
            {
                int n = Math.Min(Math.Min(dst.Length / 2, Kept), written);
                for (int i = 0; i < n; ++i)
                {
                    int at = ((written - n + i) & (Kept - 1)) * 2;
                    dst[2 * i] = kept[at];
                    dst[2 * i + 1] = kept[at + 1];
                }
                return n;
            }
        }

        // The render queue: what the engine takes at once and a margin for
        // this thread waking up late.
        internal static int Goal(int period, int frames)
        {
            return Math.Min(frames, period + Math.Max(period / 2, 72));
        }

        // Both engines work in fixed steps with clocks of their own. At the
        // worst moment a pull happens just before the next captured packet:
        // that packet, the pull itself, the filter and 5 ms must be there.
        internal static int Need(int packet, int goal)
        {
            return packet + goal + Reach + Rate / 200;
        }

        // Windowed sinc fractional delay. Unit DC gain for every phase.
        static float[] BuildKernel()
        {
            var kernel = new float[Phases * Taps];
            for (int p = 0; p < Phases; ++p)
            {
                double sum = 0;
                for (int n = 0; n < Taps; ++n)
                {
                    double x = n - Half + 1 - (double)p / Phases;
                    double a = Math.PI * x;
                    double window = 0.42 + 0.5 * Math.Cos(a / Half) + 0.08 * Math.Cos(2 * a / Half);
                    double c = window * (x == 0 ? 1 : Math.Sin(a) / a);
                    kernel[p * Taps + n] = (float)c;
                    sum += c;
                }
                for (int n = 0; n < Taps; ++n)
                    kernel[p * Taps + n] /= (float)sum;
            }
            return kernel;
        }

        internal void Reset()
        {
            if (running) ++Rebuffers;
            running = cut = false;
            phase = error = gain = 0;
            lock (kept) written = 0;
            start = end = 0;
            Left = Right = 0;
            // The first tap reads the region immediately before frame 0.
            Array.Clear(data, (Capacity - Half) * 2, Half * 2);
        }

        internal void Push(short[] src, int frames, bool silent, bool discontinuity)
        {
            if (frames < 0 || frames > Capacity - Taps || (!silent && (src == null || src.Length < frames * 2)))
                throw new ArgumentOutOfRangeException("frames");
            if (discontinuity || Level + frames > Capacity - Taps) Reset();
            int first = Math.Min(frames, Capacity - (end & Mask));
            int dst = (end & Mask) * 2;
            if (silent)
            {
                Array.Clear(data, dst, first * 2);
                Array.Clear(data, 0, (frames - first) * 2);
            }
            else
            {
                Array.Copy(src, 0, data, dst, first * 2);
                Array.Copy(src, first * 2, data, 0, (frames - first) * 2);
            }
            end += frames;
        }

        // With an empty output queue the ring must cover the entire target.
        internal bool CanStart { get { return Level >= Target; } }

        // Drop the oldest audio. Only while the gain is zero.
        void Trim(int padding)
        {
            int extra = Level + padding - Target;
            if (extra <= 0) return;
            start += Math.Min(extra, Level);
            error = 0;
        }

        internal void Pull(short[] dst, int frames, int padding, int volume)
        {
            if (frames < 0 || frames > MaxPull || padding < 0 || dst.Length < 2 * frames)
                throw new ArgumentOutOfRangeException("frames");
            if (!running && Level + padding >= Target)
            {
                running = true;
                Trim(padding);
            }
            // Both ends of a cut are silent: fade out, skip the backlog, fade in.
            if (cut && gain == 0)
            {
                Trim(padding);
                ++Cuts;
                cut = false;
            }
            if (!running || Level < frames + Reach)
            {
                if (running) Reset();
                Array.Clear(dst, 0, 2 * frames);
                return;
            }
            // Limit the correction to 0.2%, 3 cents. Low-pass the 10 ms WASAPI
            // packet jitter before estimating clock drift from occupancy.
            double smoothing = Math.Min(1, frames / 24000.0);
            error += (Level + padding - Target - error) * smoothing;
            double step = 1 + Math.Max(-0.002, Math.Min(0.002, error * Bend));
            double to = Math.Max(0, Math.Min(100, volume)) / 100.0;
            if (error > Excess) cut = true;
            if (cut) to = 0;
            int left = 0, right = 0;
            lock (kept)
            for (int i = 0; i < frames; ++i)
            {
                double l = 0, r = 0;
                int row = (int)(phase * Phases) * Taps;
                int x = start - Half + 1;
                for (int k = 0; k < Taps; ++k)
                {
                    int at = ((x + k) & Mask) * 2;
                    double w = Kernel[row + k];
                    l += w * data[at];
                    r += w * data[at + 1];
                }
                int slot = (written & (Kept - 1)) * 2;
                kept[slot] = (short)Clamp(l);
                kept[slot + 1] = (short)Clamp(r);
                if (++written >= 1 << 30) written -= 1 << 29;
                gain += Math.Max(-1.0 / 240, Math.Min(1.0 / 240, to - gain));
                int a = Clamp(l * gain);
                int b = Clamp(r * gain);
                dst[2 * i] = (short)a;
                dst[2 * i + 1] = (short)b;
                left = Math.Max(left, Math.Abs(a));
                right = Math.Max(right, Math.Abs(b));
                phase += step;
                int advance = (int)phase;
                start += advance;
                phase -= advance;
            }
            Left = left;
            Right = right;
            if (start >= Capacity) { start -= Capacity; end -= Capacity; }
        }

        static int Clamp(double v)
        {
            return (int)Math.Min(32767, Math.Max(-32768, Math.Round(v)));
        }
    }
}
