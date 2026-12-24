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
    internal const string Drawer = "Drawer";
    internal static readonly string[] Roots = ["music","photo","video","books","documents","inbox",Drawer];
    // Below the drawer: a folder for each month, these, and two lists beside them.
    private static readonly string[] drawerFolders = ["undated","Stickers","Mixtapes","GIF"], drawerLists = ["Todo.txt","Days.txt"];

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

    private static bool Same(string a, string b) => a.Equals(b, StringComparison.OrdinalIgnoreCase);

    // The folder of the drawer with this name. Not the bin: only the console fills that.
    private static string? DrawerFolder(string? name) => name is { Length: 7 } && name[4] == '-' &&
        name.Remove(4,1).All(char.IsAsciiDigit) ? name : drawerFolders.FirstOrDefault(f => name != null && Same(f,name));

    /// <summary>Where the player takes a new file: directly in a root, in the drawer in one of its folders.</summary>
    internal static bool Writable(string path)
    {
        var parts = path.Split('/');
        if (parts.Length < 2 || !Valid(path)) return false;
        if (!Same(parts[0],Drawer)) return parts.Length == 2;
        // Names of an unfinished save on the console
        if (parts[^1].EndsWith(".dsnew",StringComparison.OrdinalIgnoreCase) || parts[^1].EndsWith(".dsold",StringComparison.OrdinalIgnoreCase)) return false;
        return parts.Length == 2 ? drawerLists.Any(f => Same(f,parts[1])) : parts.Length == 3 && DrawerFolder(parts[1]) != null;
    }

    /// <summary>Where a file goes that is kept the same on both sides: also in folders of folders.</summary>
    internal static bool Matched(string path)
    {
        var parts = path.Split('/');
        // The list of a month changes entry by entry, never as a file.
        return parts.Length is >= 2 and <= 8 && Valid(path) && (!Same(parts[0],Drawer) || Writable(path) && !Same(parts[^1],"month.ini"));
    }

    // Beside the media folders only what was heard in a month can be read.
    internal const string Heard = "_dsimusic/heard";
    internal static bool Readable(string path)
    {
        if (!path.StartsWith(Heard+"/",StringComparison.Ordinal)) return path.Contains('/') && Valid(path);
        string name = path[(Heard.Length+1)..];
        return name.Length is 11 or 15 && name[4]=='-' && name[7..11]==".dat" && (name.Length==11 || name[11..] is ".tmp" or ".bak") &&
               name[..7].Remove(4,1).All(char.IsAsciiDigit);
    }

    /// <summary>The place of a local file below a root. Files of a drawer or of its backup keep their folder.</summary>
    internal static string Place(string root, string file)
    {
        string name = Path.GetFileName(file);
        if (root != Drawer) return Join(root,name);
        string? folder = drawerLists.Any(f => Same(f,name)) ? "" : DrawerFolder(Path.GetFileName(Path.GetDirectoryName(file)));
        // Without its folder nobody knows whose list this is.
        if (folder == null && Same(name,"month.ini")) throw new IOException("지원하지 않는 파일 이름이나 경로입니다.");
        folder ??= Path.GetExtension(name).ToLowerInvariant() is ".m3u8" or ".m3u" ? "Mixtapes" : "undated";
        string path = folder == "" ? Join(Drawer,name) : Join(Drawer+"/"+folder,name);
        // The console does not list a note with a longer name.
        if (!Writable(path) || folder != "Mixtapes" && Utf8.GetByteCount(path) > Drawer.Length + 80) throw new IOException("지원하지 않는 파일 이름이나 경로입니다.");
        return path;
    }

    // "Drawer/2026-12/1223-2114.txt" on a card or a PC, also in a backup ("Drawer 2026-12-23 2130").
    private static bool InDrawer(string file)
    {
        string? folder = Path.GetDirectoryName(Path.GetFullPath(file)), above = Path.GetDirectoryName(folder);
        static bool Is(string? path) => Path.GetFileName(path) is { } name && (Same(name,Drawer) ||
            name.StartsWith(Drawer+" 20",StringComparison.OrdinalIgnoreCase));
        return DrawerFolder(Path.GetFileName(folder)) != null ? Is(above) :
            Is(folder) && drawerLists.Any(f => Same(f,Path.GetFileName(file)));
    }

    // This program's own player
    internal static bool Audio(string path) => Path.GetExtension(path).ToLowerInvariant() is ".mp3" or ".flac";

    // The player on the console (player/rust/queue/src/formats.rs)
    private static readonly HashSet<string> formats = new(
        ("mp3 flac mp2 mp1 mpa m2a m1a wav wave aif aiff aifc au snd caf voc ogg oga m4a m4b alac aac adts tta wv " +
         "wma asf mid midi rmi kar rcp r36 g36 g18 mod xm s3m it mtm 669 med stm amf gdm ult uni asy imf okt stx " +
         "far ptm dbm mmd mmd0 mmd1 mmd2 mmd3 nst wow psm mdl umx rtm liq sfx dsm nsf nsfe gbs spc hes ay sap kss " +
         "gym sid psid rsid vgm vgz brstm bcstm bfstm brwav bcwav bfwav dsp strm swav adx vag bwav ast sdat sseq w64 opus ape " +
         "mac mt2 ncsf minincsf 2sf mini2sf gsf minigsf psf minipsf").Split(' '));
    internal static bool Playable(string path) => formats.Contains(Path.GetExtension(path).TrimStart('.').ToLowerInvariant());

    // Automatic placement mirrors the player's reader extensions. It does
    // not imply that a codec or every file in a container can be decoded.
    internal static string Classify(string file) => Playable(file) ? "music" : Path.GetExtension(file).ToLowerInvariant() switch
    {
        ".m3u" or ".m3u8" or ".wpl" or ".asx" or ".pls" or ".lrc" or ".cue" => "music",
        ".jpg" or ".jpeg" or ".jpe" or ".jfif" or ".mpo" or ".png" or ".apng" or ".gif" or ".bmp" or ".webp" or ".tga" or
        ".icb" or ".vda" or ".vst" or ".qoi" or ".wbmp" or ".ico" or ".cur" or ".tif" or ".tiff" or ".pcx" or ".psd" or
        ".dds" or ".ppm" or ".pgm" or ".pbm" or ".pnm" or ".xbm" or ".xpm" or ".sgi" or ".rgb" or ".rgba" or ".bw" or
        ".sun" or ".ras" or ".dib" or ".dng" or ".arw" or ".sr2" or ".cr2" or ".nef" or ".nrw" or ".pef" or ".srw" or
        ".rw2" or ".orf" or ".raf" or ".heic" or ".heif" or ".hif" or ".avif" or ".jp2" or ".j2k" or ".j2c" or ".jpc" or
        ".jpf" or ".jpx" or ".icns" or ".pfm" => "photo",
        ".mp4" or ".mov" or ".m4v" or ".3gp" or ".3g2" or ".f4v" or ".xvid" or ".divx" or ".dpg" or ".mkv" or ".flv" or
        ".mpg" or ".mpeg" or ".m1v" or ".m2v" or ".vob" or ".ts" or ".mts" or ".m2ts" or ".h264" or ".264" or ".avc" or
        ".webm" or ".ivf" or ".y4m" or ".avi" or ".wmv" or ".ogv" or ".asf" or ".mxf" or ".ogg" or ".rm" or ".rmvb" or
        ".dv" or ".h265" or ".hevc" or ".av1" or ".srt" or ".vtt" or ".ass" or ".ssa" or ".smi" => "video",
        ".epub" or ".kepub" or ".fb2" or ".fbz" or ".mobi" or ".prc" or ".azw" or ".azw3" or ".kf8" or ".pdb" or ".tcr" or
        ".cbz" or ".zip" or ".cbt" or ".tar" or ".cbr" or ".rar" or ".cb7" or ".7z" or ".pdf" or ".djvu" or ".dspg" => "books",
        ".txt" or ".text" or ".log" or ".nfo" or ".csv" or ".tsv" or ".ini" or ".json" or ".xml" or ".yaml" or ".yml" or
        ".toml" or ".rst" or ".md" or ".markdown" or ".mdown" or ".docx" or ".odt" or ".fodt" or ".hwp" or ".hwt" or ".hwpx" or ".hml" or
        ".pptx" or ".pptm" or ".ppsx" or ".xlsx" or ".xlsm" or ".htm" or ".html" or ".xhtml" or ".xht" or ".rtf" => "documents",
        _ => "inbox"
    };

    internal static IEnumerable<string> PhotoStems(IEnumerable<string> files) =>
        files.Where(path=>Classify(path)=="photo").Select(path=>Path.ChangeExtension(Path.GetFullPath(path),null)!);

    internal static string Destination(string file, HashSet<string> photos) => InDrawer(file) ? Drawer :
        Path.GetExtension(file).Equals(".dspg",StringComparison.OrdinalIgnoreCase) &&
        photos.Contains(Path.ChangeExtension(Path.GetFullPath(file),null)!) ? "photo" : Classify(file);

}

