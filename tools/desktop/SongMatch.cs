using System.Text;
using System.Text.RegularExpressions;

namespace DsiMusic.Desktop;

// Is this the same song? Titles from video sites and shops carry additions,
// files carry other ones. Only for finding things: what is shown stays as the
// player says it.
internal static partial class SongMatch
{
    /// <summary>Spellings of a title and of an artist, without spaces and signs.</summary>
    internal sealed record Names(HashSet<string> Titles, HashSet<string> Artists);

    // Additions that say nothing about the recording.
    [GeneratedRegex(@"^\s*(feat|ft|featuring|with|prod|w/)\b|\b(official|offical|video|audio|lyrics?|m/?v|visuali[sz]er|remaster(ed)?|hd|hq|uhd|4k|1080p|60fps|explicit|eng\s*sub|album version|single version|original mix|stereo|mono)\b|^\s*clean\s*$|뮤직\s*비디오|뮤비|공식|가사|음원|자막|고음질|피처링|歌詞|公式",
        RegexOptions.IgnoreCase | RegexOptions.CultureInvariant)]
    private static partial Regex Addition();
    // Another recording. Its words may be the same, but not at the same time.
    [GeneratedRegex(@"\b(live|remix|rmx|acoustic|unplugged|inst(rumental)?|karaoke|cover(ed)?|demo|sped\s*up|slowed|nightcore|reverb|8d|edit|session|orchestral|piano|a\s*cappella|taylor's version|japanese|english|chinese)\b|\bver(sion)?\b|\bmix\b|라이브|리믹스|커버|반주|노래방|어쿠스틱|연주|직캠|콘서트",
        RegexOptions.IgnoreCase | RegexOptions.CultureInvariant)]
    private static partial Regex Other();
    [GeneratedRegex(@"\s*[\(\[\{（［【〔「『<]([^\(\)\[\]\{\}（）［］【】〔〕「」『』<>]{0,120})[\)\]\}）］】〕」』>]\s*")]
    private static partial Regex Bracket();
    [GeneratedRegex(@"\s*(\s[-–—|/_·]\s*|\s)(\d{4}\s+)?(official\s+(music\s+|lyrics?\s+)?(video|audio|m/?v)|(official\s+)?m/?v|lyrics?\s+video|(digital\s+)?remaster(ed)?(\s+version)?)(\s+\d{4})?\s*$",
        RegexOptions.IgnoreCase | RegexOptions.CultureInvariant)]
    private static partial Regex Tail();
    [GeneratedRegex(@"\s+(feat|ft|featuring)\b\.?\s.*$", RegexOptions.IgnoreCase | RegexOptions.CultureInvariant)]
    private static partial Regex Guests();
    [GeneratedRegex(@"\s+[-–—_|]+\s+|\s*[|｜]\s*|\s+//\s+")]
    private static partial Regex Between();
    [GeneratedRegex(@"['‘’""“”「『]([^'‘’""“”「」『』]{1,100})['‘’""“”」』]")]
    private static partial Regex Quoted();
    [GeneratedRegex(@"\s*(,|;|&|、|·|\s/\s|\sx\s|\sand\s|\swith\s|\sfeat\.?\s|\sft\.?\s|\sfeaturing\s|\+)\s*", RegexOptions.IgnoreCase | RegexOptions.CultureInvariant)]
    private static partial Regex Several();
    [GeneratedRegex(@"\s*-\s*topic\s*$|\s*vevo\s*$|\s+official(\s+(channel|artist channel))?\s*$|\s*공식(\s*채널)?\s*$", RegexOptions.IgnoreCase | RegexOptions.CultureInvariant)]
    private static partial Regex Channel();

    internal static string Key(string text)
    {
        var key = new StringBuilder();
        foreach (var rune in Limit(text).Normalize(NormalizationForm.FormKC).EnumerateRunes())
            if (Rune.IsLetterOrDigit(rune)) key.Append(Rune.ToLowerInvariant(rune).ToString());
        // A title of signs only ("***") is still a title.
        return key.Length > 0 ? key.ToString() : Limit(text).Trim();
    }

