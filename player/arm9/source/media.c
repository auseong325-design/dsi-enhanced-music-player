#include <stdio.h>
#include <string.h>
#include <strings.h>

#include <nds.h>

#include "art.h"
#include "cover_cache.h"
#include "media.h"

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
    if (audio_fifo_level() < 36000 + decoder_margin())
        for (int i = 0; i < 8 && player_pump(); i++) {}
}

// JPEG and PNG decoding can take longer than the audio buffer lasts: refill it
// between blocks. A new key press or touch abandons the decode so the UI
// never stalls on it; the art is loaded again once input rests.
static uint32_t art_keys;

static bool art_pump(void)
{
    media_pump_audio();
    // keysCurrent() is not atomic across its sources, which does not matter
    // for spotting a new press; scanKeys() would eat the main loop's events.
#pragma GCC diagnostic push
#pragma GCC diagnostic ignored "-Wdeprecated-declarations"
    uint32_t k = keysCurrent();
#pragma GCC diagnostic pop
    bool pressed = k & ~art_keys & (KEY_UP | KEY_DOWN | KEY_LEFT | KEY_RIGHT | KEY_A | KEY_B |
                                    KEY_X | KEY_Y | KEY_L | KEY_R | KEY_START | KEY_SELECT | KEY_LID | KEY_TOUCH);
    art_keys = k;
    return pressed || player_loading() || (player_playing() && player_audio_low());
}

void media_init(void)
{
    art_yield = art_pump;
}

void media_set_art(int box, uint16_t bg)
{
    art_box = box < 1 ? 1 : box > MEDIA_ART_MAX ? MEDIA_ART_MAX : box;
    art_bg = bg;
    media_np_key[0] = '\0';
    media_np_ok = false;
    media_pv_index = -1;
    media_pv_ok = false;
}

uint16_t media_art_background(void) { return art_bg; }

int media_art_box(void)
{
    return art_box;
}

// Decodes art; false if there is none or the user interrupted (*interrupted
// tells which).
static bool load_art(const char *path, const track_info_t *info, uint16_t *out, bool *interrupted)
{
#pragma GCC diagnostic push
#pragma GCC diagnostic ignored "-Wdeprecated-declarations"
    art_keys = keysCurrent();
#pragma GCC diagnostic pop
    *interrupted = false;
    if (cover_load(path, info, out, art_box, art_bg))
        return true;
    *interrupted = art_last_error == -1;
    return false;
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

static void update_np(const app_model_t *m, bool hold)
{
    const char *path = m->np.valid ? m->np.path : "";
    if (strcmp(path, media_np_key) != 0)
    {
        snprintf(media_np_key, sizeof(media_np_key), "%s", path);
        media_np_ok = false;
        np_pending = m->np.valid;
    }
    if (np_pending && media_can_slow(m) && !hold)
    {
        bool interrupted;
        if (media_pv_ok && !strcmp(path,pv_key))
        {
            memcpy(media_np_art,media_pv_art,art_box*art_box*sizeof(*media_np_art));
            media_np_ok=true;
            interrupted=false;
        }
        else
            media_np_ok = load_art(path, &m->np.info, media_np_art, &interrupted);
        np_pending = interrupted;       // Retry on a later frame
    }
}

static void update_preview(const app_model_t *m, bool hold)
{
    browser_t *br = m->br;
    if (m->mode != MODE_BROWSER || br->count == 0)
        return;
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
        return;
    }
    // Load once the cursor has rested for two redraws (about 0.2 s).
    if (media_pv_loaded || br->entries[media_pv_index].dir || ++pv_wait < 2 || !media_can_slow(m) || hold)
        return;
    media_pv_loaded = true;
    snprintf(pv_key,sizeof(pv_key),"%s",browser_path(br, media_pv_index));
    const char *path=pv_key;
    unsigned view = music_view_kind(path);
    if (view)
    {
        memset(&media_pv_info,0,sizeof(media_pv_info));
        const char *ext = strrchr(path,'.');
        bool dpg = ext && !strcasecmp(ext, ".dpg");
        const char *type = view==FILE_PICTURE || view==FILE_PHOTO_PC ? TX("사진","Picture") :
                           view==FILE_BOOK ? TX("전자책","E-book") : view==FILE_COMIC ? TX("그림책","Comic") : dpg ? "MoonShell DPG" : view == FILE_DOCUMENT ? TX("문서","Document") : view == FILE_TEXT ? TX("텍스트","Text") :
                           view == FILE_MD ? "Markdown" : view == FILE_PAGES ? TX("변환 페이지","Page file") :
                           view == FILE_PDF ? "PDF" : view == FILE_AVI ? "AVI" : TX("동영상","Video");
        const char *hint = view==FILE_PICTURE ? TX("확대 · 회전 · 넘김","Zoom / Rotate / Browse") :
                           view==FILE_PHOTO_PC ? TX("PC 변환 · DSPG","PC to DSPG") :
                           view==FILE_BOOK || view==FILE_COMIC ? TX("START 독서 설정","START Reading tools") :
                           view == FILE_DOCUMENT ? TX("PC 변환 · MD","PC to MD") : view == FILE_PDF ? TX("본문 · 스캔 · DSPG","Text / Scan / DSPG") :
                           view == FILE_VIDEO ? TX("PC 변환 필요","Convert on PC") :
                           dpg ? "MPEG-1 / MP2" : view == FILE_MOVIE ? "H.264 / VP8" : view == FILE_AVI ? "MJPEG / RGB" : TX("읽기 전용","Read only");
        snprintf(media_pv_info.tags.artist,sizeof(media_pv_info.tags.artist),"%s",type);
        snprintf(media_pv_info.tags.album,sizeof(media_pv_info.tags.album),"%s",hint);
        return;
    }
    if (music_list_format(path)>=0)
    {
        int kind=music_list_format(path);
        memset(&media_pv_info,0,sizeof(media_pv_info));
        snprintf(media_pv_info.tags.artist,sizeof(media_pv_info.tags.artist),"%s",
                 kind==2 ? TX("CUE 트랙 목록","CUE track list") : kind ? TX("M3U8 재생 목록","M3U8 playlist") : TX("M3U 재생 목록","M3U playlist"));
        return;
    }
    if (!decoder_supported(path) || !decoder_probe(path, &media_pv_info))
    {
        memset(&media_pv_info, 0, sizeof(media_pv_info));
        return;
    }
    if (media_np_ok && !strcmp(path,media_np_key))
    {
        memcpy(media_pv_art,media_np_art,art_box*art_box*sizeof(*media_pv_art));
        media_pv_ok=true;
        return;
    }
    bool interrupted;
    media_pv_ok = load_art(path, &media_pv_info, media_pv_art, &interrupted);
    if (interrupted)
    {
        // Try again once the cursor rests (unless it moved on).
        media_pv_loaded = false;
        pv_wait = 0;
    }
}

void media_update(const app_model_t *m, bool hold)
{
    update_lyrics(m);
    update_np(m, hold);
    update_preview(m, hold);
}
