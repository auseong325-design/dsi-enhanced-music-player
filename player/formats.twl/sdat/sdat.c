// .sdat, .sseq, .ncsf, .minincsf, .2sf and .mini2sf on top of the DS sound
// driver. A .2sf holds the program of a DS card: the archive in it is found and
// played directly, nothing of the program runs.
#include "nds.h"
#include <dirent.h>
#include <stdlib.h>
#include <string.h>
#include <strings.h>
#include "formats.h"
#include "stream.h"
#include "synth.h"
#include "tags.h"

enum {
    SECOND = 192,           // Updates, nearly
    LIMIT = 15 * 60 * SECOND,
    WORK = 4000000,         // Commands to look at for the length
    TAIL = 10 * SECOND,     // Longest release after the last note
    BEFORE = 4,             // Updates to render ahead of a seek target
    PATH = 512,
    LIBS = 10,
    TAGS = 16384,
#ifdef MUSIC_NTR
    MEMORY = 1000 << 10, SNAPS = 8, SPACING = 32 * SECOND,
#else
    MEMORY = 3500 << 10, SNAPS = 24, SPACING = 16 * SECOND,
#endif
};

typedef struct {
    nds_source_t src;
    nds_archive_t archive;
    nds_song_t song;
    nds_player_t player;
    nds_mixer_t mixer;
    synth_clock_t clock;
    unsigned part;          // Next block of the update
    int16_t block[2 * NDS_BLOCK];
    int have, used;         // Frames in block
    nds_state_t *snap;
    unsigned snaps;
    uint32_t every, taken;  // Distance in updates, and bits of those stored
    uint32_t length_ms, fade_ms;    // From tags, or UINT32_MAX
    int sequence;           // From the file, or -1
    char lib[LIBS][128];
    unsigned libs;
} sdat_t;

static bool fail(decoder_t *d, const char *why)
{
    if (!d->error[0]) snprintf(d->error, sizeof(d->error), "%s", why);
    return false;
}

// --- Neighbours ----------------------------------------------------------------

// name: a file in the folder of the song. NULL: the song with another ending.
static FILE *neighbour(decoder_t *d, const char *name, const char *ending, uint32_t *size)
{
    if (!d->path) return NULL;
    size_t n = format_split(d->path, NULL), folder = n, dot = n;
    while (folder && d->path[folder - 1] != '/' && d->path[folder - 1] != ':') folder--;
    for (size_t i = folder; i < n; i++) if (d->path[i] == '.') dot = i;
    char *path = malloc(PATH);
    if (!path) return NULL;
    if (name) snprintf(path, PATH, "%.*s%s", (int)folder, d->path, name);
    else snprintf(path, PATH, "%.*s%s", (int)dot, d->path, ending);
    FILE *f = fopen(path, "rb");
    free(path);
    if (!f) return NULL;
    long end = fseek(f, 0, SEEK_END) ? 0 : ftell(f);
    if (end <= 0) { fclose(f); return NULL; }
    *size = end;
    return f;
}

// --- PSF files -----------------------------------------------------------------

static uint32_t milliseconds(const char *t)
{
    uint64_t whole = 0, part = 0, unit = 1000;
    uint32_t minutes = 0;
    while (*t == ' ') t++;
    if (*t < '0' || *t > '9') return UINT32_MAX;
    for (; *t; t++)
    {
        if (*t == ':') minutes = (minutes + whole) * 60, whole = 0;
        else if (*t == '.' || *t == ',')
        {
            for (t++; *t >= '0' && *t <= '9' && unit > 1; t++) part += (*t - '0') * (unit /= 10);
            break;
        }
        else if (*t >= '0' && *t <= '9' && whole < 100000) whole = whole * 10 + *t - '0';
        else break;
    }
    uint64_t v = ((uint64_t)minutes + whole) * 1000 + part;
    return v > 6 * 3600 * 1000 ? 6 * 3600 * 1000 : v;
}

static int32_t volume(const char *t)
{
    // Q12
    uint32_t v = 0, unit = 4096;
    for (; *t >= '0' && *t <= '9' && v < 100; t++) v = v * 10 + *t - '0';
    v *= 4096;
    if (*t == '.') for (t++; *t >= '0' && *t <= '9' && unit; t++) unit /= 10, v += (*t - '0') * unit;
    return v < 1 ? 4096 : v > 8191 ? 8191 : v;
}