    /// <summary>The title without additions such as "(Official Video)" or "- Remastered 2011".</summary>
    internal static string Clean(string title)
    {
        string text = Limit(title);
        text = Bracket().Replace(text, m => Addition().IsMatch(m.Groups[1].Value) && !Other().IsMatch(m.Groups[1].Value) ? " " : m.Value);
        for (int i = 0; i < 4 && Tail().Match(text) is { Success: true, Index: > 0 } m; i++) text = text[..m.Index];
        text = Guests().Replace(text, "").Trim(' ', '-', '–', '—', '|', '_');
        return text.Length > 0 ? text : Limit(title).Trim();
    }
    // Titles of videos can be whole sentences. Nothing longer is a song.
    private static string Limit(string text)
    {
        var whole = new StringBuilder();
        foreach (var rune in text.EnumerateRunes())
        {
            if (whole.Length >= 300) break;
            if (rune.Value != 0xfffd) whole.Append(rune.Value == 0xa0 ? " " : rune.ToString());
        }
        return whole.ToString();
    }

    internal static string Person(string artist)
    {
        string text = Limit(artist);
        for (int i = 0; i < 3 && Channel().Match(text) is { Success: true, Index: > 0 } m; i++) text = text[..m.Index];
        return text.Trim();
    }

    private static void Title(HashSet<string> keys, string text)
    {
        text = Clean(text);
        if (text.Length == 0) return;
        keys.Add(Key(text));
        // "Palette (팔레트)": one name in two languages, or a subtitle.
        foreach (Match m in Bracket().Matches(text))
        {
            string inside = m.Groups[1].Value;
            if (Other().IsMatch(inside)) continue;
            string outside = (text[..m.Index] + " " + text[(m.Index + m.Length)..]).Trim();
            if (outside.Length > 0) keys.Add(Key(outside));
            if (inside.Trim().Length > 1 && Foreign(inside) != Foreign(outside)) keys.Add(Key(inside));
        }
    }
    private static bool Foreign(string text) => text.Any(c => c > 0x2e80);

    private static void Artist(HashSet<string> keys, string text)
    {
        text = Person(text);
        foreach (string part in Several().Split(text).Where(p => p.Length > 1).Append(text))
        {
            if (Key(part) is { Length: > 0 } key) keys.Add(key);
            foreach (Match m in Bracket().Matches(part))
            {
                string outside = part[..m.Index] + " " + part[(m.Index + m.Length)..];
                if (Key(outside) is { Length: > 0 } a) keys.Add(a);
                if (Key(m.Groups[1].Value) is { Length: > 1 } b) keys.Add(b);
            }
        }
        keys.Remove("");
    }

    internal static Names Of(string title, string artist)
    {
        var titles = new HashSet<string>();
        var artists = new HashSet<string>();
        Title(titles, title);
        if (artist.Trim().Length > 0) Artist(artists, artist);
        // "Artist - Title", with "[MV]" in front or not. The artist may also be a channel.
        string text = Clean(title);
        var cut = Between().Match(text);
        if (cut is { Success: true, Index: > 0 } && cut.Index + cut.Length < text.Length)
        {
            string a = text[..cut.Index], b = text[(cut.Index + cut.Length)..];
            Artist(artists, a);
            Title(titles, b);
            // "Title - Artist" is as common, but only with a name that the player says too.
            var second = new HashSet<string>();
            Artist(second, b);
            var known = new HashSet<string>();
            Artist(known, artist);
            if (second.Overlaps(known)) Title(titles, a);
        }
        else if (Quoted().Match(text) is { Success: true, Index: > 0 } q)
        {
            Artist(artists, text[..q.Index]);
            Title(titles, q.Groups[1].Value);
        }
        titles.Remove("");
        return new(titles, artists);
    }

    internal const uint Near = 3000;
    /// <summary>0: not the same. Higher is surer. Lengths in milliseconds, 0 = not known.</summary>
    internal static int Rank(Names song, uint length, Names other, uint otherLength)
    {
        if (!song.Titles.Overlaps(other.Titles)) return 0;
        bool timed = length != 0 && otherLength != 0;
        if (timed && Math.Abs((long)length - otherLength) > Near) return 0;
        if (song.Artists.Overlaps(other.Artists)) return timed ? 3 : 2;
        // A title alone is too little, and so is one whose artist is another one.
        return timed && (song.Artists.Count == 0 || other.Artists.Count == 0) ? 1 : 0;
    }
}
