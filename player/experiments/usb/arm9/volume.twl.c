// One owner of the volume, without a loop, a double step or a jump.
//
// The PC multiplies nothing: a device with a Feature Unit gets the samples at
// full scale and a number. So this volume is the only one in the chain, and
// it is what the slider of the PC shows, as long as the PC answers.
//
// A session starts at 25 %. Windows sends the volume it remembers as soon as
// it opens the device, and that may be anything. So the first values can only
// make it quieter. When the PC stands higher than the DSi afterwards, every
// step up on either side brings the DSi 5 % closer until both are level, and
// a step down lowers both in proportion.
#include <string.h>
#include "volume.h"

// 10^(-n/20), 0 to 60 dB.
static const uint16_t table[61]={
    32768,29205,26029,23198,20675,18427,16423,14637,13045,11627,
    10362, 9235, 8231, 7336, 6538, 5827, 5193, 4629, 4125, 3677,
     3277, 2920, 2603, 2320, 2068, 1843, 1642, 1464, 1305, 1163,
     1036,  924,  823,  734,  654,  583,  519,  463,  413,  368,
      328,  292,  260,  232,  207,  184,  164,  146,  130,  116,
      104,   92,   82,   73,   65,   58,   52,   46,   41,   37, 33
};

// The lowest value of the range is silence: that is where the slider ends.
int32_t volume_amplitude(int v)
{
    if (v<=USB_DB_MIN) return 0;
    if (v>=0) return VOLUME_FULL;
    unsigned n=(unsigned)-v>>8,part=(unsigned)-v&255;
    return (int32_t)((table[n]*(256-part)+table[n+1]*part+128)>>8);
}

static int32_t step(int32_t level,int up)
{
    // The next multiple of 5 %, also from a level in between.
    int n=up>0?(level*VOLUME_STEPS+VOLUME_FULL/8)/VOLUME_FULL+1:
              (level*VOLUME_STEPS+VOLUME_FULL*7/8)/VOLUME_FULL-1;
    if (n<0) n=0;
    if (n>VOLUME_STEPS) n=VOLUME_STEPS;
    return (n*VOLUME_FULL+VOLUME_STEPS/2)/VOLUME_STEPS;
}

static int32_t lesser(int32_t a,int32_t b) { return a<b?a:b; }

void volume_init(usb_volume_t *l,int32_t level)
{
    memset(l,0,sizeof(*l));
    l->level=l->heard=level;
    l->host=-1;
    l->fresh=true;
}

// The PC opens the device: until it is done it can only make it quieter.
static void window(usb_volume_t *l)
{
    if (!l->opening)
    {
        l->cap=l->level;
        l->cap_muted=l->muted;
    }
    l->opening=VOLUME_OPENING;
}

void volume_open(usb_volume_t *l)
{
    if (l->opened) return;
    l->opened=true;
    window(l);
}

static void own_steps(usb_volume_t *l,int n)
{
    for (;n>0;n--) l->level=step(l->level,1);
    for (;n<0;n++) l->level=step(l->level,-1);
}

static void set_volume(usb_volume_t *l,int32_t now)
{
    int32_t old=l->host;
    int asked=l->asked;
    l->host=now;
    l->asked=0;
    l->deaf=0;
    if (!asked && (l->fresh || l->opening))
    {
        if (l->fresh) window(l);
        l->fresh=false;
        l->late=0;
        l->level=lesser(l->cap,now);
        return;
    }
    l->fresh=false;
    // The answer to a key counts even when the PC had never set anything.
    int way=old>=0?(now>old)-(now<old):asked;
    if (!way) return;
    if (l->late && (l->late>0)==(way>0))
    {
        // The DSi has made this step already. Only down to where the PC is.
        l->late-=l->late>0?1:-1;
        l->level=lesser(l->level,now);
        return;
    }
    int32_t level=l->level;
    // While it opens the device, no more than a step, whatever it sends.
    bool behind=old<0 || level<old || (l->opening && way>0);
    if (!behind) l->level=now;
    else if (way<0)
        l->level=lesser(now,old>0?(int32_t)((int64_t)level*now/old):step(level,-1));
    else
    {
        int32_t next=step(level,1);
        if (old>0 && level<old)
        {
            int32_t same=(int32_t)((int64_t)level*now/old);
            if (same>next) next=same;
        }
        l->level=lesser(now,next);
    }
}

