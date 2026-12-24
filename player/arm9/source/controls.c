#include <nds.h>
#include "app.h"
#ifdef MUSIC_WIFI
#include "pc_link.h"
#endif
#ifdef MUSIC_USB
#include "pc_desk.h"
#include "pico.h"
#endif
#include "ui.h"
#include "reader.h"
#include "browser.h"
#include "movie.h"
#include "film_text.h"
#include "keycaps.h"
#include "studio/studio.h"

static bool typing(const app_model_t *m)
{
    return m->mode == MODE_LIBRARY && m->library->page == LIB_KEYBOARD && !m->menu_count;
}

// Playback bindings never change the navigation or recovery keys. A, B,
// X and Y keep their normal meanings in dialogs and outside the player.
static void play_binding(const app_model_t *m, int fn)
{
    if ((!m->screens_visible || m->saver) && (fn == FN_FOLDER || fn == FN_MENU ||
        fn == FN_VIEW || fn == FN_QUEUE || fn == FN_STAR || fn == FN_LOOP ||
        fn == FN_STUDIO || fn == FN_NOTE || fn == FN_TOYS)) return;
    switch (fn)
    {
    case FN_PLAY: app_do(ACT_PLAY_PAUSE, 0); break;
    case FN_FOLDER:
    {
        int scan = player_index_status();
        if (scan >= 0 && scan < SEEK_SCAN_DONE) app_do(ACT_PREPARE_SEEK, scan);
        else app_do(ACT_SHOW_LIST, 0);
        break;
    }
    case FN_MENU: app_do(ACT_MENU, 1); break;
    case FN_VIEW:
    {
        int next = next_top_view(&m->prefs, m->top_view);
        if (next != m->top_view) app_do(ACT_TOP_VIEW, next);
        break;
    }
    case FN_BACK: app_do(ACT_SEEK_REL, -10); break;
    case FN_FORWARD: app_do(ACT_SEEK_REL, 10); break;
    case FN_LOUDER: app_do(ACT_VOLUME, 1); break;
    case FN_QUIETER: app_do(ACT_VOLUME, -1); break;
    case FN_PREV: app_do(ACT_PREV, 0); break;
    case FN_NEXT: app_do(ACT_NEXT, 0); break;
    case FN_QUEUE: app_do(ACT_SHOW_QUEUE, 0); break;
    case FN_STAR: app_do(ACT_FAVORITE, 0); break;
    case FN_REPEAT: app_do(ACT_REPEAT_CYCLE, 0); break;
    case FN_SHUFFLE: app_do(ACT_SHUFFLE_SET, !m->shuffle); break;
    case FN_LOOP: app_do(ACT_LOOP, 0); break;
    case FN_STUDIO: app_do(ACT_STUDIO, STUDIO_HOME); break;
    case FN_NOTE: app_do(ACT_STUDIO, STUDIO_STICKY); break;
    case FN_TOYS: app_do(ACT_STUDIO, STUDIO_TOYS); break;
    default: break;
    }
}

static bool handle_shoulder(const app_model_t *m, uint32_t down, uint32_t held, uint32_t up, bool cancel)
{
    static uint32_t key;
    static unsigned frames;
    static int tap, hold;
    if (cancel || (held & (KEY_L | KEY_R)) == (KEY_L | KEY_R))
    {
        key = 0;
        return false;
    }
    if (down & (KEY_L | KEY_R))
    {
        key = down & KEY_L ? KEY_L : KEY_R;
        frames = 0;
        bool left = key == KEY_L;
        bool custom = m->mode == MODE_PLAYER && !m->menu_count;
        tap = custom ? binding_action(&m->prefs, left ? BIND_L : BIND_R) : left ? FN_PREV : FN_NEXT;
        hold = custom ? binding_action(&m->prefs, left ? BIND_HOLD_L : BIND_HOLD_R) : left ? FN_BACK : FN_FORWARD;
    }
    if (!key) return false;
    if (held & key)
    {
        if (++frames == 30 || (frames > 30 && (frames - 30) % 20 == 0 &&
            (hold == FN_BACK || hold == FN_FORWARD || hold == FN_LOUDER || hold == FN_QUIETER)))
        {
            play_binding(m, hold);
            return true;
        }
    }
    if (up & key)
    {
        if (frames < 30) play_binding(m, tap);
        key = 0;
        return true;
    }
    return false;
}

