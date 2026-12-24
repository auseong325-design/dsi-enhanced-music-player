#include <stdio.h>
#include <string.h>
#include <strings.h>

#include <nds.h>

#include "art.h"
#include "cover_cache.h"
#include "media.h"
#include "memo_ppm.h"
#include "presses.h"
#ifdef MUSIC_USB
#include "pc_desk.h"
#include "pico.h"
#endif

// Cover art is only used after main() checks TWL mode. Leave the boot
// region for common code and keep the audio FIFO and its alignment intact.
#ifdef MUSIC_UI_TEST
#define ART_RAM
#else
#define ART_RAM TWL_BSS
#endif

ART_RAM uint16_t media_np_art[MEDIA_ART_MAX * MEDIA_ART_MAX] __attribute__((aligned(32)));
bool media_np_ok;
char media_np_key[512];
static bool np_pending;

ART_RAM uint16_t media_pv_art[MEDIA_ART_MAX * MEDIA_ART_MAX] __attribute__((aligned(32)));
bool media_pv_ok;
int media_pv_index = -1;
bool media_pv_loaded;
track_info_t media_pv_info;
static char pv_dir[256];
static char pv_key[512];
static int pv_wait;             // Redraws since the cursor moved
static bool pv_open;            // Its picture needs more time

lyrics_t media_lyr;
bool media_lyr_ok, media_lyr_pending;
char media_lyr_key[512];

static int art_box = MEDIA_ART_MAX;
static uint16_t art_bg = 0x8000;

bool media_can_slow(const app_model_t *m)
{
    return !player_loading() && (m->np.state != PS_PLAYING || player_background_ready());
}

void media_pump_audio(void)
{
#ifdef MUSIC_USB
    if (pico_usb_speaker()) { pico_usb_pump(); return; }
#endif
    if (audio_fifo_level() < 36000 + decoder_margin())
        for (int i = 0; i < 8 && player_pump(); i++) {}
}

// Something went down since the last look at the buttons. scanKeys() here
// would eat the main loop's events.
static bool pressed(void)
{
    return presses_now() & ~keysHeld();
}

// Where a picture is read in one go it can take longer than the audio buffer
// lasts: refill it between blocks. A new press abandons the picture.
static bool art_pump(void)
{
    media_pump_audio();
    return pressed() || player_loading() || (player_playing() && player_audio_low());
}

// Ten milliseconds leave the rest of a frame to the music and the drawing.
#define PIECE (BUS_CLOCK / 100)
static uint32_t piece_from;

bool media_enough(void)
{
    return cpuGetTiming() - piece_from >= PIECE || pressed();
}

void media_init(void)
{
    art_yield = art_pump;
}

void media_set_art(int box, uint16_t bg)
{
    art_box = box < 1 ? 1 : box > MEDIA_ART_MAX ? MEDIA_ART_MAX : box;
    art_bg = bg;
    cover_drop();
    media_np_key[0] = '\0';
    media_np_ok = false;
    media_pv_index = -1;
    media_pv_ok = false;
    pv_open = false;
}

// The books of the reader include office files.
static const char *book_type(const char *ext)
{
    static const struct { const char *ext, *ko, *en; } type[] = {
        {".hwp","한글 문서","Hangul document"}, {".hwt","한글 문서","Hangul document"},
        {".hwpx","한글 문서","Hangul document"}, {".hml","한글 문서","Hangul document"},
        {".docx","문서","Document"}, {".odt","문서","Document"}, {".fodt","문서","Document"}, {".rtf","문서","Document"},
        {".pptx","발표 자료","Slides"}, {".pptm","발표 자료","Slides"}, {".ppsx","발표 자료","Slides"},
        {".xlsx","표","Spreadsheet"}, {".xlsm","표","Spreadsheet"}
    };
    for (unsigned i=0; ext && i<sizeof(type)/sizeof(*type); i++)
        if (!strcasecmp(ext,type[i].ext)) return language_en ? type[i].en : type[i].ko;
    return TX("전자책","E-book");
}

void media_art_changed(void)
{
    media_set_art(art_box, art_bg);
}

uint16_t media_art_background(void) { return art_bg; }

