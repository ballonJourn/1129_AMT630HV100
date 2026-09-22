/**
*
* @file hcn_key_common.h
*
* @brief This message displayed in Doxygen Files index
*
* @ingroup PackageName
* (note: this needs exactly one @defgroup somewhere)
*
* @date	2025/09/26 17:27
* @author och
*
*/
#ifndef __HCN_KEY_COMMON_H__
#define __HCN_KEY_COMMON_H__

#ifdef __cplusplus
extern "C" {
#endif

#include <stdint.h>
#include <stdbool.h>
#include "config/hcn_config.h"

/**
 * @brief 按键事件枚举
 */
typedef enum {
    NO_KEY_EVENT = 0x0,
    MODE_KEY_SHORT_PR = 0x01,
    MODE_KEY_LONG_PR = 0x02,
    SET_KEY_SHORT_PR = 0x03,
    SET_KEY_LONG_PR = 0x04,
    COM_KEY_SHORT_PR = 0x05,
    COM_KEY_LONG_PR = 0x06,
    UP_KEY_SHORT_PR = 0x07,
    UP_KEY_LONG_PR = 0x08,
    DOWN_KEY_SHORT_PR = 0x09,
    DOWN_KEY_LONG_PR = 0x0A,
    ENTER_KEY_SHORT_PR = 0x10,
    ENTER_KEY_LONG_PR = 0x11,
    BACK_KEY_SHORT_PR = 0x12,
    BACK_KEY_LONG_PR = 0x13,
    COM_KEY_SHORT_PR1 = 0x14,
    COM_KEY_LONG_PR1 = 0x15,
    SET_KEY_SUPER_LONG_PR = 0x16,

#ifdef HCN_LIN_KEY_EVENT_ENABLE
    /* -------------------------------------------------------------- */
    /*  LIN方向盘按键事件(短/长按,受HCN_LIN_KEY_EVENT_ENABLE控制)      */
    /*  语义与GPIO/ADC按键一致:按住>=LIN_KEY_LONG_PRESS_TIME(2000ms)   */
    /*  按住期间触发LONG_PR;松手未触发过长按发SHORT_PR                 */
    /*  (0x17-0x1F预留)                                               */
    /* -------------------------------------------------------------- */
    LIN_UP_KEY_SHORT_PR = 0x20,
    LIN_UP_KEY_LONG_PR,
    LIN_DOWN_KEY_SHORT_PR,
    LIN_DOWN_KEY_LONG_PR,
    LIN_LEFT_KEY_SHORT_PR,
    LIN_LEFT_KEY_LONG_PR,
    LIN_RIGHT_KEY_SHORT_PR,
    LIN_RIGHT_KEY_LONG_PR,
    LIN_CONFIRM_KEY_SHORT_PR,
    LIN_CONFIRM_KEY_LONG_PR,
    LIN_PREV_KEY_SHORT_PR,
    LIN_PREV_KEY_LONG_PR,
    LIN_ANS_KEY_SHORT_PR,
    LIN_ANS_KEY_LONG_PR,
    LIN_NEXT_KEY_SHORT_PR,
    LIN_NEXT_KEY_LONG_PR,
    LIN_HANGUP_KEY_SHORT_PR,
    LIN_HANGUP_KEY_LONG_PR,
    LIN_SCROLL_UP_KEY_SHORT_PR,
    LIN_SCROLL_UP_KEY_LONG_PR,
    LIN_SCROLL_DOWN_KEY_SHORT_PR,
    LIN_SCROLL_DOWN_KEY_LONG_PR,
    LIN_SCROLL_OK_KEY_SHORT_PR,
    LIN_SCROLL_OK_KEY_LONG_PR,
    LIN_BEAM_KEY_SHORT_PR,
    LIN_BEAM_KEY_LONG_PR,
    LIN_AC_KEY_SHORT_PR,
    LIN_AC_KEY_LONG_PR,
    LIN_BACK_KEY_SHORT_PR,
    LIN_BACK_KEY_LONG_PR,
    LIN_MEDIA_KEY_SHORT_PR,
    LIN_MEDIA_KEY_LONG_PR,
    LIN_HOME_KEY_SHORT_PR,
    LIN_HOME_KEY_LONG_PR,
    LIN_MUTE_KEY_SHORT_PR,
    LIN_MUTE_KEY_LONG_PR,
#endif ///< HCN_LIN_KEY_EVENT_ENABLE
} key_event_e;

typedef uint8_t key_event_t_;
typedef void (*key_event_cb_t)(key_event_t_);

/**
 * @brief  设置按键事件回调
 * @param  event_cb 按键事件回调函数
 * @return 0:成功 -1:失败  1:已经初始过
 */
int set_key_event_cb(key_event_cb_t event_cb);

void send_key_event(uint8_t key_event);

/**
 * @brief  按键事件统一发射入口(ADC/GPIO/LIN 按键共用)
 * @param  sig_id LIN信号ID(LIN按键,见 key_module/hcn_lin_key.h LIN_SIG_xxx;
 *                ADC/GPIO按键此处为其按键ID)
 * @param  event  事件类型(LIN按键见 hcn_lin_key.h lin_key_event_t)
 * @param  value  原始值(LIN按键为2bit瞬态状态:0=释放,1=按下)
 * @note   LIN按键识别框架(hcn_lin_key.c)经此进入 key_module 事件通路:
 *         SHORT_PR/LONG_PR 映射 key_event_e 后 send_key_event 下发UI;
 *         PRESS/RELEASE/TOGGLE等其余事件仅落日志(5槽回调已覆盖)
 */
void hcn_key_common_emit_key_event(uint8_t sig_id, uint8_t event, uint8_t value);

#ifdef __cplusplus
}
#endif //__cplusplus

#endif // __HCN_KEY_COMMON_H__
