#ifndef __WLAN_AP_CHANNEL_H__
#define __WLAN_AP_CHANNEL_H__

#ifndef RT_WLAN_AP_DEFAULT_CHANNEL
#define RT_WLAN_AP_DEFAULT_CHANNEL 6
#endif

static inline int rt_wlan_ap_channel_is_valid(int channel)
{
    if (channel >= 1 && channel <= 13)
        return 1;
    switch (channel)
    {
    case 36: case 40: case 44: case 48:
    case 149: case 153: case 157: case 161: case 165:
        return 1;
    default:
        return 0;
    }
}

static inline int rt_wlan_ap_channel_is_5g(int channel)
{
    return channel >= 36;
}

#endif
