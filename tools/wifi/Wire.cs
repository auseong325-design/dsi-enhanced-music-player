using System.Buffers.Binary;
using System.Net.Security;
using System.Security.Authentication;
using System.Security.Cryptography;
using System.Text;
using System.Diagnostics;

namespace DsiMusic.Wifi;

internal static class TransferPaths
{
    internal const int MaxName = 240, MaxPath = 460;
    internal static readonly UTF8Encoding Utf8 = new(false, true);
    internal static readonly string[] Roots = ["music","photo","video","books","documents","inbox"];

    internal static bool Name(string name)
    {
        if (string.IsNullOrWhiteSpace(name) || name[0] is ' ' or '.' ||
            name[^1] is '.' or ' ' || name.IndexOfAny(Path.GetInvalidFileNameChars()) >= 0 ||
            name.Any(c => char.IsControl(c) || c is >= '\u202a' and <= '\u202e' or >= '\u2066' and <= '\u2069') ||
            Utf8.GetByteCount(name) > MaxName) return false;
        string stem = name.Split('.')[0].TrimEnd().ToUpperInvariant();
        if (stem is "CON" or "PRN" or "AUX" or "NUL" or "CONIN$" or "CONOUT$" or "CLOCK$" ||
            (stem.Length == 4 && stem[..3] is "COM" or "LPT" && "0123456789¹²³".Contains(stem[3]))) return false;
        return true;
    }

    internal static bool Valid(string path)
    {
        if (path == "") return true;
        var parts = path.Split('/');
        return Utf8.GetByteCount(path) <= MaxPath && Roots.Contains(parts[0], StringComparer.OrdinalIgnoreCase)
            && parts.All(Name);
    }

    internal static string Join(string folder, string name)
    {
        var path = folder.Length == 0 ? name : folder + "/" + name;
        if (!Name(name) || !Valid(path)) throw new IOException("지원하지 않는 파일 이름이나 경로입니다.");
        return path;
    }

    internal static bool Audio(string path) => Path.GetExtension(path).ToLowerInvariant() is ".mp3" or ".flac";

    // Automatic placement mirrors the player's reader extensions. It does
    // not imply that a codec or every file in a container can be decoded.
    internal static string Classify(string file) => Path.GetExtension(file).ToLowerInvariant() switch
    {
        ".mp3" or ".flac" or ".m3u" or ".m3u8" or ".lrc" or ".cue" or ".wav" or ".m4a" or ".opus" or ".aac" or ".mid" => "music",
        ".jpg" or ".jpeg" or ".jpe" or ".jfif" or ".mpo" or ".png" or ".apng" or ".gif" or ".bmp" or ".webp" or ".tga" or
        ".icb" or ".vda" or ".vst" or ".qoi" or ".wbmp" or ".ico" or ".cur" or ".tif" or ".tiff" or ".pcx" or ".psd" or
        ".dds" or ".ppm" or ".pgm" or ".pbm" or ".pnm" or ".xbm" or ".xpm" or ".sgi" or ".rgb" or ".rgba" or ".bw" or
        ".sun" or ".ras" or ".dib" or ".dng" or ".arw" or ".sr2" or ".cr2" or ".nef" or ".nrw" or ".pef" or ".srw" or
        ".rw2" or ".orf" or ".raf" or ".heic" or ".heif" or ".hif" or ".avif" or ".jp2" or ".j2k" or ".j2c" or ".jpc" or
        ".jpf" or ".jpx" or ".icns" or ".pfm" => "photo",
        ".mp4" or ".mov" or ".m4v" or ".3gp" or ".3g2" or ".f4v" or ".xvid" or ".divx" or ".dpg" or ".mkv" or ".flv" or
        ".mpg" or ".mpeg" or ".m1v" or ".m2v" or ".vob" or ".ts" or ".mts" or ".m2ts" or ".h264" or ".264" or ".avc" or
        ".webm" or ".ivf" or ".y4m" or ".avi" or ".wmv" or ".ogv" or ".asf" or ".mxf" or ".ogg" or ".rm" or ".rmvb" or
        ".dv" or ".h265" or ".hevc" or ".av1" or ".srt" or ".vtt" or ".ass" => "video",
        ".epub" or ".kepub" or ".fb2" or ".fbz" or ".mobi" or ".prc" or ".azw" or ".azw3" or ".kf8" or ".pdb" or ".tcr" or
        ".cbz" or ".zip" or ".cbt" or ".tar" or ".cbr" or ".rar" or ".cb7" or ".7z" or ".pdf" or ".djvu" or ".dspg" => "books",
        ".txt" or ".text" or ".log" or ".nfo" or ".csv" or ".tsv" or ".ini" or ".json" or ".xml" or ".yaml" or ".yml" or
        ".toml" or ".rst" or ".md" or ".markdown" or ".mdown" or ".docx" or ".odt" or ".fodt" or ".hwpx" or ".hml" or
        ".htm" or ".html" or ".xhtml" or ".xht" or ".rtf" => "documents",
        _ => "inbox"
    };

