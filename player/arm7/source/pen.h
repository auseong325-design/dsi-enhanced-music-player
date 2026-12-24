#ifndef MUSIC_PEN_H
#define MUSIC_PEN_H
void pen_init(void);
void pen_input(void);         // every VBlank, in place of inputGetAndSend()
#endif
