#include "knob.h"

// A press at the very end would not move the level, and not be seen.
static uint8_t below_end(uint8_t level) { return level<KNOB_FULL?level:KNOB_FULL-1; }

static void put_back(knob_t *k)
{
    knob_write(KNOB_LEVEL,k->rest);
    k->settling=true;
    k->wait=0;
}

bool knob_open(knob_t *k)
{
    uint8_t blank,level;
    *k=(knob_t){0};
    if (!knob_read(KNOB_BLANK,&blank) || blank!=0x5a ||
        !knob_read(KNOB_LEVEL,&level) || level>KNOB_FULL) return false;
    k->on=true;
    k->start=level;
    k->rest=below_end(level);
    if (k->rest!=level) put_back(k);
    return true;
}

int knob_look(knob_t *k,bool top)
{
    uint8_t level;
    if (!k->on) return 0;
    if (!knob_read(KNOB_LEVEL,&level) || level>KNOB_FULL)
    {
        if (++k->bad>=8) k->on=false;       // leave the buttons alone
        return 0;
    }
    k->bad=0;
    if (k->settling)
    {
        if (level==k->rest) k->settling=false;
        else if (++k->wait%4==0)
        {
            // Written over by a press at the same moment, or not taken at all.
            if (k->wait<16) knob_write(KNOB_LEVEL,k->rest);
            else k->on=false;
        }
        return 0;
    }
    if (level==k->rest) return 0;
    int way=level>k->rest?1:-1;
    if (way>0 && (top || !k->rest))
    {
        k->moved=true;
        k->rest=below_end(level);
        if (k->rest!=level) put_back(k);
        return 0;
    }
    put_back(k);
    return way;
}

void knob_close(knob_t *k)
{
    if (!k->on) return;
    uint8_t level=k->moved?k->rest:k->start;
    if (level!=k->rest || k->settling) knob_write(KNOB_LEVEL,level);
    k->on=false;
}
