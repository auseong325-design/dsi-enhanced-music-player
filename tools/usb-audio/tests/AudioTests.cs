// Test-only launcher, never linked into the monitor. The optional Windows
// smoke test does not open capture or start playback on any endpoint.
using System;
using System.Collections.Generic;
using System.Drawing;
using System.Drawing.Imaging;
using System.Reflection;
using System.Runtime.InteropServices;
using System.Windows.Forms;

namespace DSiMusic
{
    internal sealed partial class MonitorForm
    {
        protected override bool ShowWithoutActivation { get { return true; } }
    }

    internal static class AudioTests
    {
        [DllImport("user32.dll")]
        static extern bool SetProcessDPIAware();

        static T Field<T>(MonitorForm window, string name)
        {
            return (T)typeof(MonitorForm).GetField(name, BindingFlags.Instance | BindingFlags.NonPublic).GetValue(window);
        }

        static void Call(MonitorForm window, string name, params object[] args)
        {
            typeof(MonitorForm).GetMethod(name, BindingFlags.Instance | BindingFlags.NonPublic).Invoke(window, args);
        }

        static void Require(bool ok, string test)
        {
            if (!ok) throw new Exception(test);
        }

        static void DeviceTests()
        {
            Require(WindowsAudio.Identify(@"USB\VID_2E8A&PID_0003\TEST") == UsbPresence.Boot, "BOOTSEL");
            Require(WindowsAudio.Identify(@"usb\vid_cafe&pid_5d1a&mi_00\test") == UsbPresence.Source, "Audio IN");
            Require(WindowsAudio.Identify(@"USB\VID_CAFE&PID_5D1B\TEST") == UsbPresence.Speaker, "Audio OUT");
            Require(WindowsAudio.Identify(@"USB\VID_CAFE&PID_5D1C&MI_02\TEST") == UsbPresence.Speaker, "Audio OUT with remote");
            Require(WindowsAudio.Identify(@"USB\VID_CAFE&PID_5D1D&MI_02\TEST") == UsbPresence.Speaker, "Audio OUT with remote and song");
            Require(WindowsAudio.Identify(@"USB\VID_CAFE&PID_5D1E\TEST") == UsbPresence.None, "next PID");
            Require(WindowsAudio.Identify(@"USB\VID_CAFE&PID_5D1B1\TEST") == UsbPresence.None, "PID prefix");
            Console.WriteLine("Active USB indicators: {0}", WindowsAudio.AttachedUsb());
            var sources = Devices.Inputs();
            var outputs = Devices.Outputs();
            int opened = 0;
            foreach (Endpoint e in sources) Require(Devices.IsSource(e), "Unverified input");
            foreach (Endpoint e in outputs)
            {
                Require(Devices.IsOutput(e), "Unverified output");
                try
                {
                    using (var init = new StreamPort(e))
                        Require(init.Frames > 0 && init.Period > 0 && init.Signal != null && init.Input == null && init.Padding() >= 0,
                                "WASAPI render initialization");
                    opened++;
                }
                catch (COMException err)
                {
                    // An endpoint might be busy or reserved for an exclusive stream.
                    Console.WriteLine("Render unavailable 0x{0:X8}", err.HResult);
                }
            }
            Console.WriteLine("WASAPI inventory: DSpico sources={0}, speaker={1}, outputs={2}, render init={3}",
                              sources.Count, Devices.HasSpeaker(), outputs.Count, opened);
            Require(outputs.Count == 0 || opened > 0, "No output initialized");
        }

        static void Render(MonitorForm form, string file)
        {
            Call(form, "FitHeight", true);
            var root = Field<Control>(form, "root");
            root.PerformLayout();
            Require(root.Width >= 360 && root.Height > 280, "Monitor size");
            using (var bitmap = new Bitmap(root.Width, root.Height))
            {
                root.DrawToBitmap(bitmap, new Rectangle(Point.Empty, bitmap.Size));
                int ink = 0;
                int bg = bitmap.GetPixel(0, 0).ToArgb();
                for (int y = 0; y < bitmap.Height; y += 4)
                    for (int x = 0; x < bitmap.Width; x += 4)
                        if (bitmap.GetPixel(x, y).ToArgb() != bg) ink++;
                Require(ink > 600, "Monitor rendering is blank");
                bitmap.Save(file, ImageFormat.Png);
            }
        }

        static void WindowTests()
        {
            Application.EnableVisualStyles();
            Application.SetCompatibleTextRenderingDefault(false);
            using (MonitorForm form = new MonitorForm())
            {
                // Paint the actual child controls without activating a visible window.
                form.StartPosition = FormStartPosition.Manual;
                form.Location = new Point(-30000, -30000);
                form.ShowInTaskbar = false;
                form.Opacity = 0;
                form.Show();
                Application.DoEvents();
                Field<Timer>(form, "refreshTimer").Stop();
                Call(form, "RefreshDevices", true);
                ComboBox box = Field<ComboBox>(form, "outputBox");
                Require(box.SelectedIndex < 0 && Field<AudioLink>(form, "link") == null, "Auto-start");
                Render(form, "monitor-ko.png");
                typeof(MonitorForm).GetField("korean", BindingFlags.Instance | BindingFlags.NonPublic).SetValue(form, false);
                Call(form, "ApplyLanguage");
                Render(form, "monitor-en.png");

                var first = new Endpoint { Id = "1", Name = "USB test" };
                var second = new Endpoint { Id = "2", Name = "Speaker test" };
                Call(form, "Fill", box, new List<Endpoint> {first, second}, null, false);
                Require(box.SelectedIndex == -1, "Implicit output selection");
                box.SelectedIndex = 0;
                Call(form, "OnPick", box, EventArgs.Empty);
                string wanted = Field<string>(form, "wantedOutput");
                Require(wanted == "1", "Output selection");
                Call(form, "Fill", box, new List<Endpoint> {second}, wanted, false);
                Require(box.SelectedIndex == -1, "Output substitution after unplug");
                Call(form, "Fill", box, new List<Endpoint> {second, first}, wanted, false);
                Require(box.SelectedIndex == 1 && Field<AudioLink>(form, "link") == null, "Output restoration");
            }
            Console.WriteLine("Monitor form passed: ko/en, no auto-start, no device substitution");
        }

        [STAThread]
        static int Main(string[] args)
        {
            try
            {
                SetProcessDPIAware();
                if (Array.IndexOf(args, "--windows") >= 0)
                {
                    DeviceTests();
                    WindowTests();
                }
                if (Array.IndexOf(args, "--bridge") >= 0) AudioLink.TestBridge();
                RingTests.Run();
                return 0;
            }
            catch (Exception err)
            {
                Console.Error.WriteLine(err);
                return 1;
            }
        }
    }
}