// Tags at the end. info is NULL for libraries, whose names alone count.
static void psf_tags(sdat_t *z, nds_source_t *s, uint32_t at, track_info_t *info)
{
    if (at >= s->size || s->size - at < 6) return;
    uint32_t n = s->size - at;
    if (n > TAGS) n = TAGS;
    char *text = malloc(n + 1);
    if (!text) return;
    n = nds_read_raw(s, at, text, n);
    text[n] = 0;
    if (n > 5 && !memcmp(text, "[TAG]", 5))
    {
        for (uint32_t i = 0; i < n; i++) if (!text[i]) text[i] = '\n';
        static const char *const keys[][2] = {{"title", "TITLE"}, {"artist", "ARTIST"}, {"game", "ALBUM"}, {"genre", "GENRE"},
            {"track", "TRACKNUMBER"}, {"replaygain_track_gain", "REPLAYGAIN_TRACK_GAIN"}, {"replaygain_track_peak", "REPLAYGAIN_TRACK_PEAK"},
            {"replaygain_album_gain", "REPLAYGAIN_ALBUM_GAIN"}, {"replaygain_album_peak", "REPLAYGAIN_ALBUM_PEAK"}};
        int coding = strstr(text, "utf8=") ? TEXT_UTF8 : TEXT_SJIS;
        for (char *line = text + 5, *next; line < text + n; line = next)
        {
            next = line + strcspn(line, "\n");
            char *stop = next, *value = memchr(line, '=', next - line);
            next++;
            if (!value) continue;
            char *key_end = value++;
            while (key_end > line && (uint8_t)key_end[-1] <= ' ') key_end--;
            while (line < key_end && (uint8_t)*line <= ' ') line++;
            while (value < stop && (uint8_t)*value <= ' ') value++;
            while (stop > value && (uint8_t)stop[-1] <= ' ') stop--;
            *key_end = 0;
            *stop = 0;
            if (!strncasecmp(line, "_lib", 4) && z->libs < LIBS && stop - value < (long)sizeof(z->lib[0]) && *value)
            {
                char *lib = strcpy(z->lib[z->libs++], value);
                for (; *lib; lib++) if (*lib == '\\') *lib = '/';
            }
            if (!info) continue;
            if (!strcasecmp(line, "length")) z->length_ms = milliseconds(value);
            else if (!strcasecmp(line, "fade")) z->fade_ms = milliseconds(value);
            else if (!strcasecmp(line, "volume")) z->mixer.volume = volume(value);
            else for (unsigned i = 0; i < sizeof(keys) / sizeof(keys[0]); i++)
                if (!strcasecmp(line, keys[i][0])) format_tag(info, keys[i][1], coding, value, stop - value);
        }
    }
    free(text);
}

// Looks for an archive in the program of a 2SF, at s->origin on success.
static bool find_archive(sdat_t *z, nds_source_t *s)
{
    uint8_t p[512];
    if (nds_read(s, 0, p, 8) != 8) return false;
    uint32_t at = 8 + (-le32(p) & 3), n;
    int tries = 16;
    while ((n = nds_read(s, at, p, sizeof(p))) >= 16)
    {
        for (uint32_t i = 0; i + 16 <= n; i += 4)
        {
            if (memcmp(p + i, "SDAT\xff\xfe", 6) || le16(p + i + 12) != 0x40) continue;
            if (!tries--) return false;
            s->origin = at + i;
            if (nds_archive_open(&z->archive, s))
            {
                unsigned count = nds_archive_count(&z->archive, NDS_SEQ), songs = 0, only = 0;
                for (unsigned k = 0; k < count; k++) if (nds_archive_entry(&z->archive, NDS_SEQ, k, 10)) songs++, only = k;
                if (z->sequence < 0 && songs == 1) z->sequence = only;
                if (z->sequence >= 0 && nds_archive_entry(&z->archive, NDS_SEQ, z->sequence, 10)) return true;
                nds_archive_close(&z->archive);
            }
            s->origin = 0;
        }
        at += n < sizeof(p) ? n : n - 12;
    }
    return false;
}