// SELECT: a tap turns the screens off/on; holding it for 1 s locks or
// unlocks all other keys and the touch screen (for the pocket).
static void handle_select(uint32_t down, uint32_t held, uint32_t up, bool cancel)
{
    static int frames = -1;
    if (cancel) { frames = -1; return; }
    if (down & KEY_SELECT)
        frames = 0;
    if (frames < 0)
        return;
    if (held & KEY_SELECT)
    {
        if (frames < 60 && ++frames == 60)
            app_do(ACT_LOCK_TOGGLE, 0);
    }
    if (up & KEY_SELECT)
    {
        if (frames < 60)
            app_do(ACT_SCREENS_TOGGLE, 0);
        frames = -1;
    }
}

static void y_tap(const app_model_t *m)
{
    if (m->mode == MODE_QUEUE)
        app_do(ACT_SHUFFLE_SET, !m->shuffle);
    else if (m->mode == MODE_BROWSER)
        // Switches the view; with the diagnostics view on top it runs the
        // storage read check instead.
        app_do(m->top_view == 2 ? ACT_READ_CHECK : ACT_LIST_VIEW, !m->list_flow);
}

// Translate physical directions exactly once. Touch coordinates have
// already been rotated by the UI, and the shoulder keys keep their roles.
static int reading_arrow(int direction)
{
    const reader_t *r=reader_state();
    if (r->kind==FILE_COMIC || r->kind==FILE_PICTURE || !r->turn ||
        (r->error && !r->menu)) return direction;
    static const uint8_t arrows[2][4]={
        {READ_RIGHT,READ_LEFT,READ_UP,READ_DOWN},
        {READ_LEFT,READ_RIGHT,READ_DOWN,READ_UP}
    };
    return arrows[r->turn-1][direction-READ_UP];
}

