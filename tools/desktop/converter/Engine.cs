using System.Security.Cryptography;

namespace DsiMusic.Desktop;

internal sealed class Engine : IDisposable
{
    public string FileName { get; }
    private readonly string folder;

    internal Engine()
    {
        var assembly = typeof(Engine).Assembly;
        using var input = assembly.GetManifestResourceStream("DSiMusic.Engine")!;
        using var expected = new StreamReader(assembly.GetManifestResourceStream("DSiMusic.Checksum")!);
        folder = Directory.CreateTempSubdirectory("DSiMusic-").FullName;
        FileName = Path.Combine(folder, "DSi-Media.exe");
        try
        {
            using var exe = new FileStream(FileName, FileMode.CreateNew, FileAccess.ReadWrite, FileShare.None);
            input.CopyTo(exe);
            exe.Position = 0;
            var actual = Convert.ToHexStringLower(SHA256.HashData(exe));
            if (!expected.ReadToEnd().StartsWith(actual + "  DSi-Media.exe", StringComparison.Ordinal))
                throw new InvalidDataException("미디어 변환 엔진이 손상되었습니다.");
        }
        catch { Dispose(); throw; }
    }

    public void Dispose()
    {
        try { File.Delete(FileName); Directory.Delete(folder); }
        catch (Exception e) when (e is IOException or UnauthorizedAccessException) { }
    }
}
