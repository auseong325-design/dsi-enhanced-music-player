// A strict reader of what the linked speaker tells a host. It follows the
// USB 2.0, Audio 1.0 and HID 1.11 tables and shares nothing with uac.c.
#ifndef TEST_DESCRIPTORS_H
#define TEST_DESCRIPTORS_H
#include <assert.h>
#include <stdbool.h>
#include <stdint.h>
#include <string.h>

typedef struct {
    unsigned total, interfaces, attributes, power;
    unsigned audio, streaming, remote;      // interface numbers
    unsigned sound, sound_size;             // the endpoint of the PC's sound
    unsigned keys, keys_size, keys_every;
    unsigned unit;                          // Feature Unit ID
    bool mute, volume;
    unsigned rate, channels, bits;
    unsigned report_size;
} device_t;

static inline unsigned le16(const uint8_t *p) { return p[0]|(unsigned)p[1]<<8; }

static inline device_t read_configuration(const uint8_t *p,unsigned size)
{
    device_t v={0};
    assert(size>=9 && p[0]==9 && p[1]==2 && le16(p+2)==size && p[5]==1);
    v.total=size;
    v.interfaces=p[4];
    v.attributes=p[7];
    v.power=p[8]*2u;
    assert((p[7]&0x9f)==0x80);              // reserved bits
    unsigned n=9;
    int number=-1,alternate=-1,class=-1,sub=-1;
    unsigned left=0,seen=0;                 // endpoints this setting still owes
    unsigned ac_left=0,entity_type[256]={0},entity_source[256]={0},entities=0;
    unsigned last_link=0,settings[16]={0};
    bool ac_header=false,formatted=false,wants_class_endpoint=false;
    while (n<size)
    {
        const uint8_t *d=p+n;
        assert(d[0]>=2 && n+d[0]<=size);
        if (d[1]!=0x25) assert(!wants_class_endpoint);
        if (d[1]!=0x24 && ac_header) assert(!ac_left);
        switch (d[1])
        {
        case 4:
            assert(d[0]==9 && !left);
            // Numbers run from zero without a gap, settings likewise.
            if (d[3]) assert(d[2]==number && d[3]==alternate+1);
            else assert(d[2]==number+1);
            number=d[2]; alternate=d[3]; left=d[4]; class=d[5]; sub=d[6];
            assert((unsigned)number<v.interfaces);
            settings[number]++;
            formatted=false;
            if (class==1 && sub==1) { v.audio=(unsigned)number; assert(!d[4] && !d[7]); }
            else if (class==1 && sub==2) { v.streaming=(unsigned)number; assert(d[4]==(d[3]?1:0) && !d[7]); }
            else if (class==3) { v.remote=(unsigned)number; assert(!d[3] && !sub && !d[7] && d[4]==1); }
            else assert(!"unknown interface class");
            break;
        case 0x24:
            if (class==1 && sub==1)
            {
                if (d[2]==1)
                {
                    assert(!ac_header && d[0]==8+d[7] && le16(d+3)==0x100 && d[7]==1);
                    ac_header=true;
                    ac_left=le16(d+5)-d[0];
                    assert(d[8]==1);        // the streaming interface follows
                    break;
                }
                assert(ac_header && ac_left>=d[0]);
                ac_left-=d[0];
                unsigned id=d[3];
                assert(id && !entity_type[id]);
                entity_type[id]=d[2];
                entities++;
                if (d[2]==2)
                {
                    assert(d[0]==12 && le16(d+4)==0x101 && !d[6]);      // USB streaming
                    v.channels=d[7];
                    assert(d[7]==2 && le16(d+8)==3);
                }
                else if (d[2]==3)
                {
                    assert(d[0]==9 && (le16(d+4)&0xff00)==0x300 && !d[6]);
                    entity_source[id]=d[7];
                }
                else if (d[2]==6)
                {
                    assert(d[5]==1 && d[0]==7+(v.channels+1)*d[5]);
                    entity_source[id]=d[4];
                    v.unit=id;
                    // Only the master channel: Windows has one slider.
                    v.mute=d[6]&1; v.volume=d[6]&2;
                    assert(!(d[6]&~3u));
                    for (unsigned c=1;c<=v.channels;c++) assert(!d[6+c]);
                    assert(!d[7+v.channels]);
                }
                else assert(!"unknown audio unit");
            }
            else
            {
                assert(class==1 && sub==2 && alternate>0);
                if (d[2]==1)
                {
                    assert(d[0]==7 && d[4]<=1 && le16(d+5)==1);         // PCM
                    last_link=d[3];
                    assert(entity_type[last_link]==2);
                }
                else
                {
                    assert(d[2]==2 && last_link && d[0]==8+3*d[7] && d[3]==1 && d[7]==1);
                    assert(d[4]==v.channels && d[5]*8==d[6]);
                    v.bits=d[6];
                    v.rate=d[8]|(unsigned)d[9]<<8|(unsigned)d[10]<<16;
                    formatted=true;
                }
            }
            break;
        case 0x21:
            assert(class==3 && d[0]==9 && le16(d+2)>=0x100 && le16(d+2)<=0x111 && !d[4]);
            assert(d[5]==1 && d[6]==0x22 && !v.report_size);
            v.report_size=le16(d+7);
            assert(left==1);                // before the endpoint
            break;
        case 5:
        {
            assert(left);
            left--;
            unsigned bit=(d[2]&15u)+(d[2]&0x80?16:0);
            assert((d[2]&15) && !(d[2]&0x70) && !(seen&1u<<bit));
            seen|=1u<<bit;
            if (class==1)
            {
                assert(d[0]==9 && formatted && !(d[2]&0x80));
                assert(d[3]==0x0d && d[6]==1 && !d[7] && !d[8]);        // synchronous
                v.sound=d[2]; v.sound_size=le16(d+4);
                assert(v.sound_size==v.rate/1000*v.channels*v.bits/8);
                wants_class_endpoint=true;
            }
            else
            {
                assert(d[0]==7 && d[3]==3 && d[2]&0x80 && v.report_size);
                assert(le16(d+4) && le16(d+4)<=64 && d[6]);
                v.keys=d[2]; v.keys_size=le16(d+4); v.keys_every=d[6];
            }
            break;
        }
        case 0x25:
            assert(wants_class_endpoint && d[0]==7 && d[2]==1 && !d[3] && !d[4] && !le16(d+5));
            wants_class_endpoint=false;
            break;
        default:
            assert(!"unknown descriptor");
        }
        n+=d[0];
    }
    assert(n==size && !left && !wants_class_endpoint && ac_header && !ac_left);
    assert((unsigned)number+1==v.interfaces);
    for (unsigned i=0;i<v.interfaces;i++) assert(settings[i]==(i==v.streaming?2u:1u));
    // The sound goes in at the terminal, through the volume, to a speaker.
    unsigned speaker=0;
    for (unsigned i=1;i<256;i++) if (entity_type[i]==3) { assert(!speaker); speaker=i; }
    assert(entities==3 && speaker && entity_source[speaker]==v.unit && entity_type[v.unit]==6);
    assert(entity_type[entity_source[v.unit]]==2 && entity_source[v.unit]==last_link);
    return v;
}