// Finds the archive in the song or its libraries, and the number of the sequence.
static bool open_psf(decoder_t *d, sdat_t *z, track_info_t *info, unsigned version)
{
    z->src = (nds_source_t){.d = d, .size = d->file_size};
    for (unsigned next = 0;; next++)
    {
        nds_source_t *s = &z->src;
        uint8_t h[16];
        if (nds_read_raw(s, 0, h, 16) != 16 || memcmp(h, "PSF", 3) || h[3] != version)
            return fail(d, next ? "Damaged library" : "Damaged header");
        uint32_t reserved = le32(h + 4), packed = le32(h + 8);
        if (reserved > s->size - 16 || packed > s->size - 16 - reserved)
        {
            // Cut short. What is there may do.
            if (reserved > s->size - 16) return fail(d, "Damaged header");
            packed = s->size - 16 - reserved;
        }
        psf_tags(z, s, 16 + reserved + packed, next ? NULL : info);
        if (version == 0x25 && !next && reserved >= 4 && nds_read_raw(s, 16, h, 4) == 4) z->sequence = le32(h) & 0xffff;
        // The library scan wants the tags of the song alone, unless it needs its songs counted.
        if (d->probing && (version == 0x24 || z->sequence >= 0)) return true;
        if (packed)
        {
            s->base = 16 + reserved;
            s->size = packed;
            if (!nds_unpack_open(s, packed)) return fail(d, "Out of memory");
            if (version == 0x25)
            {
                if (nds_archive_open(&z->archive, s)) return true;
                return fail(d, "Damaged sound archive");
            }
            uint8_t patch[12];
            uint32_t n = nds_read(s, 0, patch, 12), size = n >= 8 ? le32(patch + 4) : 0;
            if (!next && size >= 1 && size <= 4 && n >= 8 + size)
                z->sequence = size == 1 ? patch[8] : (int)le16(patch + 8);
            else if (find_archive(z, s)) return true;
        }
        nds_source_close(s);
        if (next >= z->libs) break;
        s->file = neighbour(d, z->lib[next], NULL, &s->size);
        if (!s->file)
        {
            snprintf(d->error, sizeof(d->error), "Missing file %.40s", z->lib[next]);
            return false;
        }
    }
    return fail(d, version == 0x24 ? "No known sound driver in this 2SF" : "No sound archive");
}

// --- Loose sequences ---------------------------------------------------------------

static bool ends_with(const char *name, const char *end)
{
    size_t n = strlen(name), m = strlen(end);
    return n > m && !strcasecmp(name + n - m, end);
}

// Finds the sequence in an archive: by its name, else by its contents.
static bool find_sequence(decoder_t *d, sdat_t *z, FILE *file, uint32_t size, const uint8_t *seq, uint32_t seq_size)
{
    z->src = (nds_source_t){.file = file, .size = size};
    if (nds_archive_open(&z->archive, &z->src))
    {
        size_t n = format_split(d->path, NULL), folder = n, dot = n;
        while (folder && d->path[folder - 1] != '/' && d->path[folder - 1] != ':') folder--;
        for (size_t i = folder; i < n; i++) if (d->path[i] == '.') dot = i;
        unsigned count = nds_archive_count(&z->archive, NDS_SEQ);
        const uint32_t tail = seq_size < 96 ? seq_size : 96;
        for (int by_name = 1; by_name >= 0; by_name--)
            for (unsigned i = 0; i < count && decoder_continue(); i++)
            {
                const uint8_t *e = nds_archive_entry(&z->archive, NDS_SEQ, i, 10);
                char name[96];
                uint32_t at, have;
                if (!e) continue;
                bool same = by_name ? nds_archive_name(&z->archive, NDS_SEQ, i, name, sizeof(name)) && strlen(name) == dot - folder &&
                                      !strncasecmp(name, d->path + folder, dot - folder)
                                    : nds_archive_file(&z->archive, le16(e), &at, &have) && have == seq_size &&
                                      nds_read(&z->src, at + have - tail, name, tail) == tail && !memcmp(name, seq + have - tail, tail);
                if (same) { z->sequence = i; return true; }
            }
    }
    nds_archive_close(&z->archive);
    nds_source_close(&z->src);
    return false;
}

