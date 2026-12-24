// Subtitles of a film from a file with the same name: SAMI (.smi), SubRip
// (.srt), SubStation Alpha (.ass, .ssa) and WebVTT (.vtt), in UTF-8, UTF-16,
// CP949 or Windows-1252.
#ifndef MUSIC_SUBTITLE_H
#define MUSIC_SUBTITLE_H
#include <stdbool.h>
#include <stdint.h>

enum { SUBTITLE_WIDTH = 236, SUBTITLE_ROWS = 2 };

// Looks for film.smi, film.ko.srt, film_eng.ass ... next to the film. False
// when there is none, it is damaged, too large or the opening was cancelled.
bool subtitle_open(const char *movie_path, void (*pump)(void));
void subtitle_close(void);

// What is shown at a film time, or -1. The number changes whenever the text
// does. Cheap enough for every frame while the time runs forward.
int subtitle_find(uint32_t ms);
// Its UTF-8 text: one or two lines with '\n' between them that fit the width.
// A longer cue is divided over its time. Valid until the next call.
const char *subtitle_text(int cue);
// Font (utext.h) and width of the lines. FONT_12 and SUBTITLE_WIDTH at first.
void subtitle_layout(int font, int width);

// Shows everything this much later (or earlier). Up to one minute in all.
void subtitle_shift(int ms);
int subtitle_offset(void);

// Languages of a SAMI file. The interface language is chosen first.
int subtitle_languages(void);
int subtitle_current(void);
const char *subtitle_language_name(int n);
void subtitle_language(int n);
#endif
