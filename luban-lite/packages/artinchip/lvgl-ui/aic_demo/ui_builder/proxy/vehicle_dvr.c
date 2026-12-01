#include "vehicle_dvr.h"
#include <string.h>

/* PLACEHOLDER：见头文件。 */

bool vehicle_dvr_get_state(vehicle_dvr_state_t *out)
{
    if (out)
        memset(out, 0, sizeof *out);
    return false;
}

int vehicle_dvr_take_photo(void)                        { return -1; }
int vehicle_dvr_record_toggle(void)                     { return -1; }
int vehicle_dvr_lock_toggle(void)                       { return -1; }
int vehicle_dvr_mic_toggle(void)                        { return -1; }
int vehicle_dvr_switch_camera(void)                     { return -1; }
int vehicle_dvr_enter_playback(void)                    { return -1; }
int vehicle_dvr_set_loop_minutes(uint16_t minutes)      { (void)minutes; return -1; }
