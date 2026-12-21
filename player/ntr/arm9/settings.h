// Persistent DS player settings and resume point.
//
// Stored in fat:/_dsmusic/settings.bin (the DSi player uses _dsimusic; the
// two never share a file). The file holds two copies of the fixed-size
// record, 1024 bytes apart, and every save rewrites the older one in place:
// no clusters are allocated after the second save, and a write cut short by
// power loss leaves the previous record intact. A torn or foreign copy
// fails the checksum and is ignored, never "repaired".
//
// Resume point: the folder of the queue and the entry name, 256 bytes each,
// as long as both fit. Only when one of them is longer (nested folders with
// Korean names, a favourite deep in the card) the same 512 bytes hold the
// two joined as one path, and resume_list says so. The record keeps its
// size and offsets either way. A build from before the joined form does not
// accept such a copy and loads the other one.
#ifndef NTR_SETTINGS_H__
#define NTR_SETTINGS_H__

#include <stdbool.h>
#include <stdint.h>

#define SETTINGS_DIR    "fat:/_dsmusic"
#define SETTINGS_FILE   SETTINGS_DIR "/settings.bin"
#define FAVORITES_FILE  SETTINGS_DIR "/favorites.txt"

enum { RESUME_OFF = 0, RESUME_PAUSED, RESUME_PLAY, RESUME_MODES };
enum { LID_KEEP_PLAYING = 0, LID_PAUSE_SLEEP, LID_MODES };
enum { SOUND_RESAMPLE = 0, SOUND_DIRECT, SOUND_MODES };
enum { SCREEN_OFF_NEVER = 0, SCREEN_OFF_30S, SCREEN_OFF_1M, SCREEN_OFF_3M, SCREEN_OFF_MODES };
// resume_list. The *_LONG forms are written only when the split form cannot
// hold the point.
enum { RESUME_LIST_FOLDER = 0, RESUME_LIST_FAVORITES, RESUME_LIST_FOLDER_LONG,
       RESUME_LIST_FAVORITES_LONG, RESUME_LISTS };
#define RESUME_PATH_MAX 511     // longest folder + name the browser lists and the player opens

typedef struct {
    uint32_t magic;
    uint16_t version, size;
    uint8_t volume;         // 0..31
    uint8_t repeat;         // UI_REPEAT_*
    uint8_t shuffle;
    uint8_t palette;
    uint8_t english;
    uint8_t resume;         // RESUME_*
    uint8_t lid;            // LID_*
    uint8_t sound;          // SOUND_*
    uint8_t screen_off;     // SCREEN_OFF_*
    uint8_t resume_list;    // RESUME_LIST_*
    uint16_t sequence;      // save counter: the newer valid copy wins
    uint32_t resume_ms;
    union {
        struct {
            char resume_dir[256];   // folder of the queue ("fat:/Music/")
            char resume_name[256];  // entry name in that list
        };
        char resume_path[512];      // *_LONG: folder and name as one path
    };
    uint32_t check;
} settings_t;

extern settings_t settings;

// The resume point. Use these, not the fields: they know both forms.
//
// settings_resume_set() stores the queue folder 'dir' (below the card root,
// with its trailing '/') and the entry 'name' in it; a name with a '/' is a
// favourite (a path below the root, 'dir' is the root). Nothing is cut: a
// pair that is not a well-formed path below the card root of at most
// RESUME_PATH_MAX bytes is refused, and then no point is stored at all, so
// an earlier track can never come back in its place. Returns false then.
// 'dir' and 'name' must not be text of settings_resume_get().
bool settings_resume_set(const char *dir, const char *name, uint32_t ms);
// The stored point, checked the same way whichever build or damage wrote
// it. 'dir' (text valid until the next call) is the folder with its
// trailing '/', 'name' points into the record. False if there is none or it
// is not usable; the other settings do not depend on it.
bool settings_resume_get(const char **dir, const char **name, bool *favorites);
void settings_resume_clear(void);

// Defaults, then the newest valid stored record. Never writes.
void settings_load(void);
// Writes when the record changed since the last load/save. Returns false on
// a write error (read-only card); the player keeps running either way.
bool settings_save(void);
bool settings_dirty(void);
// Creates SETTINGS_DIR if missing. False if the card is read-only.
bool settings_dir(void);

#endif // NTR_SETTINGS_H__