    internal static IEnumerable<string> PhotoStems(IEnumerable<string> files) =>
        files.Where(path=>Classify(path)=="photo").Select(path=>Path.ChangeExtension(Path.GetFullPath(path),null)!);

    internal static string Destination(string file, HashSet<string> photos) =>
        Path.GetExtension(file).Equals(".dspg",StringComparison.OrdinalIgnoreCase) &&
        photos.Contains(Path.ChangeExtension(Path.GetFullPath(file),null)!) ? "photo" : Classify(file);

}

internal enum Op : byte { Info = 1, List, More, Control, Put, Send, Finish, Get, Read, Digest, Cancel, Play, Enqueue, Theme }
internal sealed class DeviceError(string message, bool cancelQueue=false, byte status=0) : Exception(message)
{
    internal bool CancelQueue { get; } = cancelQueue;
    internal bool Invalid => status == 2; // an older player doesn't know the request
}
internal sealed record Playback(byte State, byte Repeat, bool Shuffle, sbyte Volume, uint Position,
                                uint Duration, string Title, string Artist);

internal sealed class Wire(SslStream stream, CancellationToken stop)
{
    internal const int Chunk = 15872; // 31 FAT sectors, one TLS record with header
    private readonly byte[] tx = new byte[Chunk + 4], rx = new byte[Chunk + 4];
    private int count;
    private byte Status => rx[1];
    private ReadOnlySpan<byte> Body => rx.AsSpan(4,count);

    internal async Task Authenticate(Identity key)
    {
        using var timeout = CancellationTokenSource.CreateLinkedTokenSource(stop);
        timeout.CancelAfter(TimeSpan.FromSeconds(18));
        await stream.AuthenticateAsServerAsync(new SslServerAuthenticationOptions {
            ServerCertificate = key.Certificate, ClientCertificateRequired = false,
            EnabledSslProtocols = SslProtocols.Tls12, AllowRenegotiation = false, AllowTlsResume = false
        }, timeout.Token).ConfigureAwait(false);
        await stream.ReadExactlyAsync(rx.AsMemory(0,36), timeout.Token).ConfigureAwait(false);
        bool valid = rx.AsSpan(0,4).SequenceEqual("DMW1"u8) &&
                     CryptographicOperations.FixedTimeEquals(rx.AsSpan(4,32),key.Token);
        CryptographicOperations.ZeroMemory(rx.AsSpan(0,36));
        if (!valid) throw new AuthenticationException("등록된 SD 카드가 아닙니다.");
        await stream.WriteAsync("LINK"u8.ToArray(), timeout.Token).ConfigureAwait(false);
    }

    private async Task Exchange(Op operation, int n = 0)
    {
        if ((uint)n > Chunk) throw new InvalidDataException();
        tx[0] = (byte)operation;
        tx[1] = 0;
        BinaryPrimitives.WriteUInt16LittleEndian(tx.AsSpan(2), (ushort)n);
        using var timeout = CancellationTokenSource.CreateLinkedTokenSource(stop);
        timeout.CancelAfter(TimeSpan.FromSeconds(25));
        await stream.WriteAsync(tx.AsMemory(0,n+4), timeout.Token).ConfigureAwait(false);
        await stream.ReadExactlyAsync(rx.AsMemory(0,4), timeout.Token).ConfigureAwait(false);
        count = BinaryPrimitives.ReadUInt16LittleEndian(rx.AsSpan(2));
        if (rx[0] != tx[0] || count > Chunk || (Status == 1 && operation is not (Op.List or Op.More)))
            throw new InvalidDataException("잘못된 응답입니다.");
        await stream.ReadExactlyAsync(rx.AsMemory(4,count), timeout.Token).ConfigureAwait(false);
        if (Status >= 2)
            throw new DeviceError(Status switch {
                2 => "DSi에서 요청을 처리할 수 없습니다.",
                3 => "허용되지 않은 이름이나 폴더입니다.",
                4 => "SD 카드를 읽거나 쓸 수 없습니다.",
                5 => "DSi에 같은 이름의 파일이 있습니다. 이름을 변경해 주세요.",
                6 => "파일 내용이 일치하지 않아 저장하지 않았습니다.",
                7 => "DSi에서 전송을 취소했습니다.",
                8 => "SD 카드의 여유 공간이 부족합니다.",
                9 => "재생할 수 있는 곡이 없습니다.",
                _ => "DSi가 전송을 거부했습니다."
            }, Status==7, Status);
    }