static void set_mute(usb_volume_t *l,bool now)
{
    bool repeated=l->known_mute && now==l->host_muted;
    bool asked=l->mutes!=0;
    bool first=!l->known_mute;
    l->known_mute=true;
    l->host_muted=now;
    l->mutes=0;
    l->mute_deaf=0;
    if (asked) l->muted=now;
    else if (first || l->opening) l->muted=(l->opening?l->cap_muted:l->muted) || now;
    else if (!repeated) l->muted=now;
}

// Nobody will answer any more: the DSi does what was asked for.
static void help_out(usb_volume_t *l)
{
    own_steps(l,l->asked);
    if (l->mutes&1) l->muted=!l->muted;
    l->asked=0;
    l->mutes=0;
}

void volume_report(usb_volume_t *l,uint32_t word)
{
    uint32_t old=l->word;
    l->word=word;
    l->ready=(word&USB_MIXER_READY)!=0;
    l->rouse=(word&USB_MIXER_ROUSE)!=0;
    if (USB_MIXER_LIFE(word)!=USB_MIXER_LIFE(old))
    {
        // A new configuration: what the PC sends next is what it remembers.
        help_out(l);
        l->fresh=true;
        l->known_mute=l->opened=false;
        l->host=-1;
        l->late=0;
        l->deaf=l->mute_deaf=l->opening=0;
    }
    if (!l->ready) help_out(l);
    bool level=USB_MIXER_LEVELS(word)!=USB_MIXER_LEVELS(old) && (word&USB_MIXER_SET);
    bool mute=USB_MIXER_MUTES(word)!=USB_MIXER_MUTES(old) && (word&USB_MIXER_MUTED);
    if (level) set_volume(l,volume_amplitude((int16_t)word));
    if (mute) set_mute(l,(word&USB_MIXER_MUTE)!=0);
}

unsigned volume_press(usb_volume_t *l,unsigned key)
{
    if (key==USB_KEY_MUTE)
    {
        // The PC is where the user wants it, or does not listen.
        if (!l->mutes && (!l->ready || l->mute_deaf>=VOLUME_DEAF ||
                          (l->known_mute && l->host_muted!=l->muted)))
        {
            l->muted=!l->muted;
            return 0;
        }
        if (!l->mutes) l->mute_wait=VOLUME_WAIT;
        if (l->mutes<255) l->mutes++;
        return key;
    }
    int way=key==USB_KEY_LOUDER?1:-1;
    // At the end of its range a PC has nothing to answer.
    bool end=l->host>=0 && !l->asked && (way>0?l->host>=VOLUME_FULL:l->host==0);
    if (!l->ready || l->deaf>=VOLUME_DEAF || end)
    {
        own_steps(l,way);
        return 0;
    }
    if (!l->asked) l->wait=VOLUME_WAIT;
    if (l->asked+way>=-VOLUME_STEPS && l->asked+way<=VOLUME_STEPS) l->asked=(int8_t)(l->asked+way);
    return key;
}

void volume_tick(usb_volume_t *l)
{
    if (l->opening) l->opening--;
    if (l->late && !--l->late_wait) l->late=0;
    if (l->asked && !--l->wait)
    {
        own_steps(l,l->asked);
        l->late=l->asked;
        l->late_wait=VOLUME_LATE;
        l->asked=0;
        l->deaf++;
    }
    if (l->mutes && !--l->mute_wait)
    {
        if (l->mutes&1) l->muted=!l->muted;
        l->mutes=0;
        l->mute_deaf++;
    }
    int32_t to=l->muted?0:l->level;
    l->heard=to>l->heard+VOLUME_RISE?l->heard+VOLUME_RISE:to;
}

uint16_t volume_gain(const usb_volume_t *l) { return (uint16_t)l->heard; }

unsigned volume_percent(const usb_volume_t *l)
{
    return (unsigned)(l->level*100+VOLUME_FULL/2)/VOLUME_FULL;
}
