#ifndef MUSIC_MOVIE_H
#define MUSIC_MOVIE_H
#include "view_stream.h"

enum { MOV_TOGGLE, MOV_BACK, MOV_FORWARD, MOV_RESTART, MOV_SEEK = 1000 };
typedef struct {
    view_image_t image;
    uint32_t ms, duration, rate, scale, shown, skipped;
    bool forced, silent_fallback, vp8, y4m;
    bool paused, ended, error, sound, raw, mp3, m4v, aac, avc, mpeg1, mpeg2, mp2, opus, vorbis;
} movie_t;

const movie_t *movie_state(void);
enum movie_mode { MOVIE_NORMAL, MOVIE_FORCE, MOVIE_NO_SOUND };
const char *movie_force(const char *path, void (*pump)(void), bool video_only);
const char *movie_open(const char *path, void (*pump)(void));
void movie_move(int action);
void movie_pause(void);
void movie_tick(void);
void movie_prepare(void);
void movie_close(void);
#endif