static void handle_keys(const app_model_t *m, uint32_t down, uint32_t held, uint32_t rep)
{
    if (m->mode == MODE_READER || m->mode == MODE_MOVIE)
    {
        bool movie = m->mode == MODE_MOVIE;
        if ((down&KEY_B) && !movie && reader_state()->menu) app_do(ACT_VIEW_MOVE,READ_CANCEL);
        else if (down & KEY_B) app_do(ACT_VIEW_CLOSE, 0);
        else if (movie)
        {
            if (down & KEY_A) app_do(ACT_VIEW_MOVE, MOV_TOGGLE);
            else if (film_text_any() && (down & KEY_START)) app_do(ACT_FILM_TEXT, 0);
            else if (film_text_any() && (down & (KEY_L | KEY_R))) app_do(ACT_FILM_TEXT, down & KEY_L ? -500 : 500);
            else if (down & (KEY_LEFT | KEY_L)) app_do(ACT_VIEW_MOVE, MOV_BACK);
            else if (down & (KEY_RIGHT | KEY_R)) app_do(ACT_VIEW_MOVE, MOV_FORWARD);
            else if (rep & KEY_UP) app_do(ACT_VOLUME, 1);
            else if (rep & KEY_DOWN) app_do(ACT_VOLUME, -1);
            else if (down & KEY_X) app_do(ACT_VIEW_MOVE, MOV_RESTART);
            else if (down & KEY_Y) app_do(ACT_MUTE_TOGGLE, 0);
        }
        else if (down & KEY_START) app_do(ACT_VIEW_MOVE, READ_MENU);
        else if (down & KEY_X) app_do(ACT_VIEW_MOVE, READ_ZOOM);
        else if (down & KEY_Y) app_do(ACT_VIEW_MOVE, READ_STYLE);
        else if (down & KEY_L) app_do(ACT_VIEW_MOVE, READ_SHEET_BACK);
        else if (down & KEY_R) app_do(ACT_VIEW_MOVE, READ_SHEET_NEXT);
        else if (down & KEY_A) app_do(ACT_VIEW_MOVE, !reader_state()->menu && reader_state()->kind==FILE_PICTURE && reader_state()->gallery.pic.animation ? READ_PLAY : READ_NEXT);
        else if (rep & KEY_LEFT) app_do(ACT_VIEW_MOVE, reading_arrow(READ_LEFT));
        else if (rep & KEY_RIGHT) app_do(ACT_VIEW_MOVE, reading_arrow(READ_RIGHT));
        else if (rep & KEY_UP) app_do(ACT_VIEW_MOVE, reading_arrow(READ_UP));
        else if (rep & KEY_DOWN) app_do(ACT_VIEW_MOVE, reading_arrow(READ_DOWN));
        return;
    }
    if (m->menu_count)
    {
#ifdef MUSIC_WIFI
        if (down & KEY_Y) { app_do(ACT_WIFI,0); return; }
#endif
        if (rep & KEY_LEFT) app_do(ACT_MENU_MOVE, -1);
        if (rep & KEY_RIGHT) app_do(ACT_MENU_MOVE, 1);
        if (rep & KEY_UP) app_do(ACT_MENU_MOVE, m->pod_home ? -1 : -2);
        if (rep & KEY_DOWN) app_do(ACT_MENU_MOVE, m->pod_home ? 1 : 2);
        if (down & KEY_A) app_do(ACT_MENU_GO, -1);
        if (down & (KEY_B | KEY_X | KEY_START)) app_do(ACT_MENU, 0);
        return;
    }
    if (typing(m))
    {
        // One key per frame: B or START may leave the keyboard. L, R, X, Y
        // and START edit the line here, never the playback bindings.
        if (rep & KEY_LEFT) app_do(ACT_LIBRARY_X,-1);
        else if (rep & KEY_RIGHT) app_do(ACT_LIBRARY_X,1);
        else if (rep & KEY_UP) app_do(ACT_LIBRARY_Y,-1);
        else if (rep & KEY_DOWN) app_do(ACT_LIBRARY_Y,1);
        else if (down & KEY_A) app_do(ACT_LIBRARY_SELECT,-1);
        else if (down & KEY_B) app_do(ACT_LIBRARY_BACK,0);
        else if (down & KEY_START) app_do(ACT_LIBRARY_KEY,CAP_OK);
        else if (down & KEY_X) app_do(ACT_LIBRARY_KEY,CAP_LANGUAGE);
        else if (rep & KEY_Y) app_do(ACT_LIBRARY_KEY,CAP_DEL);
        else if (rep & KEY_L) app_do(ACT_LIBRARY_KEY,CAP_LEFT);
        else if (rep & KEY_R) app_do(ACT_LIBRARY_KEY,CAP_RIGHT);
        return;
    }
    if (m->mode == MODE_LIBRARY)
    {
        if (rep & KEY_LEFT) app_do(ACT_LIBRARY_X,-1);
        if (rep & KEY_RIGHT) app_do(ACT_LIBRARY_X,1);
        if (rep & KEY_UP) app_do(ACT_LIBRARY_Y,-1);
        if (rep & KEY_DOWN) app_do(ACT_LIBRARY_Y,1);
        if (down & KEY_A) app_do(ACT_LIBRARY_SELECT,-1);
        if (down & KEY_B) app_do(ACT_LIBRARY_BACK,0);
        if (down & KEY_X) app_do(ACT_MENU,1);
        if (down & KEY_Y) app_do(ACT_SEARCH,0);
        if (down & KEY_START) app_do(ACT_SHOW_SETTINGS,1);
        return;
    }
    if ((down & KEY_START) && !(held & KEY_SELECT)) { app_do(ACT_SHOW_SETTINGS, -1); return; }
    if (m->mode == MODE_PLAYER)
    {
        static const uint16_t keys[] = {KEY_A, KEY_B, KEY_X, KEY_Y, KEY_LEFT, KEY_RIGHT, KEY_UP, KEY_DOWN};
        for (int i = 0; i < 8; i++)
            if (down & keys[i])
            {
                play_binding(m, binding_action(&m->prefs, i));
                return;
            }
        return;
    }
    if (m->mode == MODE_SETTINGS && m->cycle_row >= 0)
    {
        int row = m->cycle_row * PREF_STRIDE;
        if (down & (KEY_B | KEY_Y)) app_do(ACT_CYCLE_OPEN, 0);
        else if (down & KEY_X) app_do(ACT_CYCLE_ALL, 0);
        else if (down & KEY_A) app_do(ACT_CYCLE_SET, row);
        else if (down & KEY_LEFT) app_do(ACT_CYCLE_SET, row + 1);
        else if (down & KEY_RIGHT) app_do(ACT_CYCLE_SET, row + 2);
        else if (rep & KEY_UP) app_do(ACT_CYCLE_MOVE, -1);
        else if (rep & KEY_DOWN) app_do(ACT_CYCLE_MOVE, 1);
        return;
    }
    if (m->mode == MODE_SETTINGS && m->bind_slot >= 0)
    {
        if (down & KEY_B) app_do(ACT_BIND_BACK, 0);
        else if (down & KEY_X) app_do(ACT_BIND_RESET, 0);
        else if (down & KEY_A) app_do(m->bind_choice >= 0 ? ACT_BIND_APPLY : ACT_BIND_CHOOSE, -1);
        else if (rep & KEY_UP) app_do(ACT_BIND_MOVE, -4);
        else if (rep & KEY_DOWN) app_do(ACT_BIND_MOVE, 4);
        else if (rep & KEY_LEFT) app_do(ACT_BIND_MOVE, -1);
        else if (rep & KEY_RIGHT) app_do(ACT_BIND_MOVE, 1);
        return;
    }
    if ((down & KEY_X) && m->mode != MODE_SETTINGS)
    {
        if (m->queue_edit) app_do(ACT_QUEUE_EDIT, 0);
        else app_do(ACT_MENU, 1);
        return;
    }
    if (down & KEY_Y)
    {
        if (m->mode == MODE_SETTINGS && m->settings_page == PAGE_DISPLAY && m->theme_cursor < 0)
            app_do(ACT_CYCLE_OPEN, 1);
        else if (m->mode == MODE_SETTINGS && m->eq_page) app_do(ACT_TONE_STEP, 1);
        else if (!m->queue_edit) y_tap(m);
        return;
    }
    if (m->mode == MODE_SETTINGS && m->theme_cursor >= 0)
    {
        if (down & (KEY_B | KEY_X)) app_do(ACT_THEME_PICKER, 0);
        else if (down & KEY_A) app_do(ACT_THEME, m->theme_cursor);
        else if (rep & KEY_UP) app_do(ACT_THEME_MOVE, -3);
        else if (rep & KEY_DOWN) app_do(ACT_THEME_MOVE, 3);
        else if (rep & KEY_LEFT) app_do(ACT_THEME_MOVE, -1);
        else if (rep & KEY_RIGHT) app_do(ACT_THEME_MOVE, 1);
    }
    else if (m->mode == MODE_SETTINGS && m->eq_page)
    {
        // Equalizer: left/right pick a band, up/down move it, A on/off,
        // X the next preset, Y the next sound mode, B back to the settings.
        if (rep & KEY_LEFT) app_do(ACT_EQ_SELECT, m->eq_sel > 0 ? m->eq_sel - 1 : 0);
        if (rep & KEY_RIGHT) app_do(ACT_EQ_SELECT, m->eq_sel < 9 ? m->eq_sel + 1 : 9);
        if (rep & KEY_UP) app_do(ACT_EQ_NUDGE, 1);
        if (rep & KEY_DOWN) app_do(ACT_EQ_NUDGE, -1);
        if (down & KEY_A) app_do(ACT_EQ_ON, !m->eq_on);
        if (down & KEY_X) app_do(ACT_EQ_PRESET_STEP, 1);
        if (down & KEY_B) app_do(ACT_EQ_PAGE, 0);
    }
    else if (m->mode == MODE_SETTINGS)
    {
        if (rep & KEY_UP) app_do(ACT_SETTINGS_MOVE, -1);
        if (rep & KEY_DOWN) app_do(ACT_SETTINGS_MOVE, 1);
        if (down & KEY_LEFT) app_do(ACT_SETTINGS_STEP, -1);
        else if (down & KEY_RIGHT) app_do(ACT_SETTINGS_STEP, 1);
        else if (down & KEY_A) app_do(ACT_SETTINGS_STEP, 0);
        else if (down & KEY_X) app_do(ACT_SETTINGS_PAGE, (m->settings_page + 1) % PAGE_COUNT);
        else if (down & KEY_B) app_do(m->settings_page ? ACT_SETTINGS_PAGE : ACT_SHOW_SETTINGS, 0);
    }
    else if (m->mode == MODE_QUEUE)
    {
        int page = ui_list_page();
        if (rep & KEY_UP) app_do(ACT_QUEUE_MOVE, -1);
        if (rep & KEY_DOWN) app_do(ACT_QUEUE_MOVE, 1);
        if (rep & KEY_LEFT) app_do(ACT_QUEUE_MOVE, -page);
        if (rep & KEY_RIGHT) app_do(ACT_QUEUE_MOVE, page);
        if (down & KEY_A) app_do(ACT_QUEUE_PLAY, -1);
        if (down & KEY_B) app_do(m->queue_edit ? ACT_QUEUE_EDIT : ACT_SHOW_PLAYER, 0);
    }
    else
    {
        // Rows: up/down one entry, left/right a page. Cover flow: left/right
        // one cover, up/down five.
        int page = ui_list_page();
        int step_ud = m->list_flow ? page : 1, step_lr = m->list_flow ? 1 : page;
        if (rep & KEY_UP) app_do(ACT_LIST_MOVE, -step_ud);
        if (rep & KEY_DOWN) app_do(ACT_LIST_MOVE, step_ud);
        if (rep & KEY_LEFT) app_do(ACT_LIST_MOVE, -step_lr);
        if (rep & KEY_RIGHT) app_do(ACT_LIST_MOVE, step_lr);
        if (down & KEY_A) app_do(ACT_LIST_OPEN, -1);
        if (down & KEY_B) app_do(ACT_LIST_UP, 0);
    }
}

