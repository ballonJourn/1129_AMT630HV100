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
#include "hcn_lin_key.h"
#include "log/hcn_log.h"
#include "vehicle_param/vehicle_param.h"

static key_event_cb_t key_event_cb = NULL;

#ifdef HCN_LIN_KEY_EVENT_ENABLE
/**
 * @brief LIN信号ID -> 统一按键事件(key_event_e)短/长按映射表
 * @note  覆盖全部21个SWB信号(18键+滚轮上滑/下滑/按压),
 *        短按/长按判定在 hcn_lin_key.c 完成,此处仅做事件映射
 */
typedef struct {
    uint8_t sig_id;    ///< LIN_SIG_xxx(hcn_lin_key.h)
    uint8_t short_ev;  ///< key_event_e 短按事件
    uint8_t long_ev;   ///< key_event_e 长按事件
} lin_key_ev_map_t;

static const lin_key_ev_map_t g_lin_key_ev_map[] = {
    { LIN_SIG_DIR_UP,        LIN_UP_KEY_SHORT_PR,        LIN_UP_KEY_LONG_PR        },
    { LIN_SIG_DIR_DOWN,      LIN_DOWN_KEY_SHORT_PR,      LIN_DOWN_KEY_LONG_PR      },
    { LIN_SIG_DIR_LEFT,      LIN_LEFT_KEY_SHORT_PR,      LIN_LEFT_KEY_LONG_PR      },
    { LIN_SIG_DIR_RIGHT,     LIN_RIGHT_KEY_SHORT_PR,     LIN_RIGHT_KEY_LONG_PR     },
    { LIN_SIG_CONFIRM,       LIN_CONFIRM_KEY_SHORT_PR,   LIN_CONFIRM_KEY_LONG_PR   },
    { LIN_SIG_PREV_TRACK,    LIN_PREV_KEY_SHORT_PR,      LIN_PREV_KEY_LONG_PR      },
    { LIN_SIG_PHONE_ANSWER,  LIN_ANS_KEY_SHORT_PR,       LIN_ANS_KEY_LONG_PR       },
    { LIN_SIG_NEXT_TRACK,    LIN_NEXT_KEY_SHORT_PR,      LIN_NEXT_KEY_LONG_PR      },
    { LIN_SIG_PHONE_HANGUP,  LIN_HANGUP_KEY_SHORT_PR,    LIN_HANGUP_KEY_LONG_PR    },
    { LIN_SIG_SCROLL_UP,     LIN_SCROLL_UP_KEY_SHORT_PR, LIN_SCROLL_UP_KEY_LONG_PR },
    { LIN_SIG_SCROLL_DOWN,   LIN_SCROLL_DOWN_KEY_SHORT_PR, LIN_SCROLL_DOWN_KEY_LONG_PR },
    { LIN_SIG_SCROLL_OK,     LIN_SCROLL_OK_KEY_SHORT_PR, LIN_SCROLL_OK_KEY_LONG_PR },
    { LIN_SIG_HIGH_LOW_BEAM, LIN_BEAM_KEY_SHORT_PR,      LIN_BEAM_KEY_LONG_PR      },
    { LIN_SIG_AC,            LIN_AC_KEY_SHORT_PR,        LIN_AC_KEY_LONG_PR        },
    { LIN_SIG_BACK,          LIN_BACK_KEY_SHORT_PR,      LIN_BACK_KEY_LONG_PR      },
    { LIN_SIG_MEDIA,         LIN_MEDIA_KEY_SHORT_PR,     LIN_MEDIA_KEY_LONG_PR     },
    { LIN_SIG_HOME,          LIN_HOME_KEY_SHORT_PR,      LIN_HOME_KEY_LONG_PR      },
    { LIN_SIG_MUTE,          LIN_MUTE_KEY_SHORT_PR,      LIN_MUTE_KEY_LONG_PR      },
};

#define LIN_KEY_EV_MAP_CNT  (sizeof(g_lin_key_ev_map) / sizeof(g_lin_key_ev_map[0]))
#endif ///< HCN_LIN_KEY_EVENT_ENABLE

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

void hcn_key_common_emit_key_event(uint8_t sig_id, uint8_t event, uint8_t value) {
#ifdef HCN_LIN_KEY_EVENT_ENABLE
    ///< LIN按键短/长按 -> 统一按键事件下发UI
    if ((event == LIN_KEY_EVT_SHORT_PR) || (event == LIN_KEY_EVT_LONG_PR)) {
        for (uint32_t i = 0; i < LIN_KEY_EV_MAP_CNT; i++) {
            if (g_lin_key_ev_map[i].sig_id == sig_id) {
                send_key_event((event == LIN_KEY_EVT_SHORT_PR)
                                   ? g_lin_key_ev_map[i].short_ev
                                   : g_lin_key_ev_map[i].long_ev);
                return;
            }
        }

        hcn_log_warn("lin key sig %d no event map!\n", sig_id);
        return;
    }
#endif ///< HCN_LIN_KEY_EVENT_ENABLE

    ///< 其余事件(PRESS/RELEASE/TOGGLE/CW/CCW)仅落日志,5槽回调已覆盖
    hcn_log_debug("key emit: id=%d ev=%d val=%d\n", sig_id, event, value);
}
