#ifndef MUSIC_PREFERENCES_H
#define MUSIC_PREFERENCES_H
#include <stdbool.h>
#include <stdint.h>

// Preferences cross the Rust boundary as bytes. Zero in a key slot means
// inherit the factory binding. A disabled key has its own explicit action.
enum { PAGE_SOUND, PAGE_DISPLAY, PAGE_INPUT, PAGE_DEVICE, PAGE_COUNT };
enum { PREF_ROWS = 5, PREF_STRIDE = 16 }; // touch column zero only focuses the row
enum {
    ROW_HEADROOM, ROW_GAIN, ROW_EFFECTS, ROW_SLEEP, ROW_EQ,
    ROW_THEME, ROW_LIGHT, ROW_TOP, ROW_MOTION, ROW_SAVER,
    ROW_LANGUAGE, ROW_KEYS, ROW_LOCK, ROW_BROWSER, ROW_SIZE,
    ROW_ECONOMY, ROW_TIMEOUT, ROW_DRIVES, ROW_BLOCK, ROW_CHECK,
    ROW_START,              // a sixth one on the first page
    ROW_COUNT
};
static inline int page_rows(int page) { return page == PAGE_SOUND ? PREF_ROWS + 1 : PREF_ROWS; }
static inline int page_item(int page, int row) { return row < PREF_ROWS ? page * PREF_ROWS + row : ROW_START; }
enum { BIND_A, BIND_B, BIND_X, BIND_Y, BIND_LEFT, BIND_RIGHT, BIND_UP, BIND_DOWN,
       BIND_L, BIND_R, BIND_HOLD_L, BIND_HOLD_R, BIND_COUNT };
enum { FN_DEFAULT, FN_PLAY, FN_FOLDER, FN_MENU, FN_VIEW,
       FN_BACK, FN_FORWARD, FN_LOUDER, FN_QUIETER,
       FN_PREV, FN_NEXT, FN_QUEUE, FN_STAR,
       FN_REPEAT, FN_SHUFFLE, FN_LOOP, FN_OFF,
       FN_STUDIO, FN_NOTE, FN_TOYS, FN_COUNT };
enum { FX_OFF, FX_IDLE, FX_SOFT, FX_NORMAL, FX_COUNT };
enum { SAVER_OFF, SAVER_CLOCK, SAVER_TRACK, SAVER_ANALOG, SAVER_VINYL, SAVER_NIGHT, SAVER_TAPE, SAVER_COUNT };

typedef struct {
    uint8_t english, effects, still, saver, lid_lock;
    uint8_t binding[BIND_COUNT];
    uint8_t top_cycle;
    uint8_t usb;            // USB_PREF_*: what the USB page remembers
    uint8_t usb_sound;      // equalizer and sound mode of the PC's sound, USB_EQ and USB_TONE
    uint8_t start_sound;    // opening.h
} preferences_t;

// The direction used last; the speaker without the remote, or with the remote
// but without the PC application; and the short delay. Zero is the state of a
// new card and of every older configuration.
enum { USB_PREF_SPEAKER = 1, USB_PREF_PLAIN = 2, USB_PREF_KEYS = 4, USB_PREF_QUICK = 8, USB_PREFS = 15 };
// The PC's sound has its own choice of the player's curves: 0 = off, else a
// preset, the one after the last being the user's own curve.
#define USB_EQ(sound) ((sound) & 15u)
#define USB_TONE(sound) ((sound) >> 4)

// One bit per upper-screen view. A missing/invalid mask from an older
// configuration preserves the original four-view rotation.
enum { TOP_VIEWS = 4, ALL_VIEWS = (1u<<TOP_VIEWS)-1 };

static inline unsigned view_mask(const preferences_t *p)
{
    return p->top_cycle && p->top_cycle <= ALL_VIEWS ? p->top_cycle : ALL_VIEWS;
}

static inline int next_top_view(const preferences_t *p, int current)
{
    unsigned mask=view_mask(p);
    for (int i=1; i<=TOP_VIEWS; i++)
    {
        unsigned next=((unsigned)current+i)%TOP_VIEWS;
        if (mask & (1u<<next)) return (int)next;
    }
    return 0;
}

static inline int saver_delay(int idle)
{
    return idle == 1 ? 7 : idle == 2 ? 15 : 30;
}

static inline int binding_action(const preferences_t *p, int slot)
{
    static const uint8_t defaults[BIND_COUNT] = {
        FN_PLAY, FN_FOLDER, FN_MENU, FN_VIEW, FN_BACK, FN_FORWARD, FN_LOUDER, FN_QUIETER,
        FN_PREV, FN_NEXT, FN_BACK, FN_FORWARD
    };
    if ((unsigned)slot >= BIND_COUNT) return FN_OFF;
    int choice = p->binding[slot];
    return choice > 0 && choice < FN_COUNT ? choice : defaults[slot];
}

// Translate only UI-owned literals. User data (file names, tags and lyrics)
// never goes through a dictionary or a character substitution pass.
extern bool language_en;
#define TX(kr, en) (language_en ? (en) : (kr))

#endif