static bool open_sequence(decoder_t *d, sdat_t *z)
{
    nds_source_t self = {.d = d, .size = d->file_size};
    uint32_t size = d->file_size, n;
    if (size > 1 << 20) return fail(d, "Damaged sequence");
    uint8_t *file = nds_read_all(&self, 0, size);
    if (!file) return fail(d, "Out of memory");
    if (!nds_set_sequence(&z->song, file, size)) return fail(d, "Damaged sequence");
    if (d->probing) return true;
    z->song.volume = 127;
    z->song.priority = 64;
    FILE *f = neighbour(d, NULL, ".sbnk", &n);
    if (f)
    {
        nds_source_t from = {.file = f, .size = n};
        uint8_t *bank = n <= 1 << 20 ? nds_read_all(&from, 0, n) : NULL;
        nds_source_close(&from);
        if (!bank || !nds_set_bank(&z->song, bank, n)) return fail(d, "Damaged bank");
        z->src.file = neighbour(d, NULL, ".swar", &z->src.size);
        nds_waves_t *w = &z->song.waves[0];
        w->size = z->src.size;
        w->count = w->size > 0x3c ? (w->size - 0x3c) / 4 : 0;
        if (w->count > 16384) w->count = 16384;
        w->used = calloc(1, w->count / 8 + 1);
        return w->used || fail(d, "Out of memory");
    }
    // An archive with the same name, or any archive here that has this sequence.
    f = neighbour(d, NULL, ".sdat", &n);
    bool found = f && find_sequence(d, z, f, n, file, size);
    char *folder = found ? NULL : malloc(PATH);
    if (folder)
    {
        size_t k = format_split(d->path, NULL);
        while (k && d->path[k - 1] != '/' && d->path[k - 1] != ':') k--;
        snprintf(folder, PATH, "%.*s", (int)(k ? k : 1), k ? d->path : ".");
        DIR *dir = opendir(folder);
        struct dirent *e;
        for (int tries = 4; dir && !found && tries && decoder_continue() && (e = readdir(dir));)
        {
            if (!ends_with(e->d_name, ".sdat")) continue;
            tries--;
            f = neighbour(d, e->d_name, NULL, &n);
            found = f && find_sequence(d, z, f, n, file, size);
        }
        if (dir) closedir(dir);
        free(folder);
    }
    if (found) nds_unload(&z->song);        // It is in the archive, with its bank
    return true;
}

// --- Length ----------------------------------------------------------------------

static void store(sdat_t *z)
{
    uint32_t tick = z->player.s.tick, i = z->every ? tick / z->every : 0;
    if (i >= z->snaps || tick != i * z->every || z->taken >> i & 1) return;
    z->snap[i] = z->player.s;
    z->taken |= 1u << i;
}

static int frames_of(uint32_t tick) { return (int)(nds_tick_frame(tick + 1) - nds_tick_frame(tick)); }

static void silent(sdat_t *z)
{
    store(z);
    nds_update(&z->player);
    nds_skip(&z->player, frames_of(z->player.s.tick - 1));
}

static bool prepare(decoder_t *d, sdat_t *z)
{
    nds_player_t *p = &z->player;
    nds_loops_t *loops = calloc(NDS_TRACKS, sizeof(nds_loops_t));
    if (!loops) return fail(d, "Out of memory");
    // First the commands alone: which waves they use, and where they loop.
    p->loops = loops;
    p->dry = true;
    nds_start(p, &z->song);
    bool looped = false, playing = true, go_on = true;
    while (playing && !looped && go_on && p->s.tick < LIMIT && p->work < WORK)
    {
        nds_update(p);
        playing = nds_playing(p);
        looped = playing && nds_looped(p, SYNTH_LOOPS);
        if (p->s.tick % 128 == 0) go_on = decoder_continue();
    }
    uint32_t ticks = looped ? p->s.tick - 1 : playing ? SYNTH_SECONDS * SECOND : p->s.tick;
    nds_load_waves(&z->song, &z->src, MEMORY);
    z->every = ticks / SNAPS + 1 > SPACING ? ticks / SNAPS + 1 : SPACING;
    z->snaps = ticks / z->every + 1;
    z->snap = malloc(z->snaps * sizeof(nds_state_t));
    if (!z->snap) { free(loops); return fail(d, "Out of memory"); }
    p->dry = false;
    bool full = !playing || p->waits;
    uint32_t end = ticks;
    bool natural = false;
    if (full)
    {
        // The notes decide when it is over.
        memset(loops, 0, NDS_TRACKS * sizeof(nds_loops_t));
        nds_start(p, &z->song);
        uint32_t last = 0;
        for (looped = false, playing = true; go_on && p->s.tick < LIMIT && p->work < WORK;)
        {
            silent(z);
            if (p->s.tick % 64 == 0) go_on = decoder_continue();
            if (playing && !(playing = nds_playing(p))) last = p->s.tick;
            if (playing && (looped = nds_looped(p, SYNTH_LOOPS))) break;
            if (!playing && (!nds_sounding(p) || p->s.tick - last > TAIL)) break;
        }
        natural = !playing && !nds_sounding(p);
        end = looped ? p->s.tick - 1 : playing ? SYNTH_SECONDS * SECOND : natural ? p->s.tick : last;
    }
    p->loops = NULL;
    free(loops);
    nds_start(p, &z->song);
    if (z->length_ms != UINT32_MAX && z->length_ms)
        synth_length(&z->clock, (uint64_t)z->length_ms * SYNTH_RATE / 1000,
                     z->fade_ms == UINT32_MAX ? 0 : (uint64_t)z->fade_ms * SYNTH_RATE / 1000);
    else synth_length(&z->clock, nds_tick_frame(end ? end : 1), natural ? 0 : SYNTH_FADE * SYNTH_RATE);
    return true;
}

