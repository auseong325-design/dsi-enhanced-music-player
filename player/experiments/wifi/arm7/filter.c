// DSWiFi 0.4.2 matches a second scan result by BSSID alone at join time.
// Filter before the shared list is updated as well as at ARM9 selection.
#include <nds.h>
#include <dswifi7.h>
#include <dswifi_common.h>
#include "policy.h"

#if DSWIFI_MAJOR != 0 || DSWIFI_MINOR != 4 || DSWIFI_REVISION != 2
#error Review Wifi_AccessPointAdd ABI and scan paths before updating DSWiFi
#endif

#define AP_ARGS const void *bssid, const void *sa, const uint8_t *ssid, size_t len, \
    u32 channel, int rssi, Wifi_ApSecurityType sec, Wifi_ApCryptType group, \
    Wifi_ApCryptType pair, Wifi_ApAuthType auth, bool compatible, Wifi_NintendoVendorInfo *vendor

void __real_Wifi_AccessPointAdd(AP_ARGS);

void __wrap_Wifi_AccessPointAdd(AP_ARGS)
{
    if (!ssid || !len || len>32 || !compatible || vendor || !media_wpa2(sec,group,pair,auth))
        return;
    __real_Wifi_AccessPointAdd(bssid,sa,ssid,len,channel,rssi,sec,group,pair,auth,compatible,vendor);
}

// The SDK zero-initializes its configuration list, loads NTR slots 1–3,
// then appends TWL slots 4–6. Its lookup uses the first matching SSID.
// Skip legacy records so a same-name WEP profile cannot shadow the TWL one.
void __wrap_Wifi_NTR_GetWfcSettings(void)
{
}
