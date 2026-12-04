#include "vehicle_modebar.h"

modebar_letter_e vehicle_modebar_active(int32_t gear, int32_t mode_index)
{
    if (gear == 3)                      /* GEAR_R */
        return MODEBAR_R;
    if (gear == 0 || gear == 1)         /* GEAR_P / GEAR_N */
        return MODEBAR_P;
    switch (mode_index) {
    case 0:  return MODEBAR_C;          /* MODE_NORMAL */
    case 1:  return MODEBAR_E;          /* MODE_ECO */
    case 2:  return MODEBAR_S;          /* MODE_SPORT */
    default: return MODEBAR_NONE;
    }
}