void app_controls(const app_model_t *m, uint32_t down, uint32_t held, uint32_t up, uint32_t rep)
{
    // A physical key takes precedence over a simultaneous stylus release.
    // Never apply a drag to the stale model after navigating or locking.
    bool keys = ((down | rep) & ~KEY_TOUCH) || (up & (KEY_L | KEY_R | KEY_SELECT));
    if (keys) ui_cancel_touch();
    bool select = ((down | held | up) & KEY_SELECT) != 0;
    // A tap on the keyboard is a key, not a request to cancel loading.
    bool cancel = player_loading() && (down & (KEY_B | (typing(m) ? 0 : KEY_TOUCH)));
    bool closed_lock = m->prefs.lid_lock && (held & KEY_LID);
    bool viewer = m->mode == MODE_READER || m->mode == MODE_MOVIE || m->mode == MODE_STUDIO;
#ifdef MUSIC_WIFI
    viewer |= pc_visible();
#endif
    if (handle_shoulder(m, down, held, up, viewer || typing(m) || select || m->locked || closed_lock || cancel)) return;
    if (closed_lock) { handle_select(0, 0, 0, true); return; }
    if (m->saver && (down & ~(KEY_LID | KEY_L | KEY_R)))
    {
        if ((down & KEY_X) && !m->locked && m->prefs.saver)
        {
            app_do(ACT_SAVER, SAVER_OFF);
            return;
        }
        app_do(ACT_WAKE, 0);
        return;
    }
    if (select)
    {
        // Check the lock in this input snapshot. Unlocking while both keys
        // are down must not close the app on the following frame.
        unsigned chord = KEY_START | KEY_SELECT;
        if (!m->locked && (down & chord) && (held & chord) == chord)
            app_do(ACT_EXIT, 0);
        else
            handle_select(down, held, up, false);
        return;
    }
    if (m->locked) return;
    if (cancel)
    {
        player_cancel_load();
        ui_cancel_touch();
        return;
    }
    if (!m->screens_visible)
    {
#ifdef MUSIC_USB
        // In the pocket a session keeps its two shoulder keys, like the
        // player does. The lid lock has already turned them down above.
        if ((held & KEY_LID) && pc_visible() && pico_usb_busy())
        {
            pico_usb_input(down & (KEY_L | KEY_R), 0);
            return;
        }
        // The PC sleeps and the DSi with it: every key wakes the screens, and
        // START may wake the PC as well.
        if (pico_usb_resting() && !(held & KEY_LID) && (down & ~KEY_LID))
        {
            app_do(ACT_WAKE, 0);
            pico_usb_input(down & KEY_START, 0);
            return;
        }
#endif
        if (!(held & KEY_LID) && (down & ~(KEY_L | KEY_R | KEY_LID))) app_do(ACT_WAKE, 0);
        return;
    }
#ifdef MUSIC_WIFI
#ifdef MUSIC_USB
    if (m->mode == MODE_PLAYER && m->pc && pc_desk_on()) { ui_pc_page(m, down, held, up, rep); return; }
#endif
    if (pc_visible() && m->mode != MODE_STUDIO) { pc_input(down,rep); return; }
#endif
    if (m->mode == MODE_STUDIO)
    {
        studio_input(m, down, held, up, rep);
        if (studio_done()) app_do(ACT_STUDIO_CLOSE, 0);
        return;
    }
    if (keys)
        handle_keys(m, down, held, rep);
    else if ((down | held | up) & KEY_TOUCH)
    {
        app_action_t a = ui_touch(m, down, held, up);
        app_do(a.act, a.arg);
    }
}
