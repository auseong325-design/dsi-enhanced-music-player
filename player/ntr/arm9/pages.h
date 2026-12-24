#pragma once
#include "ui.h"
#include "player.h"
extern ui_page_t page;
void pages_init(void (*service)(void));
bool pages_open(const char *path,int kind);
void pages_close(void);
void film_stop(void);
bool film_frame(const pl_now_t *now,void (*pump)(void));
bool pages_cover(const pl_now_t *now);
const uint16_t *pages_art(uint32_t serial);
bool pages_animate(uint32_t t);
// A JPEG file fitted into w x h pixels.
bool pages_jpeg(const char *path,uint16_t *px,int w,int h);
void pages_service(void);
void pages_turn(int delta);
void pages_words(const pl_now_t *now);
bool pages_sync(const pl_now_t *now);
