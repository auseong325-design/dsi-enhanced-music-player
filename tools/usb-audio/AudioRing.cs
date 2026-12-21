using System;

namespace DSiMusic
{
    // A single WASAPI worker owns the ring, hence no locks or per-period
    // allocation. Bound latency even if one of the two USB clocks stops.
    internal sealed class AudioRing
    {
        internal const int Rate = 48000;
        internal const int Prime = 2880; // 60 ms available before starting
        // Aim for 60 ms of captured audio plus two 10 ms render periods.
        // Padding is zero on the very first pull. Sampling the target then
        // can leave too little reserve when the capture clock runs slow.
        const int Target = Prime + Rate / 50;
        const int Capacity = 16384, Mask = Capacity - 1;
        const int Taps = 40, Phases = 1024, Half = Taps / 2;
        static readonly float[] Kernel = BuildKernel();
        readonly short[] data = new short[Capacity * 2];
        int start, end;
        double phase, gain, error;
        bool running;

        internal int Rebuffers { get; private set; }
        internal int Left { get; private set; }
        internal int Right { get; private set; }
        internal int Level { get { return end - start; } }
        internal bool Running { get { return running; } }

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
            running = false;
            phase = error = gain = 0;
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

        internal void Pull(short[] dst, int frames, int padding, int volume)
        {
            if (frames < 0 || frames > Prime - Taps || padding < 0 || dst.Length < 2 * frames)
                throw new ArgumentOutOfRangeException("frames");
            if (!running && Level >= Prime && padding >= Target - Level) running = true;
            if (!running || Level < frames + Half + 8)
            {
                if (running) Reset();
                Array.Clear(dst, 0, 2 * frames);
                return;
            }
            // Limit the correction to 0.2%. Low-pass the 10 ms WASAPI
            // packet jitter before estimating clock drift from occupancy.
            double smoothing = Math.Min(1, frames / 24000.0);
            error += (Level + padding - Target - error) * smoothing;
            double step = 1 + Math.Max(-0.002, Math.Min(0.002, error * 0.000002));
            double to = Math.Max(0, Math.Min(100, volume)) / 100.0;
            int left = 0, right = 0;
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
