// Sounds of the toys on the hardware channels 5 to 15. The player keeps 0 to
// 4, and its own samples never pass through here.
//
// The circuit steps through a sample without smoothing: only its own rate
// (47.6 kHz, timer 352) or a whole part of it adds no whistles. Clips are
// kept at those rates; a pitch other than 1 is for knocks and clicks, tones
// are made at their exact height (snd_tone, or one clip a note).
#ifndef TOY_SND_H
#define TOY_SND_H

#include <stdbool.h>
#include <stdint.h>

typedef struct { uint32_t at, size; uint16_t timer; uint8_t volume, loop; } clip_t;     // 4-bit ADPCM with its header
typedef struct { uint16_t first; uint8_t count, zero; } group_t;                        // takes of one sound
typedef struct { const clip_t *clip; const group_t *group; const uint8_t *sound; int clips, groups; } bank_t;

void snd_open(const bank_t *b, int wear);       // the bank stays with the caller until snd_quiet()
void snd_quiet(void);                           // all toy channels silent, at once
void snd_volume(float k);                       // of everything from now on, 0..1
void snd_tick(void);                            // 240 times a second

// group: an S_ number of the generated header. loud 0..1, pan -1..1.
void snd(int group, float loud, float pitch, float pan);        // a different take every time, a little higher or lower
void snd_exact(int group, int take, float loud, float pan);     // this take as it is: for notes
int snd_take(int group, int take, float loud, float pitch, float pan);  // the channel, for sounds that are stopped
void snd_in(int ticks, int group, float loud, float pitch, float pan);  // later: ticks of 1/240 s
void snd_stop(int channel);
void snd_level(int channel, float loud);

enum { SND_LOOPS = 4, SND_TONES = 2 };
void snd_loop(int slot, int group, float loud, float pitch);    // a sound that goes on; loud 0 ends it. Call it every frame
void snd_tone(int slot, float hz, float loud);  // a steady tone at an exact height; 0 ends it softly
extern unsigned snd_count;                      // started so far

#endif
