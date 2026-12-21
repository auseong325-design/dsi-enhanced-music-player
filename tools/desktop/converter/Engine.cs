namespace DsiMusic.Desktop;

// The public preview has no bundled Python interpreter or codec binaries.
internal sealed class Engine : IDisposable
{
    public string FileName { get; } = Path.Combine(AppContext.BaseDirectory, "Converter", ".venv", "Scripts", "python.exe");
    internal Engine()
    {
        if (!File.Exists(FileName) || !File.Exists(Path.Combine(AppContext.BaseDirectory, "Converter", "prepare_media.py")))
            throw new FileNotFoundException("변환 기능은 PC 폴더의 Install-Converter.cmd를 실행한 뒤 사용하세요. Run Install-Converter.cmd first.");
    }
    public void Dispose() { }
}