internal enum Op : byte { Info = 1, List, More, Control, Put, Send, Finish, Get, Read, Digest, Cancel, Play, Enqueue, Theme,
                          // Since 0.62, experiments/wifi/match.twl.c
                          Hello, Folder, Open, Trash, Sum, Resume, Heard, Note,
                          // The song this PC plays, experiments/wifi/song_link.twl.c
                          Song,
                          // Again match.twl.c: which PC sends which folder of the music
                          Book }
/// <summary>What a console that can match its card with the PC says about itself.</summary>
internal sealed record CardHello(byte Version, bool Counts, uint Card, uint Minutes, long Free);
/// <summary>Time: seconds since 1970 as the card's own clock showed them.</summary>
internal sealed record CardEntry(string Name, bool Directory, long Size, uint Time);
/// <summary>The song in the console's player.</summary>
internal sealed record CardSong(uint Ms, uint Seconds, string Path, string Title, string Artist);
internal sealed class DeviceError(string message, bool cancelQueue=false, byte status=0) : Exception(message)
{
    internal bool CancelQueue { get; } = cancelQueue;
    internal bool Invalid => status == 2; // an older player doesn't know the request
    internal byte Status => status;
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
        if (rx[0] != tx[0] || count > Chunk || (Status == 1 && operation is not (Op.List or Op.More or Op.Folder or Op.Open)))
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
            !path.Contains('/') || !TransferPaths.Playable(path)) throw new DeviceError("음악 파일을 선택해 주세요.");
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
        if (!TransferPaths.Writable(path))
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

    // ---- Matching the card with this PC ---------------------------------------

    /// <summary>Null: a player from before 0.62.</summary>
    internal async Task<CardHello?> Hello()
    {
        tx[4] = 1;
        try { await Exchange(Op.Hello,1); }
        catch (DeviceError e) when (e.Invalid) { return null; }
        if (count < 16 || Body[0] == 0) throw new InvalidDataException("잘못된 응답입니다.");
        return new(Body[0], (Body[1] & 1) != 0, BinaryPrimitives.ReadUInt32LittleEndian(Body[4..]),
            BinaryPrimitives.ReadUInt32LittleEndian(Body[8..]), BinaryPrimitives.ReadUInt32LittleEndian(Body[12..])*1024L);
    }

    internal async Task<IReadOnlyList<CardEntry>> Folder(string folder)
    {
        if (folder != TransferPaths.Heard && !TransferPaths.Valid(folder)) throw new DeviceError("폴더 이름을 확인해 주세요.");
        await Exchange(Op.Folder, TransferPaths.Utf8.GetBytes(folder,tx.AsSpan(4)));
        List<CardEntry> entries = [];
        for (int page=0;;page++)
        {
            for (int pos=0; pos<count;)
            {
                if (count-pos < 11 || entries.Count >= 50000 || Body[pos] > 1)
                    throw new InvalidDataException("폴더 항목이 너무 많거나 잘못된 응답입니다.");
                bool directory = Body[pos] == 1;
                uint size = BinaryPrimitives.ReadUInt32LittleEndian(Body[(pos+1)..]), time = BinaryPrimitives.ReadUInt32LittleEndian(Body[(pos+5)..]);
                ushort bytes = BinaryPrimitives.ReadUInt16LittleEndian(Body[(pos+9)..]);
                pos += 11;
                if (bytes > count-pos || bytes > TransferPaths.MaxName) throw new InvalidDataException("잘못된 응답입니다.");
                string name = TransferPaths.Utf8.GetString(Body.Slice(pos,bytes));
                pos += bytes;
                // A name that Windows cannot have is no business of a list from here.
                if (TransferPaths.Name(name)) entries.Add(new(name,directory,size,time));
            }
            if (Status != 1) return entries;
            if (page >= 4096) throw new InvalidDataException("폴더가 너무 큽니다.");
            await Exchange(Op.More);
        }
    }

    /// <summary>Sends a file. What an earlier try left on the card is not sent again.</summary>
    /// <param name="sha">SHA-256 of the whole file.</param>
    /// <returns>The date of the file on the card.</returns>
    internal async Task<uint> SendOn(Stream source, long length, byte[] sha, string path, bool replace, bool keep,
                                     Func<bool> cancelled, Action<long,long,long> progress)
    {
        if (!TransferPaths.Matched(path) || sha.Length != 32) throw new DeviceError("잘못된 전송 경로입니다.");
        if (length > int.MaxValue) throw new DeviceError("파일당 최대 크기는 2 GiB 미만입니다.");
        BinaryPrimitives.WriteUInt32LittleEndian(tx.AsSpan(4),(uint)length);
        tx[8] = (byte)((replace?1:0)|(keep?2:0));
        sha.CopyTo(tx,9);
        await Exchange(Op.Open,37+TransferPaths.Utf8.GetBytes(path,tx.AsSpan(41)));
        uint Four() => count == 4 ? BinaryPrimitives.ReadUInt32LittleEndian(Body) : throw new InvalidDataException("잘못된 응답입니다.");
        while (Status == 1)
        {
            await Check(!cancelled(), "보내기를 취소했습니다.");
            progress(Four(),length,0);
            await Exchange(Op.More);
        }
        long sent = Four(), had = sent;
        if (sent > length) throw new InvalidDataException("잘못된 응답입니다.");
        await FileBlock(() => source.Position = sent);
        var watch = Stopwatch.StartNew();
        progress(sent,length,0);
        while (sent < length)
        {
            await Check(!cancelled(), "보내기를 취소했습니다.");
            int size = (int)Math.Min(length-sent, Chunk);
            await FileBlock(() => source.ReadExactly(tx.AsSpan(4,size)));
            await Exchange(Op.Send,size);
            sent += size;
            progress(sent,length,(sent-had)*1000/Math.Max(1,watch.ElapsedMilliseconds));
        }
        await Check(!cancelled(), "보내기를 취소했습니다.");
        await Exchange(Op.Finish);
        return Four();
    }

    /// <summary>Into _dsimusic/trash on the card, under the same path. A page of the drawer goes to the drawer's own trash, whole.</summary>
    internal async Task Trash(string path)
    {
        if (!TransferPaths.Matched(path)) throw new DeviceError("잘못된 전송 경로입니다.");
        await Exchange(Op.Trash,TransferPaths.Utf8.GetBytes(path,tx.AsSpan(4)));
    }

    /// <summary>Size and SHA-256 over the size and the first, middle and last 64 KiB.</summary>
    internal async Task<(long Size, byte[] Sum)> Sum(string path)
    {
        if (!TransferPaths.Readable(path)) throw new DeviceError("잘못된 전송 경로입니다.");
        await Exchange(Op.Sum,TransferPaths.Utf8.GetBytes(path,tx.AsSpan(4)));
        if (count != 36) throw new InvalidDataException("잘못된 응답입니다.");
        return (BinaryPrimitives.ReadUInt32LittleEndian(Body), Body[4..].ToArray());
    }

    /// <summary>Null: nothing in the player.</summary>
    internal async Task<CardSong?> Resume()
    {
        try { await Exchange(Op.Resume); }
        catch (DeviceError e) when (e.Status == 9) { return null; }
        string[] text = count < 8 ? [] : Encoding.UTF8.GetString(Body[8..]).Split('\0');
        if (text.Length != 3) throw new InvalidDataException("잘못된 응답입니다.");
        return new(BinaryPrimitives.ReadUInt32LittleEndian(Body), BinaryPrimitives.ReadUInt32LittleEndian(Body[4..]), text[0], text[1], text[2]);
    }

    private async Task Record(Op op, byte[] data)
    {
        if (data.Length is 0 or > Chunk) throw new InvalidDataException();
        data.CopyTo(tx,4);
        await Exchange(op,data.Length);
    }
    internal Task Leave(byte[] resume) => Record(Op.Resume,resume);
    internal Task Heard(byte[] rows) => Record(Op.Heard,rows);
    /// <summary>One or several entries of the same month.</summary>
    internal Task Note(byte[] entries) => Record(Op.Note,entries);
    /// <summary>_dsimusic/sync.dat, empty if there is none.</summary>
    internal async Task<byte[]> Book() { await Exchange(Op.Book); return Body.ToArray(); }
    internal Task Book(byte[] text) => Record(Op.Book,text);

    /// <summary>Messages of 63 bytes about the song of this PC, answered with messages of 15. None only asks.</summary>
    internal async Task<byte[]> Song(ReadOnlyMemory<byte> reports)
    {
        if (reports.Length > Chunk || reports.Length % 63 != 0) throw new InvalidDataException();
        reports.CopyTo(tx.AsMemory(4));
        await Exchange(Op.Song,reports.Length);
        if (count % 15 != 0) throw new InvalidDataException("잘못된 응답입니다.");
        return Body.ToArray();
    }

    /// <summary>A file of the card. Null: longer than `most`.</summary>
    internal async Task<bool> Fetch(string path, Stream output, long most, Func<bool> cancelled, Action<long,long,long> progress)
    {
        if (!TransferPaths.Readable(path)) throw new DeviceError("잘못된 전송 경로입니다.");
        await Exchange(Op.Get, TransferPaths.Utf8.GetBytes(path,tx.AsSpan(4)));
        if (count != 4) throw new InvalidDataException("잘못된 응답입니다.");
        long length = BinaryPrimitives.ReadUInt32LittleEndian(Body), done = 0;
        if (length > most) { await Exchange(Op.Cancel); return false; }
        using var sum = IncrementalHash.CreateHash(HashAlgorithmName.SHA256);
        var watch = Stopwatch.StartNew();
        progress(0,length,0);
        while (done < length)
        {
            await Check(!cancelled(), "받기를 취소했습니다.");
            await Exchange(Op.Read);
            if (count <= 0 || count > length-done) throw new InvalidDataException("잘못된 응답입니다.");
            sum.AppendData(Body);
            await FileBlock(() => output.Write(Body));
            done += count;
            progress(done,length,done*1000/Math.Max(1,watch.ElapsedMilliseconds));
        }
        await Exchange(Op.Digest);
        if (!CryptographicOperations.FixedTimeEquals(sum.GetHashAndReset(), Body))
            throw new DeviceError("파일 내용이 일치하지 않아 저장하지 않았습니다.");
        return true;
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
