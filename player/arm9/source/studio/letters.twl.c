// Letters for the arrow keys (letters.h).
#include <nds.h>
#include "letters.h"

static bool on, used, pen;

void letters_pressed(uint32_t down)
{
    if (down) pen = down & KEY_TOUCH;
}

void letters_begin(void)
{
    on = !pen;
    used = false;
}

bool letters_input(editor_t *ed, const pad_t *p)
{
    const uint32_t shoulder = sp.left ? KEY_R : KEY_L, keys = KEY_LEFT | KEY_RIGHT | KEY_UP | KEY_DOWN | KEY_A;
    if (p->tap) on = false;
    if (p->down & shoulder) used = false;
    if ((p->held & shoulder) && ((p->down | p->rep) & ~shoulder)) used = true;     // it marks text
    if ((p->up & shoulder) && !used)
    {
        on = !on;
        toast(on ? TX("방향키로 글자를 골라요", "Arrows pick letters") : TX("방향키로 글 안에서 움직여요", "Arrows move in the text"));
        return true;
    }
    if (!on || (p->held & shoulder) || !((p->down | p->rep) & keys)) return false;
    pad_t rest = *p;
    rest.up &= ~(uint32_t)(KEY_L | KEY_R);
    const char *text = NULL;
    const int what = keys_input(&rest, &text);
    if (what != KEYS_NONE && !editor_key(ed, what, text) && what == KEYS_TEXT) toast(TX("더 쓸 자리가 없어요", "No room for more"));
    return true;
}
