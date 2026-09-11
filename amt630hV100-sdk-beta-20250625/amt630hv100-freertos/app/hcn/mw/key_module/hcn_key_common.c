/**
*
* @file hcn_key_common.c
*
* @brief This message displayed in Doxygen Files index
*
* @ingroup PackageName
* (note: this needs exactly one @defgroup somewhere)
*
* @date	2025/09/26 17:28
* @author och
*
*/

#include <stdio.h>
#include "hcn_key_common.h"
#include "log/hcn_log.h"
#include "vehicle_param/vehicle_param.h"

static key_event_cb_t key_event_cb = NULL;

int set_key_event_cb(key_event_cb_t event_cb) {
    if (!key_event_cb) {
        if (event_cb) {
            key_event_cb = event_cb;
            return 0;
        }
        return -1;
    } else
        return 1;
}

void send_key_event(uint8_t key_event) {
    if (key_event_cb) {
        key_event_cb(key_event);
    }
}

void hcn_key_common_emit_key_event(uint8_t key_id, uint8_t event, uint8_t value) {
    ///< 按键统一发射入口:LIN方向盘按键经 hcn_lin_key.c 到此;
    ///< UI订阅方案确定前仅落日志,接入时按键ID/事件按需映射 send_key_event
    hcn_log_debug("key emit: id=%d ev=%d val=%d\n", key_id, event, value);
}
