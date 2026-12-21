using System.Net;
using System.Net.NetworkInformation;
using System.Net.Sockets;
using System.Security.Cryptography;
using System.Security.Cryptography.X509Certificates;

namespace DsiMusic.Wifi;

// The PC private key never leaves this user's DPAPI store. The card trusts the
// exact DER certificate and proves possession of a different random token inside TLS.
internal sealed class Identity : IDisposable
{
    internal const int Port = 47731;
    internal X509Certificate2 Certificate { get; }
    internal byte[] Token { get; }
    internal static string DefaultStore => Path.Combine(
        Environment.GetFolderPath(Environment.SpecialFolder.LocalApplicationData),
        "DSiMusic", "WiFi", "identity.bin");

    private Identity(X509Certificate2 cert, byte[] token)
    {
        Certificate = cert;
        Token = token;
    }

    internal static Identity? Load(string path)
    {
        if (!File.Exists(path)) return null;
        if (new FileInfo(path).Length is < 64 or > 32768)
            throw new InvalidDataException("PC 등록 파일의 크기가 맞지 않습니다.");
        var plain = ProtectedData.Unprotect(File.ReadAllBytes(path), "DSi Music Wi-Fi v1"u8.ToArray(),
            DataProtectionScope.CurrentUser);
        try
        {
            if (plain.Length < 100 || !plain.AsSpan(0,4).SequenceEqual("DMK1"u8))
                throw new InvalidDataException("PC 등록 파일이 손상되었습니다.");
            var cert = X509CertificateLoader.LoadPkcs12(plain.AsSpan(36), null,
                X509KeyStorageFlags.UserKeySet);
            if (!cert.HasPrivateKey) throw new InvalidDataException("PC 인증서에 개인 키가 없습니다.");
            return new Identity(cert, plain[4..36]);
        }
        finally { CryptographicOperations.ZeroMemory(plain); }
    }

    internal static void AtomicCreate(string file, ReadOnlySpan<byte> bytes)
    {
        var temp = file + "." + Guid.NewGuid().ToString("N") + ".tmp";
        bool made = false;
        try
        {
            using (var stream = new FileStream(temp, FileMode.CreateNew, FileAccess.Write, FileShare.None,
                                               4096, FileOptions.WriteThrough))
            {
                made = true;
                stream.Write(bytes);
                stream.Flush(true);
            }
            Check(temp, bytes);
            File.Move(temp, file, overwrite: false);
            made = false;
            Check(file, bytes);
        }
        finally { if (made) File.Delete(temp); }
    }

    private static void Check(string path, ReadOnlySpan<byte> expected)
    {
        if (new FileInfo(path).Length != expected.Length ||
            !CryptographicOperations.FixedTimeEquals(File.ReadAllBytes(path), expected))
            throw new IOException("이미 다른 등록 정보가 있거나 파일을 확인할 수 없습니다. 카드를 확인해 주세요.");
    }

    private static void Create(string path)
    {
        using var key = ECDsa.Create(ECCurve.NamedCurves.nistP256);
        var request = new CertificateRequest("CN=dsi-music.local", key, HashAlgorithmName.SHA256);
        var san = new SubjectAlternativeNameBuilder();
        san.AddDnsName("dsi-music.local");
        request.CertificateExtensions.Add(san.Build());
        request.CertificateExtensions.Add(new X509BasicConstraintsExtension(false, false, 0, true));
        request.CertificateExtensions.Add(new X509KeyUsageExtension(X509KeyUsageFlags.DigitalSignature, true));
        request.CertificateExtensions.Add(new X509EnhancedKeyUsageExtension(
            new OidCollection { new Oid("1.3.6.1.5.5.7.3.1") }, false));
        var now = DateTimeOffset.UtcNow;
        using var cert = request.CreateSelfSigned(now.AddDays(-1), now.AddYears(10));
        var pfx = cert.Export(X509ContentType.Pkcs12);
        var plain = new byte[36 + pfx.Length];
        try
        {
            "DMK1"u8.CopyTo(plain);
            RandomNumberGenerator.Fill(plain.AsSpan(4,32));
            pfx.CopyTo(plain,36);
            var blob = ProtectedData.Protect(plain, "DSi Music Wi-Fi v1"u8.ToArray(), DataProtectionScope.CurrentUser);
            Directory.CreateDirectory(Path.GetDirectoryName(path)!);
            AtomicCreate(path, blob);
        }
        finally
        {
            CryptographicOperations.ZeroMemory(pfx);
            CryptographicOperations.ZeroMemory(plain);
        }
    }