    internal async Task<Playback> Info()
    {
        await Exchange(Op.Info);
        if (count < 13) throw new InvalidDataException();
        string[] text = Encoding.UTF8.GetString(Body[12..]).Split('\0');
        if (text.Length != 2) throw new InvalidDataException();
        return new(Body[0], Body[1], Body[2] != 0, unchecked((sbyte)Body[3]),
            BinaryPrimitives.ReadUInt32LittleEndian(Body[4..]), BinaryPrimitives.ReadUInt32LittleEndian(Body[8..]),
            text[0], text[1]);
    }

    internal async Task Control(Transport control)
    {
        tx[4] = (byte)control;
        await Exchange(Op.Control,1);
    }

    internal async Task Control(Absolute control, int value)
    {
        tx[4] = (byte)control;
        BinaryPrimitives.WriteInt32LittleEndian(tx.AsSpan(5), value);
        await Exchange(Op.Control,5);
    }

    internal static bool ThemeName(string id) => id.Length is >0 and <=31 &&
        char.IsAsciiLetterLower(id[0]) && id.All(c=>char.IsAsciiLetterLower(c) || char.IsAsciiDigit(c) || c=='_');

    internal async Task<string> Theme(string id)
    {
        if (id.Length!=0 && !ThemeName(id)) throw new DeviceError("테마 이름을 확인해 주세요.");
        try { await Exchange(Op.Theme,Encoding.ASCII.GetBytes(id,tx.AsSpan(4))); }
        catch (DeviceError) when (id.Length!=0)
        {
            throw new DeviceError("DSi에서 테마를 열지 못했습니다. SD 카드의 테마 설치를 확인해 주세요.");
        }
        if (count>31) throw new InvalidDataException("테마 응답이 너무 깁니다.");
        string actual=Encoding.ASCII.GetString(Body);
        if (id.Length!=0 && actual!=id) throw new DeviceError("DSi에서 테마 적용을 확인하지 못했습니다.");
        return ThemeName(actual)?actual:"";
    }

    internal async Task Track(Op action, string path)
    {
        if (action is not (Op.Play or Op.Enqueue) || !TransferPaths.Valid(path) ||
            !path.Contains('/') || !TransferPaths.Audio(path)) throw new DeviceError("MP3 또는 FLAC 파일을 선택해 주세요.");
        await Exchange(action,TransferPaths.Utf8.GetBytes(path,tx.AsSpan(4)));
    }

    internal async Task<IReadOnlyList<RemoteEntry>> List(string folder)
    {
        if (!TransferPaths.Valid(folder)) throw new DeviceError("폴더 이름을 확인해 주세요.");
        await Exchange(Op.List, TransferPaths.Utf8.GetBytes(folder,tx.AsSpan(4)));
        List<RemoteEntry> entries = [];
        for (int page=0;;page++)
        {
            int pos = 0;
            while (pos < count)
            {
                if (count - pos < 7 || entries.Count >= 50000 || Body[pos] > 1)
                    throw new InvalidDataException("폴더 항목이 너무 많거나 잘못된 응답입니다.");
                bool directory = Body[pos] == 1;
                uint size = BinaryPrimitives.ReadUInt32LittleEndian(Body[(pos+1)..]);
                ushort bytes = BinaryPrimitives.ReadUInt16LittleEndian(Body[(pos+5)..]);
                pos += 7;
                if (bytes > count-pos || bytes > TransferPaths.MaxName) throw new InvalidDataException();
                var name = TransferPaths.Utf8.GetString(Body.Slice(pos, bytes));
                TransferPaths.Join(folder, name);
                entries.Add(new(name, directory, size));
                pos += bytes;
            }
            if (Status != 1) break;
            if (page >= 4096) throw new InvalidDataException("폴더가 너무 큽니다.");
            await Exchange(Op.More);
        }
        return entries.OrderByDescending(x => x.Directory).ThenBy(x => x.Name, StringComparer.OrdinalIgnoreCase).ToArray();
    }

    private async Task Check(bool condition, string reason)
    {
        if (condition) return;
        await Exchange(Op.Cancel);
        throw new DeviceError(reason);
    }

