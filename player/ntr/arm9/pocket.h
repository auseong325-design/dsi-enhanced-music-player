#pragma once
#include "ui.h"
#include <stdbool.h>
void themes_init(bool card);
void theme_select(void (*pump)(void));
int theme_count(void);
const char *theme_title(void);
const uint16_t *theme_colors(void);
void pocket_load(void);
bool pocket_save(void);
void pocket_book(const char *path);
void pocket_leave(void);
void pocket_mark(bool recall);
void pocket_visual(void);
void pocket_start(void);
void pocket_saver(void);
void pocket_slides(void);
bool pocket_step(uint32_t t);
int pocket_search(void);
int pocket_key(unsigned down,unsigned repeat,int x,int y);
void pocket_spectrum(const int16_t *lr);
extern bool slides;
extern uint8_t saver, visual, start_quiet;
extern uint8_t levels[16];
