// Shared geometry and legends for the 256 px stylus keyboard.
// The visible caps are inset; the hit areas meet edge to edge.
#ifndef MUSIC_KEYCAPS_H
#define MUSIC_KEYCAPS_H

#include <stdbool.h>
#include <stdint.h>

enum { KBD_KO, KBD_EN, KBD_SYMBOL };
enum {
    CAP_SHIFT = 30, CAP_DEL = 38, CAP_LANGUAGE, CAP_SYMBOL,
    CAP_SPACE, CAP_LEFT, CAP_RIGHT, CAP_OK, CAP_COUNT
};
enum { CAP_HEADER = 22, CAP_INPUT_BOTTOM = 52, CAP_BACK_WIDTH = 54 };

typedef struct { int16_t x, y, w, h; } keycap_box_t;

static inline keycap_box_t keycap_box(int id)
{
    static const uint8_t tops[] = {52,76,103,130,158,191};
    static const uint8_t commands[] = {3,47,83,148,174,200,253};
    if ((unsigned)id >= CAP_COUNT) return (keycap_box_t){0,0,0,0};
    int row = id < CAP_LANGUAGE ? id / 10 : 4;
    int x, w;
    if (row < 3) { x=3+25*(id%10); w=25; }
    else if (row == 3)
    {
        x = id == CAP_SHIFT ? 3 : 40 + (id-31)*25;
        w = id == CAP_SHIFT ? 37 : id == CAP_DEL ? 38 : 25;
    }
    else
    {
        x=commands[id-CAP_LANGUAGE];
        w=commands[id-CAP_LANGUAGE+1]-x;
    }
    return (keycap_box_t){x,tops[row],w,tops[row+1]-tops[row]};
}

// The legends are also the exact UTF-8 text to commit for printable keys.
static inline const char *keycap_glyph(int page, bool shifted, int id)
{
    static const char *const number[2][10] = {
        {"1","2","3","4","5","6","7","8","9","0"},
        {"!","@","#","$","%","^","&","*","(",")"}
    };
    static const char *const korean[2][10] = {
        {"ㅂ","ㅈ","ㄷ","ㄱ","ㅅ","ㅛ","ㅕ","ㅑ","ㅐ","ㅔ"},
        {"ㅃ","ㅉ","ㄸ","ㄲ","ㅆ","ㅛ","ㅕ","ㅑ","ㅒ","ㅖ"}
    };
    static const char *const home[] = {
        "ㅁ","ㄴ","ㅇ","ㄹ","ㅎ","ㅗ","ㅓ","ㅏ","ㅣ",".",
        "", "ㅋ","ㅌ","ㅊ","ㅍ","ㅠ","ㅜ","ㅡ"
    };
    static const char roman[2][28][2] = {
        {"q","w","e","r","t","y","u","i","o","p","a","s","d","f","g","h","j","k","l",".","","z","x","c","v","b","n","m"},
        {"Q","W","E","R","T","Y","U","I","O","P","A","S","D","F","G","H","J","K","L",",","","Z","X","C","V","B","N","M"}
    };
    static const char *const marks[2][28] = {
        {"-","_","=","+","[","]","(",")","@","#","!","$","%","&","'","~",",",".",";","^","","{","}",":","/","?","*","·"},
        {"-","_","=","+","<",">","(",")","@","#","!","$","%","&","\"","~",",",".",";","^","","{","}","\\","|","?","*","·"}
    };
    if (id == CAP_SPACE) return " ";
    if (id < 0 || id >= CAP_DEL || id == CAP_SHIFT) return "";
    if (id < 10) return number[shifted][id];
    if (page == KBD_EN) return roman[shifted][id-10];
    if (page == KBD_SYMBOL) return marks[shifted][id-10];
    if (id < 20) return korean[shifted][id-10];
    return id == 29 && shifted ? "," : home[id-20];
}

#endif