    // A legacy offline ROM has the same filename. Match the link-enabled build
    // marker as well as the card layout before creating any registration data.
    internal static bool LinkPlayer(string path, bool fixture)
    {
        var file = new FileInfo(path);
        if (!file.Exists || (file.Attributes & FileAttributes.ReparsePoint)!=0) return false;
        if (fixture) return true;
        if (file.Length is < 1024 or > 16*1024*1024) return false;
        using var input = file.OpenRead();
        Span<byte> block = stackalloc byte[16384];
        int tail = 0;
        while (true)
        {
            int read = input.Read(block[tail..]);
            if (read==0) return false;
            var data = block[..(tail+read)];
            if (data.IndexOf(" unified "u8)>=0 || data.IndexOf(" wifi "u8)>=0)
            {
                int start = data.IndexOf("DSi Music "u8);
                if (start>=0)
                {
                    var version = data[start..Math.Min(data.Length,start+64)];
                    if (version.IndexOf(" unified "u8)>=0 || version.IndexOf(" wifi "u8)>=0) return true;
                }
            }
            tail = Math.Min(64, data.Length);
            data[^tail..].CopyTo(block);
        }
    }

    // Only pair a DSi Music card. Never create anything on an arbitrary drive,
    // a UF2 bootloader, a network share or a folder redirected through a junction.
    internal static Identity Pair(string path, string root, bool fixture = false, bool checkOnly = false)
    {
        var folder = Path.TrimEndingDirectorySeparator(Path.GetFullPath(root));
        if (!fixture)
        {
            var drive = new DriveInfo(folder);
            if (!drive.IsReady || drive.DriveType != DriveType.Removable ||
                !string.Equals(folder, drive.RootDirectory.FullName, StringComparison.OrdinalIgnoreCase) ||
                !string.Equals(drive.DriveFormat, "FAT32", StringComparison.OrdinalIgnoreCase))
                throw new IOException("플레이어를 설치한 FAT32 이동식 SD 카드의 루트를 선택해 주세요.");
        }
        var data = Path.Combine(folder, "_dsimusic");
        var wifi = Path.Combine(data, "wifi");
        var roms = Path.Combine(folder,"roms");
        if (!Directory.Exists(data) || !Directory.Exists(roms) ||
            (File.GetAttributes(roms) & FileAttributes.ReparsePoint) != 0 ||
            !(LinkPlayer(Path.Combine(roms,"dsi_music.nds"),fixture) ||
              LinkPlayer(Path.Combine(roms,"dsi_music_wifi.nds"),fixture)) ||
            File.Exists(Path.Combine(folder, "INFO_UF2.TXT")) ||
            (File.GetAttributes(data) & FileAttributes.ReparsePoint) != 0 ||
            (Directory.Exists(wifi) && (File.GetAttributes(wifi) & FileAttributes.ReparsePoint) != 0))
            throw new IOException("이 위치에서 플레이어와 _dsimusic 폴더를 확인할 수 없습니다.");
        var pair = Path.Combine(wifi, "pairing.dat");
        var entropy = Path.Combine(wifi, "random.dat");
        if (!checkOnly && !File.Exists(path))
        {
            if (File.Exists(pair))
                throw new IOException("이미 등록한 카드입니다. 원래 등록한 Windows 계정을 사용해 주세요.");
            Create(path);
        }
        var identity = Load(path) ?? throw new IOException("등록 정보를 읽을 수 없습니다.");
        try
        {
            byte[] der = identity.Certificate.RawData;
            if (der.Length > 1536) throw new InvalidDataException("등록 인증서가 너무 큽니다.");
            byte[] card = new byte[68 + der.Length];
            "DMW1"u8.CopyTo(card);
            identity.Token.CopyTo(card, 4);
            der.CopyTo(card, 36);
            SHA256.HashData(card.AsSpan(0,card.Length-32), card.AsSpan(card.Length-32));
            if (!checkOnly) Directory.CreateDirectory(wifi);
            if (File.Exists(pair)) Check(pair, card);
            // The client evolves its DRBG seed before every handshake. Never reset
            // an existing card's seed when verifying the pairing a second time.
            if (!checkOnly && !File.Exists(entropy))
                AtomicCreate(entropy, RandomNumberGenerator.GetBytes(32));
            if (new FileInfo(entropy).Length != 32 || !File.ReadAllBytes(entropy).Any(b => b!=0))
                throw new IOException("카드의 난수 초기화 파일이 손상되었습니다.");
            if (!checkOnly && !File.Exists(pair)) AtomicCreate(pair, card);
            Check(pair, card);
            return identity;
        }
        catch { identity.Dispose(); throw; }
    }

