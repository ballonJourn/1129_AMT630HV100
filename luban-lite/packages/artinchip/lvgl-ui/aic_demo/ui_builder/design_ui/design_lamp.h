#ifndef DESIGN_LAMP_H
#define DESIGN_LAMP_H

#include <stdint.h>
#include <stdbool.h>

/* 指示灯显隐的判断（纯函数，主机上可单测）。
 *   selfcheck  自检期间：全部点亮一下（灯检）
 *   state      灯的数据值：> 0 才算亮。
 * 注意不能用 "!= 0"：数据缺失时 vehicle_get_data_signal_lamp() 返回 VEH_INVALID_VALUE（INT32_MIN，不为 0），
 * 用 "!= 0" 会让所有没有数据的灯一上电就全亮。 */
static inline bool design_lamp_lit(bool selfcheck, int32_t state)
{
    return selfcheck || state > 0;
}

#endif
