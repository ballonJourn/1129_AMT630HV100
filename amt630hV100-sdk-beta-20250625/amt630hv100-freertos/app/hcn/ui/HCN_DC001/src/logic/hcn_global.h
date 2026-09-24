#ifndef _HCH_GLOBAL_H__
#define _HCH_GLOBAL_H__

#include <stdio.h>
#include <stdint.h>
#include <stdbool.h>
#include "awtk.h"

/* Task 16：truncate_utf8_string/gloabl_load_image（蓝牙消息截断/蓝牙封面图加载，
 * 唯一调用方 bluetooth_logic 已删）及其宏一并移除 */

#define KM_CONVERT_MILE (0.62137f)

ret_t global_data_init(const timer_info_t *info) ;

ret_t global_refresh_unit(uint8_t value) ;

ret_t global_refresh_language(uint8_t value) ;

ret_t global_refresh_display(uint8_t value) ;

void global_refresh_mileage();

#endif
