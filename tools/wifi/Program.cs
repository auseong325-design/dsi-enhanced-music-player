using System.Security.Cryptography;

namespace DsiMusic.Wifi;

internal static class Program
{
    [STAThread]
    private static int Main(string[] args)
    {
        try
        {
            if (args.Length == 2 && args[0] is "--pair-card" or "--check-card")
            {
                using var card = Identity.Pair(Identity.DefaultStore,args[1],checkOnly:args[0]=="--check-card");
                return 0;
            }
            if (args.Length==1 && args[0]=="--check-lan") return PrivateLan.List().Count>0 ? 0 : 6;
            if (args.Length != 0) return 2;
            ApplicationConfiguration.Initialize();
            using var link = new DeviceLink();
            using var form = new LinkForm(link);
            Application.Run(form);
            return 0;
        }
        catch (Exception error)
        {
            if (args.Length == 0)
                MessageBox.Show(error.Message,"DSi Fliptune Wi-Fi",MessageBoxButtons.OK,MessageBoxIcon.Warning);
            return error switch { CryptographicException=>3, IOException=>4, UnauthorizedAccessException=>5, _=>1 };
        }
    }
}