int media_art_box(void)
{
    return art_box;
}

static void update_lyrics(const app_model_t *m)
{
    const char *path = m->np.valid ? m->np.path : "";
    if (strcmp(path, media_lyr_key) != 0)
    {
        snprintf(media_lyr_key, sizeof(media_lyr_key), "%s", path);
        lyrics_free(&media_lyr);
        media_lyr_ok = false;
        media_lyr_pending = m->np.valid;
    }
    if (media_lyr_pending && media_can_slow(m))
    {
        media_lyr_pending = false;
        media_lyr_ok = lyrics_load(&media_lyr, path);
    }
}

// True while the picture of the playing song needs more time.
static bool update_np(const app_model_t *m, bool hold)
{
    const char *path = m->np.valid ? m->np.path : "";
    if (strcmp(path, media_np_key) != 0)
    {
        snprintf(media_np_key, sizeof(media_np_key), "%s", path);
        media_np_ok = false;
        np_pending = m->np.valid;
        if (np_pending && media_pv_ok && !strcmp(path,pv_key))
        {
            memcpy(media_np_art,media_pv_art,art_box*art_box*sizeof(*media_np_art));
            media_np_ok = true;
            np_pending = false;
        }
    }
    if (np_pending && media_can_slow(m) && !hold)
    {
        const cover_result_t got = cover_fetch(path, &m->np.info, media_np_art, art_box, art_bg, media_enough);
        np_pending = got == COVER_LATER;
        media_np_ok = got == COVER_READY;
    }
    return np_pending;
}

// The small picture in the head of an animated memo, on its own paper
static bool memo_preview(const char *path)
{
    ppm_info_t info;
    uint16_t *small=media_pv_art+art_box*art_box-PPM_THUMB_W*PPM_THUMB_H;
    if (art_box!=COVER_BOX || !ppm_peek(path,&info,small)) return false;
    // Three pixels for two. The source lies at the end of the same buffer,
    // and no row is written before it has been read.
    const int w=PPM_THUMB_W*3/2, h=PPM_THUMB_H*3/2, top=(art_box-h)/2, left=(art_box-w)/2;
    static uint16_t row[PPM_THUMB_W];
    for (int y=0;y<art_box;y++)
    {
        uint16_t *out=media_pv_art+y*art_box;
        int from=(y-top)*2/3;
        bool inside=y>=top && y<top+h;
        if (inside) memcpy(row,small+from*PPM_THUMB_W,sizeof(row));
        for (int x=0;x<art_box;x++) out[x]=inside && x>=left && x<left+w ? row[(x-left)*2/3] : art_bg;
    }
    memset(&media_pv_info,0,sizeof(media_pv_info));
    snprintf(media_pv_info.tags.title,sizeof(media_pv_info.tags.title),"%s",info.author);
    snprintf(media_pv_info.tags.artist,sizeof(media_pv_info.tags.artist),TX("움직이는 메모","Animated memo"));
    snprintf(media_pv_info.tags.album,sizeof(media_pv_info.tags.album),TX("%u장","%u pages"),(unsigned)info.frames);
    return media_pv_ok=true;
}

static void preview_cover(const char *path)
{
    const cover_result_t got = cover_fetch(path, &media_pv_info, media_pv_art, art_box, art_bg, media_enough);
    pv_open = got == COVER_LATER;
    media_pv_ok = got == COVER_READY;
}

