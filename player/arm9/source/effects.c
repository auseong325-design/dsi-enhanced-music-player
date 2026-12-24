// Small, immutable SPU ADPCM clips are prepared at build time. The music
// mixer, sample counters, seek positions and decoder do not consume UI audio.
#include <nds.h>
#include <string.h>

#include "effects.h"
#include "skin.h"
#include "spu_ipc.h"

enum { MOVE, OPEN, BACK, APPLY, SILENT };
typedef struct { uint16_t offset, words; } clip_t;
typedef struct { const char *id; clip_t clip[4]; } voice_t;
#include "chimes.h"

static bool sent;

static void send_sound(const uint8_t *data, uint16_t words, unsigned volume)
{
#ifdef MUSIC_UI_TEST
    extern void ui_test_effect(const uint8_t *, unsigned, unsigned);
    ui_test_effect(data, words, volume);
    sent = volume != 0;
#else
    // The bank is in regular, cached ARM9 RAM. Each immutable byte only
    // needs cleaning once, before the other core can receive its address.
    static bool ready;
    if (!ready && volume)
    {
        DC_FlushRange(samples, sizeof(samples));
        ready = true;
    }
    spu_cue_t msg = {(uint32_t)(uintptr_t)data, words, volume};
    if (fifoSendDatamsg(CUE_FIFO_CHANNEL, sizeof(msg), (u8 *)&msg))
        sent = volume != 0;
#endif
}

void effects_stop(void)
{
    if (sent) send_sound(NULL, 0, 0);
}

static int cue_for(action_t action, int arg)
{
    switch (action)
    {
    case ACT_LIST_MOVE: case ACT_LIST_SELECT: case ACT_QUEUE_MOVE:
    case ACT_MENU_MOVE: case ACT_LIBRARY_X: case ACT_LIBRARY_Y:
    case ACT_CYCLE_MOVE: case ACT_SETTINGS_MOVE: case ACT_THEME_MOVE: case ACT_BIND_MOVE: case ACT_EQ_SELECT:
        return MOVE;
    case ACT_SETTINGS_TAP:
        return arg % PREF_STRIDE ? SILENT : MOVE; // explicit values dispatch their own action
    case ACT_CYCLE_OPEN: case ACT_MENU: case ACT_THEME_PICKER: case ACT_EQ_PAGE:
        return arg ? OPEN : BACK;
    case ACT_SHOW_SETTINGS:
        return app_mode() == MODE_SETTINGS ? OPEN : BACK;
    case ACT_LIBRARY_BACK: case ACT_BIND_BACK: case ACT_LIST_UP:
        return BACK;
    case ACT_SHOW_PLAYER: case ACT_SHOW_QUEUE: case ACT_SHOW_LIST:
    case ACT_SETTINGS_PAGE: case ACT_BIND_OPEN: case ACT_BIND_CHOOSE:
    case ACT_LIBRARY: case ACT_LIBRARY_HOME: case ACT_SEARCH: case ACT_DRIVES:
        return OPEN;
    case ACT_LIBRARY_SELECT: case ACT_THEME: case ACT_LANGUAGE: case ACT_BIND_APPLY:
    case ACT_CYCLE_SET: case ACT_CYCLE_ALL:
    case ACT_BIND_RESET: case ACT_MOTION: case ACT_LID_LOCK: case ACT_SAVER:
    case ACT_EFFECTS: case ACT_START_SOUND: case ACT_FAVORITE: case ACT_REPEAT_SET: case ACT_REPEAT_CYCLE:
    case ACT_SHUFFLE_SET: case ACT_QUEUE_ADD: case ACT_QUEUE_NEXT: case ACT_QUEUE_REMOVE:
    case ACT_QUEUE_EDIT: case ACT_SLEEP_SET: case ACT_LIST_DENSITY: case ACT_BRIGHTNESS:
    case ACT_TOP_VIEW: case ACT_LIST_VIEW: case ACT_HEADROOM_SET: case ACT_REPLAYGAIN:
    case ACT_BLOCK: case ACT_ECONOMY: case ACT_IDLE: case ACT_EQ_ON: case ACT_EQ_PRESET_STEP:
    case ACT_TONE_STEP:
        return APPLY;
    default:
        return SILENT; // drag updates, transport, locking and wake never chime
    }
}

void effects_action(action_t action, int arg, int level, unsigned gain, int theme)
{
    bool playing = player_playing();
    if (!gain || level == FX_OFF || (playing && level == FX_IDLE) ||
        action == ACT_EXIT || action == ACT_PLAY_PAUSE || action == ACT_STOP)
    {
        effects_stop();
        return;
    }
    int event = cue_for(action, arg);
    if (event == SILENT || player_loading() || (playing && player_audio_low())) return;
    // Center pan divides the peak between left and right. Respect the
    // player's volume and cap the contribution while music is running.
    unsigned scale = level == FX_SOFT ? 7 : playing ? 15 : 32;
    unsigned volume = (scale * gain + 16384) >> 15;
    if (!volume) return;
    const char *id = skin_count() ? skin_id(theme) : theme ? "matte" : "crystal";
    const voice_t *voice = &voices[0];
    for (unsigned i = 0; i < sizeof(voices)/sizeof(*voices); i++)
        if (!strcmp(voices[i].id, id)) { voice = &voices[i]; break; }
    clip_t clip = voice->clip[event];
    send_sound(samples + clip.offset*4, clip.words, volume);
}