    // Isolate PC-side file errors from transport failures. Keep the session
    // alive only after the card confirms it has closed its partial file.
    internal static T Local<T>(Func<T> io)
    {
        try { return io(); }
        catch (Exception e) when (e is IOException or UnauthorizedAccessException)
        {
            throw new DeviceError("PC 파일 오류 · "+e.Message);
        }
    }

    private async Task FileBlock(Action io)
    {
        try { io(); }
        catch (Exception e) when (e is IOException or UnauthorizedAccessException)
        {
            await Exchange(Op.Cancel);
            throw new DeviceError("PC 파일 오류 · "+e.Message);
        }
    }

    internal async Task Send(string file, string path, Func<bool> cancelled, Action<long,long,long> progress)
    {
        if (!TransferPaths.Valid(path) || path.Split('/').Length != 2)
            throw new DeviceError("잘못된 전송 경로입니다.");
        using var source = Local(() => new FileStream(file,FileMode.Open,FileAccess.Read,FileShare.Read,Chunk,FileOptions.SequentialScan));
        long length = Local(() => source.Length);
        if (length > int.MaxValue) throw new DeviceError("파일당 최대 크기는 2 GiB 미만입니다.");
        BinaryPrimitives.WriteUInt32LittleEndian(tx.AsSpan(4),(uint)length);
        int n = TransferPaths.Utf8.GetBytes(path,tx.AsSpan(8));
        await Exchange(Op.Put,n+4);
        using var sum = IncrementalHash.CreateHash(HashAlgorithmName.SHA256);
        var watch = Stopwatch.StartNew();
        long sent = 0;
        progress(0,length,0);
        while (sent < length)
        {
            await Check(!cancelled(), "보내기를 취소했습니다.");
            int size = (int)Math.Min(length-sent, Chunk);
            await FileBlock(() => source.ReadExactly(tx.AsSpan(4,size)));
            sum.AppendData(tx,4,size);
            await Exchange(Op.Send,size);
            sent += size;
            progress(sent,length,sent*1000/Math.Max(1,watch.ElapsedMilliseconds));
        }
        await Check(!cancelled(), "보내기를 취소했습니다.");
        sum.GetHashAndReset(tx.AsSpan(4,32));
        await Exchange(Op.Finish,32);
    }

    internal async Task Receive(string path, string output, long expected, Func<bool> cancelled,
                                Action<long,long,long> progress)
    {
        if (!TransferPaths.Valid(path) || path.Split('/').Length < 2)
            throw new DeviceError("잘못된 전송 경로입니다.");
        if (File.Exists(output) || Directory.Exists(output))
            throw new DeviceError("저장 폴더에 같은 이름이 있습니다. 다른 폴더를 선택해 주세요.");
        string staging = Path.Combine(Path.GetDirectoryName(output)!, $".dsi-{Guid.NewGuid():N}.part");
        bool created = false;
        try
        {
            using (var dest = Local(() => new FileStream(staging,FileMode.CreateNew,FileAccess.Write,FileShare.None,Chunk)))
            {
                created = true;
                await Exchange(Op.Get, TransferPaths.Utf8.GetBytes(path,tx.AsSpan(4)));
                if (count != 4) throw new InvalidDataException();
                long length = BinaryPrimitives.ReadUInt32LittleEndian(Body);
                await Check(length == expected && length <= int.MaxValue, "파일 크기가 바뀌었습니다. 목록을 새로 고쳐 주세요.");
                using var sum = IncrementalHash.CreateHash(HashAlgorithmName.SHA256);
                var watch = Stopwatch.StartNew();
                long done = 0;
                progress(0,length,0);
                while (done < length)
                {
                    await Check(!cancelled(), "받기를 취소했습니다.");
                    await Exchange(Op.Read);
                    if (count <= 0 || count > length-done) throw new InvalidDataException();
                    sum.AppendData(Body);
                    await FileBlock(() => dest.Write(Body));
                    done += count;
                    progress(done,length,done*1000/Math.Max(1,watch.ElapsedMilliseconds));
                }
                await Check(!cancelled(), "받기를 취소했습니다.");
                await Exchange(Op.Digest);
                if (!CryptographicOperations.FixedTimeEquals(sum.GetHashAndReset(), Body))
                    throw new DeviceError("파일 내용이 일치하지 않아 저장하지 않았습니다.");
                Local(() => { dest.Flush(true); return true; });
            }
            Local(() => { File.Move(staging, output, overwrite:false); return true; });
            created = false;
        }
        finally { if (created) File.Delete(staging); }
    }
}