// True while the picture of the chosen song needs more time. Away from the list it waits.
static bool update_preview(const app_model_t *m, bool hold)
{
    browser_t *br = m->br;
    if (m->mode != MODE_BROWSER || br->count == 0)
        return false;
    static uint32_t revision;
    if (revision != br->revision || br->cursor != media_pv_index || strcmp(br->cwd, pv_dir) != 0)
    {
        if (revision != br->revision || strcmp(br->cwd, pv_dir) != 0)
            cover_forget();         // A new listing: look for cover files again
        revision = br->revision;
        media_pv_index = br->cursor;
        snprintf(pv_dir, sizeof(pv_dir), "%s", br->cwd);
        pv_wait = 0;
        media_pv_loaded = false;
        media_pv_ok = false;
        pv_open = false;
        return false;
    }
    // Load once the cursor has rested for two redraws (about 0.2 s).
    if (hold) { pv_wait++; return pv_open; }
    if ((media_pv_loaded && !pv_open) || br->entries[media_pv_index].dir || pv_wait < 2 || !media_can_slow(m))
        return pv_open;
    if (pv_open) { preview_cover(pv_key); return pv_open; }
    media_pv_loaded = true;
    snprintf(pv_key,sizeof(pv_key),"%s",browser_path(br, media_pv_index));
    const char *path=pv_key;
    unsigned view = music_view_kind(path);
    if (view == FILE_PICTURE && memo_preview(path)) return false;
    if (view)
    {
        memset(&media_pv_info,0,sizeof(media_pv_info));
        const char *ext = strrchr(path,'.');
        bool dpg = ext && !strcasecmp(ext, ".dpg");
        const char *type = view==FILE_PICTURE || view==FILE_PHOTO_PC ? TX("사진","Picture") :
                           view==FILE_BOOK ? book_type(ext) : view==FILE_COMIC ? TX("그림책","Comic") : dpg ? "MoonShell DPG" : view == FILE_DOCUMENT ? TX("문서","Document") : view == FILE_TEXT ? TX("텍스트","Text") :
                           view == FILE_MD ? "Markdown" : view == FILE_PAGES ? TX("변환 페이지","Page file") :
                           view == FILE_PDF ? "PDF" : view == FILE_AVI ? "AVI" : TX("동영상","Video");
        const char *hint = view==FILE_PICTURE ? TX("확대 · 회전 · 넘김","Zoom / Rotate / Browse") :
                           view==FILE_PHOTO_PC ? TX("PC 변환 · DSPG","PC to DSPG") :
                           view==FILE_BOOK || view==FILE_COMIC ? TX("START 독서 설정","START Reading tools") :
                           view == FILE_DOCUMENT ? TX("PC 변환 · MD","PC to MD") : view == FILE_PDF ? TX("본문 · 스캔 · DSPG","Text / Scan / DSPG") :
                           view == FILE_VIDEO ? TX("PC 변환 필요","Convert on PC") :
                           dpg ? "MPEG-1 / MP2" : view == FILE_MOVIE ? "H.264 / MPEG-4" : view == FILE_AVI ? "MJPEG / MPEG-4" :
                           app_editable(path) ? TX("X · 글 고치기","X  Edit text") : TX("읽기 전용","Read only");
        snprintf(media_pv_info.tags.artist,sizeof(media_pv_info.tags.artist),"%s",type);
        snprintf(media_pv_info.tags.album,sizeof(media_pv_info.tags.album),"%s",hint);
        return false;
    }
    if (music_list_format(path)>=0)
    {
        static const char *const name[]={"M3U","M3U8","CUE","WPL","ASX","PLS"};
        int kind=music_list_format(path);
        memset(&media_pv_info,0,sizeof(media_pv_info));
        snprintf(media_pv_info.tags.artist,sizeof(media_pv_info.tags.artist),
                 kind==2 ? TX("%s 트랙 목록","%s track list") : TX("%s 재생 목록","%s playlist"),name[kind]);
        return false;
    }
    if (!decoder_supported(path) || !decoder_probe(path, &media_pv_info))
    {
        memset(&media_pv_info, 0, sizeof(media_pv_info));
        return false;
    }
    if (media_np_ok && !strcmp(path,media_np_key))
    {
        memcpy(media_pv_art,media_np_art,art_box*art_box*sizeof(*media_pv_art));
        media_pv_ok=true;
        return false;
    }
    // The words are shown now, the picture when it is ready.
    preview_cover(path);
    return pv_open;
}

bool media_update(const app_model_t *m, bool hold)
{
#ifdef MUSIC_USB
    if (m->pc) { pico_usb_media(m); return false; }
#endif
    piece_from = cpuGetTiming();
    update_lyrics(m);
    // One picture at a time: the song's first, then the preview.
    static bool more;
    const bool before = more;
    more = update_np(m, hold);
    if (!more || hold) more |= update_preview(m, hold);
    if (!hold && !more && !before) cover_settle();     // in a turn of its own
    return more;
}
