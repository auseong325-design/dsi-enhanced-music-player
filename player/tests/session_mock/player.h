#pragma once
#include <stdbool.h>
#include <stdint.h>
typedef enum { REPEAT_OFF, REPEAT_ALL, REPEAT_ONE, REPEAT_COUNT } repeat_t;
typedef struct { bool valid; const char *path; } now_playing_t;
void player_now(now_playing_t *np);
bool player_borrow_output(void);
void player_return_output(void);
bool player_reopen(bool restart_output);
void player_set_repeat(repeat_t r);
repeat_t player_get_repeat(void);
void decoder_cache_only(const char *path, uint8_t *bytes, long size);
