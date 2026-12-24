using System;
using System.Reflection;
using System.Runtime.InteropServices;
using System.Windows.Forms;

[assembly: AssemblyTitle("DSi Fliptune USB Audio Monitor")]
[assembly: AssemblyProduct("DSi Fliptune")]
[assembly: AssemblyDescription("Monitor the DSpico USB audio stream on a selected PC output")]
[assembly: AssemblyVersion("0.52.0.0")]

namespace DSiMusic
{
    internal static class Program
    {
        [DllImport("user32.dll")]
        static extern bool SetProcessDPIAware();

        [STAThread]
        static void Main()
        {
            SetProcessDPIAware();
            Application.EnableVisualStyles();
            Application.SetCompatibleTextRenderingDefault(false);
            using (var window = new MonitorForm()) Application.Run(window);
        }
    }
}