    public void Dispose()
    {
        CryptographicOperations.ZeroMemory(Token);
        Certificate.Dispose();
    }

    internal byte[] Beacon(IPAddress ip)
    {
        byte[] packet = new byte[40];
        "DMA1"u8.CopyTo(packet);
        ip.GetAddressBytes().CopyTo(packet, 4);
        HMACSHA256.HashData(Token, packet.AsSpan(0, 8), packet.AsSpan(8));
        return packet;
    }
}

internal static class PrivateLan
{
    internal static uint Number(IPAddress ip) =>
        System.Buffers.Binary.BinaryPrimitives.ReadUInt32BigEndian(ip.GetAddressBytes());

    internal static bool IsPrivate(IPAddress ip)
    {
        if (ip.AddressFamily != AddressFamily.InterNetwork) return false;
        var b = ip.GetAddressBytes();
        return b[0] == 10 || (b[0] == 172 && b[1] is >= 16 and <= 31) || (b[0] == 192 && b[1] == 168);
    }

    internal static bool Allows(Adapter nic, IPAddress ip)
    {
        if (!IsPrivate(ip) || !IsPrivate(nic.Address)) return false;
        uint us = Number(nic.Address), them = Number(ip), mask = Number(nic.Mask);
        uint host = ~mask;
        return us != them && host is >= 3 and <= 0x00ffffff && (host & (host + 1)) == 0 &&
            ((us ^ them) & mask) == 0 && (them & host) != 0 && (them & host) != host;
    }

    internal static IReadOnlyList<Adapter> List()
    {
        var result = new List<Adapter>();
        foreach (var dev in NetworkInterface.GetAllNetworkInterfaces())
        {
            if (dev.OperationalStatus != OperationalStatus.Up ||
                dev.NetworkInterfaceType is NetworkInterfaceType.Loopback or NetworkInterfaceType.Tunnel or NetworkInterfaceType.Ppp)
                continue;
            // A PC with an Internet-facing Ethernet port often also has an
            // internal WSL, VM or VPN address. Never suggest those as a WLAN.
            if (dev.Name.Contains("WSL",StringComparison.OrdinalIgnoreCase) ||
                dev.Description.Contains("Host-Only",StringComparison.OrdinalIgnoreCase) ||
                dev.Description.Contains("VMware Virtual",StringComparison.OrdinalIgnoreCase) ||
                dev.Description.Contains("WireGuard",StringComparison.OrdinalIgnoreCase)) continue;
            var properties = dev.GetIPProperties();
            foreach (var i in properties.UnicastAddresses)
            {
                if (!IsPrivate(i.Address) || i.PrefixLength is < 8 or > 30 ||
                    i.DuplicateAddressDetectionState!=DuplicateAddressDetectionState.Preferred) continue;
                var nic = new Adapter(dev.Name, i.Address, i.IPv4Mask);
                if (!IsPrivate(Broadcast(nic))) continue;
                result.Add(nic);
            }
        }
        return result.OrderByDescending(x => Number(x.Address) >> 16 == 0xc0a8).ThenBy(x => x.Name).ToArray();
    }

    internal static IPAddress Broadcast(Adapter nic)
    {
        byte[] address = nic.Address.GetAddressBytes(), mask = nic.Mask.GetAddressBytes();
        for (int i = 0; i < 4; ++i) address[i] |= (byte)~mask[i];
        return new IPAddress(address);
    }
}
