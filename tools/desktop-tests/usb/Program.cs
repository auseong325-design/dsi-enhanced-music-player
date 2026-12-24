// Offline runner for the shared USB audio sources on .NET 10.
// No WASAPI activation, capture, playback, registry or settings access:
// only pure helpers, AudioRing and AudioLink.Pump with simulated ports.
using System.Runtime.InteropServices;

namespace DSiMusic;

internal static class UsbDesktopTests
{
    static void Require(bool ok, string test)
    {
        if (!ok) throw new InvalidOperationException("UsbDesktopTests: " + test);
    }

    // Same pure checks as AudioTests.DeviceTests, without endpoint enumeration.
    static void Identify()
    {
        Require(WindowsAudio.Identify(@"USB\VID_2E8A&PID_0003\TEST") == UsbPresence.Boot, "BOOTSEL");
        Require(WindowsAudio.Identify(@"usb\vid_cafe&pid_5d1a&mi_00\test") == UsbPresence.Source, "Audio IN");
        Require(WindowsAudio.Identify(@"USB\VID_CAFE&PID_5D1B\TEST") == UsbPresence.Speaker, "Audio OUT");
        Require(WindowsAudio.Identify(@"USB\VID_CAFE&PID_5D1C&MI_02\TEST") == UsbPresence.Speaker, "Audio OUT with remote");
        Require(WindowsAudio.Identify(@"USB\VID_CAFE&PID_5D1D&MI_02\TEST") == UsbPresence.Speaker, "Audio OUT with remote and song");
        Require(WindowsAudio.Identify(@"USB\VID_CAFE&PID_5D1E\TEST") == UsbPresence.None, "next PID");
        Require(WindowsAudio.Identify(@"USB\VID_CAFE&PID_5D1B1\TEST") == UsbPresence.None, "PID prefix");
        Console.WriteLine("USB identify passed");
    }

    static void Runtime()
    {
        Require(Environment.Is64BitProcess, "x64 process");
        Require(RuntimeInformation.FrameworkDescription.StartsWith(".NET 10", StringComparison.Ordinal),
                "runtime " + RuntimeInformation.FrameworkDescription);
        Console.WriteLine("Runtime: {0}, {1}", RuntimeInformation.FrameworkDescription, RuntimeInformation.ProcessArchitecture);
    }

    // BridgeTests reads test-stereo.s16 from the current directory. When the
    // emulator capture is not supplied, write a synthetic 1 s fixture with the
    // tones Verify() expects: 997 Hz left, 1499 Hz right, 48 kHz s16le stereo.
    static string Fixture(string? supplied)
    {
        const string name = "test-stereo.s16";
        if (supplied != null)
        {
            Require(new FileInfo(supplied).Length == 48000 * 4, "fixture size");
            File.Copy(supplied, name, true);
            return "emulator capture " + supplied;
        }
        var pcm = new byte[48000 * 4];
        for (int i = 0; i < 48000; ++i)
        {
            short l = (short)Math.Round(12000 * Math.Sin(2 * Math.PI * 997 * i / 48000.0));
            short r = (short)Math.Round(12000 * Math.Sin(2 * Math.PI * 1499 * i / 48000.0));
            BitConverter.TryWriteBytes(pcm.AsSpan(4 * i), l);
            BitConverter.TryWriteBytes(pcm.AsSpan(4 * i + 2), r);
        }
        File.WriteAllBytes(name, pcm);
        return "synthetic tones";
    }

    static int Main(string[] args)
    {
        try
        {
            Runtime();
            Identify();
            RingTests.Run();
            int at = Array.IndexOf(args, "--fixture");
            string source = Fixture(at >= 0 && at + 1 < args.Length ? args[at + 1] : null);
            Console.WriteLine("Bridge fixture: {0}", source);
            AudioLink.TestBridge();
            Console.WriteLine("USB desktop tests passed");
            return 0;
        }
        catch (Exception err)
        {
            Console.Error.WriteLine(err);
            return 1;
        }
    }
}
