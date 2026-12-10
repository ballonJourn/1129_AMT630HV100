#include <stdio.h>
#include "../../../../../kernel/rt-thread/components/drivers/wlan/wlan_ap_channel.h"

int main(void)
{
    int c;

    printf("default %d %d %d\n", RT_WLAN_AP_DEFAULT_CHANNEL,
           rt_wlan_ap_channel_is_valid(RT_WLAN_AP_DEFAULT_CHANNEL), rt_wlan_ap_channel_is_5g(RT_WLAN_AP_DEFAULT_CHANNEL));
    for (c = -3; c <= 300; c++)
        printf("%d %d %d\n", c, rt_wlan_ap_channel_is_valid(c), rt_wlan_ap_channel_is_5g(c));
    return 0;
}