// --- Decoder -----------------------------------------------------------------------

static void close_sdat(decoder_t *d)
{
    sdat_t *z = d->priv;
    d->priv = NULL;
    if (!z) return;
    nds_archive_close(&z->archive);
    nds_unload(&z->song);
    nds_source_close(&z->src);
    free(z->snap);
    free(z);
}

static bool open_sdat(decoder_t *d, track_info_t *info)
{
    sdat_t *z = d->priv = calloc(1, sizeof(sdat_t));
    if (!z) return fail(d, "Out of memory");
    nds_mixer_init(&z->mixer);
    z->length_ms = z->fade_ms = UINT32_MAX;
    z->sequence = -1;
    uint8_t h[4] = {0};
    nds_source_t self = {.d = d, .size = d->file_size};
    nds_read_raw(&self, 0, h, 4);
    const char *codec = "SDAT", *why = NULL;
    bool single = true;
    if (!memcmp(h, "SSEQ", 4))
    {
        codec = "SSEQ";
        if (!open_sequence(d, z)) return false;
    }
    else if (!memcmp(h, "PSF", 3) && (h[3] == 0x24 || h[3] == 0x25))
    {
        codec = h[3] == 0x24 ? "2SF" : "NCSF";
        if (!open_psf(d, z, info, h[3])) return false;
        single = z->sequence >= 0 || (d->probing && h[3] == 0x24);
    }
    else
    {
        z->src = self;
        if (!nds_archive_open(&z->archive, &z->src)) return fail(d, "Damaged sound archive");
        single = false;
    }
    snprintf(info->codec, sizeof(info->codec), "%s", codec);
    info->rate = SYNTH_RATE;
    info->channels = 2;
    info->bits = 16;
    info->gapless = true;
    if (!single)
    {
        // Songs are the sequences, then the streams, without the empty entries.
        unsigned wanted = d->song ? d->song : 1, songs = 0, group = 0, index = 0;
        static const uint8_t groups[2] = {NDS_SEQ, NDS_STREAM};
        for (int g = 0; g < 2; g++)
        {
            if (g && z->src.unpack) break;
            unsigned count = nds_archive_count(&z->archive, groups[g]);
            for (unsigned i = 0; i < count; i++)
                if (nds_archive_entry(&z->archive, groups[g], i, 8) && ++songs == wanted) group = groups[g], index = i;
        }
        if (!songs) return fail(d, "No songs in this archive");
        info->songs = songs > 65535 ? 65535 : songs;
        if (wanted > songs) return fail(d, "No such song");
        char name[TAG_LEN];
        if (!z->src.unpack && nds_archive_name(&z->archive, group, index, name, sizeof(name)))
            format_tag(info, "TITLE", TEXT_SJIS, name, strlen(name));
        if (group == NDS_STREAM)
        {
            const uint8_t *e = nds_archive_entry(&z->archive, group, index, 8);
            uint32_t at, size;
            if (!nds_archive_file(&z->archive, le32(e) & 0xffffff, &at, &size)) return fail(d, "Damaged stream");
            unsigned all = info->songs;
            close_sdat(d);
            bool ok = stream_open_at(d, info, at, size);
            info->songs = all;
            return ok;
        }
        z->sequence = index;
    }
    if (d->probing)
    {
        if (z->length_ms != UINT32_MAX)
            info->total_frames = ((uint64_t)z->length_ms + (z->fade_ms == UINT32_MAX ? 0 : z->fade_ms)) * SYNTH_RATE / 1000;
        return true;
    }
    if (z->archive.info && !nds_load(&z->song, &z->archive, z->sequence, &why)) return fail(d, why);
    if (!prepare(d, z)) return false;
    nds_archive_close(&z->archive);
    nds_source_close(&z->src);
    nds_mixer_stale(&z->mixer);
    info->total_frames = z->clock.end;
    uint64_t kbps = (uint64_t)z->song.bytes * 8 * SYNTH_RATE / 1000 / (z->clock.end ? z->clock.end : 1);
    info->kbps = kbps ? kbps : 1;
    return true;
}

