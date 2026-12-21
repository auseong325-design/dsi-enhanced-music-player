using System.Buffers.Binary;
using System.Text;

namespace DsiMusic.Desktop;

// Keep only a bounded file range for the worker. Do not decode artwork on the UI thread.
internal static class FileTags
{
    public readonly record struct Picture(long Offset, int Size, bool Flac);
    public static Picture? Read(string path, ref string title, ref string artist, ref string album)
    {
        Picture? art = null;
        try
        {
            using var input = File.Open(path, FileMode.Open, FileAccess.Read, FileShare.Read);
            if (input.Length < 10) return null;
            Span<byte> header = stackalloc byte[10];
            input.ReadExactly(header);
            var tags = new Dictionary<string, string>(StringComparer.OrdinalIgnoreCase);
            if (header[..3].SequenceEqual("ID3"u8) && header[3] is 3 or 4 && (header[5] & 0xc0) == 0)
            {
                long end = Math.Min(input.Length, 10 + Sync(header[6..]));
                bool v4 = header[3] == 4;
                for (int i = 0; i < 128 && input.Position + 10 <= end; i++)
                {
                    input.ReadExactly(header);
                    int size = v4 ? Sync(header[4..8]) : BinaryPrimitives.ReadInt32BigEndian(header[4..]);
                    if (size <= 0 || size > end - input.Position) break;
                    string key = Encoding.ASCII.GetString(header[..4]) switch
                    { "TIT2" => "TITLE", "TPE1" => "ARTIST", "TALB" => "ALBUM", _ => "" };
                    if (header[..4].SequenceEqual("APIC"u8) && header[9] == 0 && size <= AlbumCover.Limit)
                        art ??= new Picture(input.Position, size, false);
                    if (key == "" || size > 4096 || header[9] != 0) { input.Position += size; continue; }
                    byte[] text = new byte[size]; input.ReadExactly(text);
                    var codec = text[0] switch
                    {
                        1 => text.Length > 2 && text[1] == 0xfe ? Encoding.BigEndianUnicode : Encoding.Unicode,
                        2 => Encoding.BigEndianUnicode,
                        3 => Encoding.UTF8,
                        _ => Encoding.Latin1
                    };
                    tags[key] = codec.GetString(text, 1, size - 1);
                }
            }
            else if (header[..4].SequenceEqual("fLaC"u8))
            {
                input.Position = 4;
                bool haveComments = false;
                for (int i = 0; i < 128 && input.Position + 4 <= input.Length; i++)
                {
                    input.ReadExactly(header[..4]);
                    int size = (header[1] << 16) | (header[2] << 8) | header[3];
                    if (input.Position + size > input.Length) break;
                    long next = input.Position + size;
                    int type = header[0] & 127;
                    if (type == 6 && size > 0 && size <= AlbumCover.Limit)
                        art ??= new Picture(input.Position, size, true);
                    if (type == 4 && !haveComments && size <= 128 * 1024)
                    {
                        haveComments = true;
                        byte[] comment = new byte[size]; input.ReadExactly(comment);
                        ReadOnlySpan<byte> data = comment;
                        if (!Chunk(ref data, out _) || data.Length < 4) break;
                        int count = BinaryPrimitives.ReadInt32LittleEndian(data);
                        data = data[4..];
                        for (int j = 0; j < Math.Min(count, 256) && Chunk(ref data, out var pair); j++)
                        {
                            if (pair.Length > 4096) continue;
                            int split = pair.IndexOf((byte)'=');
                            if (split > 0) tags.TryAdd(Encoding.UTF8.GetString(pair[..split]), Encoding.UTF8.GetString(pair[(split + 1)..]));
                        }
                    }
                    if ((header[0] & 128) != 0 || (haveComments && art != null)) break;
                    input.Position = next;
                }
            }
            string Get(string key, string fallback)
            {
                string name = tags.GetValueOrDefault(key, "").Trim('\0', '\ufeff', ' ', '\r', '\n');
                if (name.Length == 0) return fallback;
                return name.Replace('\0', ' ').Replace('\r', ' ').Replace('\n', ' ');
            }
            title = Get("TITLE", title); artist = Get("ARTIST", artist); album = Get("ALBUM", album);
        }
        catch (Exception e) when (e is IOException or UnauthorizedAccessException) { }
        return art;
    }
    private static int Sync(ReadOnlySpan<byte> raw) => ((raw[0] & 127) << 21) | ((raw[1] & 127) << 14) | ((raw[2] & 127) << 7) | (raw[3] & 127);
    private static bool Chunk(ref ReadOnlySpan<byte> data, out ReadOnlySpan<byte> item)
    {
        item = default;
        if (data.Length < 4) return false;
        int size = BinaryPrimitives.ReadInt32LittleEndian(data);
        if (size < 0 || size > data.Length - 4) return false;
        item = data.Slice(4, size);
        data = data[(4 + size)..];
        return true;
    }
}
