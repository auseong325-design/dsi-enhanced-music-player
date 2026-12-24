// The volume buttons in a linked session against a power chip that moves its
// level by itself, repeats a held button and may take a write late or never.
#include <assert.h>
#include <stdio.h>
#include <stdlib.h>
#include "knob.h"

enum { STEP=5 };
static struct { int level,blank,late,due; bool deaf,dead; unsigned writes; } chip;

bool knob_read(uint8_t reg,uint8_t *value)
{
    if (chip.dead) { *value=0xff; return true; }
    *value=(uint8_t)(reg==KNOB_LEVEL?chip.level:chip.blank);
    return true;
}
static int pending=-1;
bool knob_write(uint8_t reg,uint8_t value)
{
    assert(reg==KNOB_LEVEL && value<=KNOB_FULL);
    chip.writes++;
    if (chip.deaf) return false;
    if (chip.late) { pending=value; chip.due=chip.late; }
    else chip.level=value;
    return true;
}
static void press(int way)
{
    chip.level+=way*STEP;
    if (chip.level>KNOB_FULL) chip.level=KNOB_FULL;
    if (chip.level<0) chip.level=0;
}
static int looks(knob_t *k,int n,bool top)
{
    int sum=0;
    while (n--)
    {
        if (pending>=0 && --chip.due<=0) { chip.level=pending; pending=-1; }
        sum+=knob_look(k,top);
    }
    return sum;
}
static void begin(knob_t *k,int level,int late)
{
    chip=(typeof(chip)){.level=level,.blank=0x5a,.late=late};
    pending=-1;
    assert(knob_open(k));
}

int main(void)
{
    knob_t k;
    for (int late=0;late<4;late++)
        for (int level=0;level<=KNOB_FULL;level++)
        {
            // Every press counts once, and the amplifier ends where it was.
            begin(&k,level,late);
            assert(!looks(&k,20,false));
            for (int n=0;n<40;n++)
            {
                int way=rand()&1?1:-1,before=chip.level;
                press(way);
                int got=looks(&k,5,false);      // held: six a second
                if (level) assert(got==way && chip.level==before);
                else assert(got==(chip.level==before && before?way:0) || !before);
            }
            looks(&k,10,false);
            knob_close(&k);
            looks(&k,6,false);
            if (level) assert(chip.level==level);
        }
    // The PC is at its maximum: the amplifier takes over, and keeps it.
    begin(&k,12,0);
    press(1);
    assert(!looks(&k,5,true) && chip.level==17);
    press(1); looks(&k,5,true); press(1); looks(&k,5,true); press(1); looks(&k,5,true);
    assert(chip.level==KNOB_FULL-1);            // the next press is still seen
    press(-1);
    assert(looks(&k,5,false)==-1 && chip.level==KNOB_FULL-1);
    knob_close(&k);
    assert(chip.level==KNOB_FULL-1);
    // Silent before the session: louder has to be heard at once.
    begin(&k,0,0);
    press(1);
    assert(!looks(&k,5,false) && chip.level==STEP);
    // Nothing is written to anything else than a DSi, or to a level that rests.
    chip=(typeof(chip)){.level=20,.blank=0xff};
    assert(!knob_open(&k) && !looks(&k,5,false));
    knob_close(&k);
    assert(!chip.writes);
    chip=(typeof(chip)){.level=0x5a,.blank=0x5a};
    assert(!knob_open(&k) && !chip.writes);
    begin(&k,20,0);
    looks(&k,1000,false);
    knob_close(&k);
    assert(!chip.writes && chip.level==20);
    // A chip that takes no writes, and one that stops answering.
    begin(&k,20,0);
    chip.deaf=true;
    press(1);
    assert(looks(&k,40,false)==1 && !k.on && chip.writes==4 && chip.level==25);
    begin(&k,20,0);
    chip.dead=true;
    assert(!looks(&k,40,false) && !k.on && !chip.writes);
    puts("USB knob PASS: one key for each press at all 32 levels, late writes, maximum, silence, foreign and dead chips");
    return 0;
}