// The next block of the song, whatever the caller asked for: block borders
// follow the updates, so that a seek ends with the same samples.
static int render(sdat_t *z, int16_t *out)
{
    if (!z->part)
    {
        store(z);
        nds_update(&z->player);
        nds_mixer_update(&z->mixer, &z->player);
    }
    int n = z->part < NDS_BLOCKS - 1 ? NDS_BLOCK : frames_of(z->player.s.tick - 1) - (NDS_BLOCKS - 1) * NDS_BLOCK;
    nds_mix(&z->mixer, &z->player, out, n);
    z->part = (z->part + 1) % NDS_BLOCKS;
    return n;
}

static int read_sdat(decoder_t *d, int16_t *out, int max)
{
    sdat_t *z = d->priv;
    int want = synth_want(&z->clock, max), done = 0;
    while (done < want)
    {
        int left = want - done;
        if (z->used == z->have && left >= NDS_BLOCK) { done += render(z, out + 2 * done); continue; }
        if (z->used == z->have) z->have = render(z, z->block), z->used = 0;
        int n = z->have - z->used;
        if (n > left) n = left;
        memcpy(out + 2 * done, z->block + 2 * z->used, 4 * n);
        z->used += n;
        done += n;
    }
    synth_advance(&z->clock, out, done, 2);
    return done;
}

static uint64_t seek_sdat(decoder_t *d, uint64_t frame)
{
    sdat_t *z = d->priv;
    nds_state_t *s = &z->player.s;
    if (frame > z->clock.end) frame = z->clock.end;
    uint32_t tick = (uint32_t)(frame * 2 / NDS_SPAN), from;
    while (nds_tick_frame(tick) > frame) tick--;
    while (nds_tick_frame(tick + 1) <= frame) tick++;
    from = tick > BEFORE ? tick - BEFORE : 0;
    // To the end of the current update.
    for (; z->part; z->part = (z->part + 1) % NDS_BLOCKS)
        nds_skip(&z->player, z->part < NDS_BLOCKS - 1 ? NDS_BLOCK : frames_of(s->tick - 1) - (NDS_BLOCKS - 1) * NDS_BLOCK);
    int best = -1;
    for (unsigned i = 0; i < z->snaps && i * z->every <= from; i++) if (z->taken >> i & 1) best = i;
    if (best >= 0 && (s->tick > from || s->tick < best * z->every)) *s = z->snap[best];
    else if (s->tick > from) nds_start(&z->player, &z->song);
    while (s->tick < from)
    {
        silent(z);
        if (s->tick % 32 == 0 && !decoder_continue()) break;
    }
    nds_mixer_stale(&z->mixer);
    uint64_t at = nds_tick_frame(s->tick);
    z->used = z->have = 0;
    if (s->tick < from) frame = at;         // Stopped on the way
    while (at < frame)
    {
        z->have = render(z, z->block);
        z->used = frame - at < (uint64_t)z->have ? (int)(frame - at) : z->have;
        at += z->used;
    }
    z->clock.pos = frame;
    return frame;
}

static unsigned levels(const decoder_t *d, uint8_t *level)
{
    const sdat_t *s = d->priv;
    if (!s) return 0;
    memset(level, 0, NDS_TRACKS);
    unsigned n = 0;
    for (unsigned i = 0; i < NDS_TRACKS; i++) if (s->player.s.track[i].active) n = i + 1;
    for (const nds_voice_t *v = s->player.s.voice; v < s->player.s.voice + NDS_VOICES; v++)
    {
        if (!v->active || v->track < 0 || v->track >= NDS_TRACKS) continue;
        int now = 127 + v->level * 10 / 38;
        if (now > 127) now = 127;
        if (now > level[v->track]) level[v->track] = now;
        if (n <= (unsigned)v->track) n = v->track + 1;
    }
    return n;
}

const decoder_ops_t sdat_ops = { .open = open_sdat, .seek = seek_sdat, .close = close_sdat, .read16 = read_sdat, .levels = levels };