// Short items of a report descriptor with one-bit controls. Returns the
// consumer usage of every bit, in order.
static inline unsigned read_report(const uint8_t *p,unsigned size,unsigned usage_of_bit[8])
{
    unsigned n=0,depth=0,page=0,usages[32],count=0,bits=0,fields=0;
    unsigned width=0,amount=0,collections=0;
    int low=-1,high=-1;
    while (n<size)
    {
        unsigned length=p[n]&3,tag=p[n]&0xfc,value=0;
        if (length==3) length=4;
        assert(p[n]!=0xfe && n+1+length<=size);
        for (unsigned i=0;i<length;i++) value|=(unsigned)p[n+1+i]<<8*i;
        switch (tag)
        {
        case 0x04: page=value; break;
        case 0x08: assert(count<32); usages[count++]=value; break;
        case 0x14: low=(int)value; break;
        case 0x24: high=(int)value; break;
        case 0x74: width=value; break;
        case 0x94: amount=value; break;
        case 0xa0: assert(value==1 && count==1 && usages[0]==1 && page==0x0c && !depth); depth++; collections++; count=0; break;
        case 0xc0: assert(depth && !length); depth--; count=0; break;
        case 0x80:
            assert(depth==1 && width==1 && amount);
            if (value&1) assert(!count);    // padding
            else
            {
                assert((value&7)==2 && count==amount && !low && high==1 && page==0x0c);
                for (unsigned i=0;i<count;i++) { assert(bits+i<8); usage_of_bit[bits+i]=usages[i]; }
            }
            bits+=width*amount;
            fields++;
            count=0;
            break;
        default: assert(!"unexpected item");      // also a report ID
        }
        n+=1+length;
    }
    assert(n==size && !depth && collections==1 && bits==8 && fields==2);
    return bits;
}

// The device with messages: two collections, three numbered reports. Bits of
// each report without its number, and the consumer usages of the first one.
static inline void read_reports(const uint8_t *p,unsigned size,unsigned usage_of_bit[8],unsigned bits[2][4])
{
    unsigned n=0,depth=0,page=0,usage=0,usages[32],count=0,width=0,amount=0,id=0,collections=0;
    unsigned used=0;                    // report numbers, each in one collection only
    int low=1,high=-1;
    memset(bits,0,sizeof(unsigned)*8);
    while (n<size)
    {
        unsigned length=p[n]&3,tag=p[n]&0xfc,value=0;
        if (length==3) length=4;
        assert(p[n]!=0xfe && n+1+length<=size);
        for (unsigned i=0;i<length;i++) value|=(unsigned)p[n+1+i]<<8*i;
        switch (tag)
        {
        case 0x04: page=value; break;
        case 0x08: assert(count<32); usages[count++]=usage=value; break;
        case 0x14: low=(int)value; break;
        case 0x24: high=(int)value; break;
        case 0x74: width=value; break;
        case 0x94: amount=value; break;
        case 0x84: id=value; assert(depth==1 && id>0 && id<4 && !(used&1u<<id)); used|=1u<<id; break;
        case 0xa0:
            assert(value==1 && count==1 && usage==1 && !depth && page==(collections?0xff44u:0x0cu));
            depth++; collections++; count=id=0;
            break;
        case 0xc0: assert(depth && !length); depth--; count=0; break;
        case 0x80: case 0x90:
        {
            assert(depth==1 && id && width && amount && !low);
            unsigned out=tag==0x90;
            if (id==1)
            {
                assert(!out && width==1 && high==1 && page==0x0c);
                if (value&1) assert(!count);
                else
                {
                    assert((value&7)==2 && count==amount);
                    for (unsigned i=0;i<count;i++) usage_of_bit[bits[0][1]+i]=usages[i];
                }
            }
            else assert(collections==2 && page==0xff44 && (value&7)==2 && width==8 && high==255 && count==1);
            bits[out][id]+=width*amount;
            count=0;
            break;
        }
        default: assert(!"unexpected item");
        }
        n+=1+length;
    }
    assert(n==size && !depth && collections==2 && used==14);
}
#endif
