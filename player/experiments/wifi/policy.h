#ifndef MUSIC_WIFI_POLICY_H
#define MUSIC_WIFI_POLICY_H
#include <stdbool.h>
#include <stdint.h>

// DSi Internet Settings enrolls the AP, including when WPS push-button
// registration was used. WPS itself is not a traffic cipher.
static inline bool media_wpa2(unsigned security, unsigned group, unsigned pair, unsigned auth)
{
    return security==AP_SECURITY_WPA2 && group==AP_CRYPT_AES &&
           pair==AP_CRYPT_AES && auth==AP_AUTH_PSK;
}

static inline bool media_saved(const Wifi_AccessPoint *ap)
{
    unsigned need=WFLAG_APDATA_ACTIVE|WFLAG_APDATA_COMPATIBLE|WFLAG_APDATA_CONFIG_IN_WFC;
    return ap->ssid_len && ap->ssid_len<=32 && (ap->flags&need)==need &&
           !(ap->flags&(WFLAG_APDATA_WEP|WFLAG_APDATA_ADHOC|WFLAG_APDATA_NINTENDO_TAG)) &&
           media_wpa2(ap->security_type,ap->group_crypt_type,ap->pair_crypt_type,ap->auth_type);
}

static inline bool media_private(uint32_t address)
{
    return (address>>24)==10 || (address>>20)==0xac1 || (address>>16)==0xc0a8;
}

static inline bool media_lan(uint32_t self, uint32_t mask, uint32_t peer)
{
    uint32_t host=~mask;
    return media_private(self) && media_private(peer) && self!=peer &&
           host>=3 && host<=0xffffff && !(host&(host+1)) &&
           !((self^peer)&mask) && (peer&host) && (peer&host)!=host;
}
#endif
