/**
 * @file    hcn_lin_key.h
 * @brief   LIN bus steering wheel key recognition framework.
 *          Maps LIN signal IDs (from steering wheel ECU) to logical key IDs,
 *          performs short/long press detection (aligned with GPIO/ADC keys)
 *          and dispatches events to up to HCN_LIN_KEY_CB_SLOTS(=5) registered
 *          callback slots; SHORT_PR/LONG_PR are also forwarded into the
 *          unified key event path (hcn_key_common -> send_key_event/key_event_e).
 *
 * @note    Horn (logical ID = 1) is hardwired and NOT handled here.
 * @note    Public entry point hcn_lin_key_on_signal() is to be called from
 *          lin_module (hcn_lin_sig.c) whenever a steering-wheel-related LIN
 *          signal is received.
 * @note    Short/long press semantics (same as hcn_gpio_key/hcn_adc_key):
 *          - held >= LIN_KEY_LONG_PRESS_TIME   -> LONG_PR fires while held;
 *          - released before long press fired  -> SHORT_PR fires on release
 *            (0.5~2s release also counts as short press);
 *          - once LONG_PR fired, release no longer sends SHORT_PR.
 */

#ifndef __HCN_LIN_KEY_H__
#define __HCN_LIN_KEY_H__

#ifdef __cplusplus
extern "C" {
#endif

#include <stdint.h>

/* ------------------------------------------------------------------ */
/*  Short/long press timing (configurable)                             */
/*  LONG : fires once while the key is held this long                  */
/*  SHORT: reserved window param - current short-press judgement is    */
/*         release-before-long-press (aligned with GPIO/ADC keys),     */
/*         500~2000ms release also counts as short press; this param   */
/*         is kept for future multi-click / double-click detection     */
/* ------------------------------------------------------------------ */
#define LIN_KEY_SHORT_PRESS_TIME  (500u)   ///< ms, short press window
#define LIN_KEY_LONG_PRESS_TIME   (2000u)  ///< ms, long press threshold

/* ------------------------------------------------------------------ */
/*  Logical key IDs (from 方向盘按键功能定义.xlsx; horn=1 excluded)    */
/*  编号11滚轮含三个物理信号(上滑/下滑/按压),按压单独占一个枚举位,     */
/*  因此编号12起的枚举值比按键编号大1(13=远近光,14=空调,依次顺延)      */
/* ------------------------------------------------------------------ */
typedef enum {
    LIN_KEY_ID_RESERVED_0    = 0,   /* placeholder                       */
    LIN_KEY_ID_DIR_UP        = 2,   /* Direction key - Up                */
    LIN_KEY_ID_DIR_DOWN      = 3,   /* Direction key - Down              */
    LIN_KEY_ID_DIR_LEFT      = 4,   /* Direction key - Left              */
    LIN_KEY_ID_DIR_RIGHT     = 5,   /* Direction key - Right             */
    LIN_KEY_ID_CONFIRM       = 6,   /* Confirm / OK                      */
    LIN_KEY_ID_PREV_TRACK    = 7,   /* Previous track                    */
    LIN_KEY_ID_PHONE_ANSWER  = 8,   /* Phone answer (toggle semantics)   */
    LIN_KEY_ID_NEXT_TRACK    = 9,   /* Next track                        */
    LIN_KEY_ID_PHONE_HANGUP  = 10,  /* Phone hangup (toggle semantics)   */
    LIN_KEY_ID_SCROLL_R      = 11,  /* Right scroll wheel (infinite)     */
    LIN_KEY_ID_SCROLL_R_PRESS= 12,  /* Right scroll wheel press=play/pause */
    LIN_KEY_ID_HIGH_LOW_BEAM = 13,  /* High/low beam (-> quick settings) */
    LIN_KEY_ID_AC            = 14,  /* AC (-> quick settings)            */
    LIN_KEY_ID_BACK          = 15,  /* Back                              */
    LIN_KEY_ID_MEDIA         = 16,  /* Media (toggle audio source)       */
    LIN_KEY_ID_HOME          = 17,  /* Home                              */
    LIN_KEY_ID_MUTE          = 18,  /* Mute (toggle)                     */
    LIN_KEY_ID_MAX
} lin_key_id_t;

/* ------------------------------------------------------------------ */
/*  LIN signal IDs fed to hcn_lin_key_on_signal() by the LIN signal    */
/*  layer (hcn_lin_sig.c). Values are the key numbers 2..17 from       */
/*  方向盘按键功能定义.xlsx, bit positions per LDF frame SWB_01.        */
/*  All signals are 2-bit status: 0=No Press, 1=Press, 2=Reserved,     */
/*  3=Error. Reserved/Error are treated as released by this module.    */
/*  The scroll-wheel cluster (key number 11) has three physical        */
/*  signals; it is split into three internal sig IDs (0x20..0x22)      */
/*  to avoid clashing with key numbers 12..17.                         */
/* ------------------------------------------------------------------ */
#define LIN_SIG_DIR_UP          (2)     /* SWB_A_SwStatus_num2,        bit 6  */
#define LIN_SIG_DIR_DOWN        (3)     /* SWB_A_SwStatus_num3,        bit 0  */
#define LIN_SIG_DIR_LEFT        (4)     /* SWB_A_SwStatus_num4,        bit 4  */
#define LIN_SIG_DIR_RIGHT       (5)     /* SWB_A_SwStatus_num5,        bit 2  */
#define LIN_SIG_CONFIRM         (6)     /* SWB_A_SwStatus_num6,        bit 12 */
#define LIN_SIG_PREV_TRACK      (7)     /* SWB_B_SwStatus_num7,        bit 20 */
#define LIN_SIG_PHONE_ANSWER    (8)     /* SWB_B_SwStatus_num8,        bit 16 */
#define LIN_SIG_NEXT_TRACK      (9)     /* SWB_B_SwStatus_num9,        bit 22 */
#define LIN_SIG_PHONE_HANGUP    (10)    /* SWB_B_SwStatus_num10,       bit 18 */
#define LIN_SIG_SCROLL_UP       (0x20)  /* SWB_B_SlideUpSwStatus_num11,  bit 24 (1=Plus)  */
#define LIN_SIG_SCROLL_DOWN     (0x21)  /* SWB_B_SlideDownSwStatus_num11,bit 26 (1=Minus) */
#define LIN_SIG_SCROLL_OK       (0x22)  /* SWB_B_OK_SwStatus_num11,      bit 28 (1=Press) */
#define LIN_SIG_HIGH_LOW_BEAM   (12)    /* SWB_C_SwStatus_num12,       bit 32 */
#define LIN_SIG_AC              (13)    /* SWB_C_SwStatus_num13,       bit 34 */
#define LIN_SIG_BACK            (14)    /* SWB_C_SwStatus_num14,       bit 36 */
#define LIN_SIG_MEDIA           (15)    /* SWB_D_SwStatus_num15,       bit 40 */
#define LIN_SIG_HOME            (16)    /* SWB_D_SwStatus_num16,       bit 42 */
#define LIN_SIG_MUTE            (17)    /* SWB_D_SwStatus_num17,       bit 44 */

///< 信号ID上限(0x20..0x22滚轮簇),用于状态数组索引与合法性检查
#define LIN_SIG_ID_MAX          (0x23)

/* ------------------------------------------------------------------ */
/*  Key event types                                                    */
/*  SHORT_PR / LONG_PR are additionally forwarded to the unified key   */
/*  event path (send_key_event) via hcn_key_common_emit_key_event;     */
/*  the others are callback-slot only (debug / diagnosis).             */
/* ------------------------------------------------------------------ */
typedef enum {
    LIN_KEY_EVT_PRESS     = 0,  /* edge: released -> pressed (slots only)    */
    LIN_KEY_EVT_RELEASE   = 1,  /* edge: pressed -> released (slots only)    */
    LIN_KEY_EVT_SHORT_PR  = 2,  /* short press confirmed on release          */
    LIN_KEY_EVT_LONG_PR   = 3,  /* long press threshold reached while held   */
    LIN_KEY_EVT_TOGGLE_ON = 4,  /* local toggle state became ON (phone/mute/media/hangup);
                                   * ECU sends momentary press only (复位式开关),
                                   * the ON/OFF decision is made here per press  */
    LIN_KEY_EVT_TOGGLE_OFF= 5,  /* local toggle state became OFF             */
    LIN_KEY_EVT_SCROLL_CW = 6,  /* scroll wheel clockwise step (slide up short press)   */
    LIN_KEY_EVT_SCROLL_CCW= 7,  /* scroll wheel counter-clockwise step (slide down short press) */
    LIN_KEY_EVT_VALUE     = 8,  /* raw analog / multi-level value            */
    LIN_KEY_EVT_MAX
} lin_key_event_t;

/* ------------------------------------------------------------------ */
/*  Callback signature & slot configuration                            */
/* ------------------------------------------------------------------ */
#define HCN_LIN_KEY_CB_SLOTS        (5)

typedef void (*hcn_lin_key_cb_t)(lin_key_id_t id,
                                 lin_key_event_t ev,
                                 uint8_t value);

/**
 * @brief  Register a callback into slot [0, HCN_LIN_KEY_CB_SLOTS).
 * @return 0 on success, -1 on invalid slot or NULL cb.
 */
int  hcn_lin_key_register(uint8_t slot, hcn_lin_key_cb_t cb);

/**
 * @brief  Unregister the callback in the given slot.
 * @return 0 on success, -1 on invalid slot.
 */
int  hcn_lin_key_unregister(uint8_t slot);

/**
 * @brief  Module initialization. Called once from hcn_mw_init().
 */
void hcn_lin_key_init(void);

/**
 * @brief  De-init / reset (clears all slots and internal state).
 */
void hcn_lin_key_deinit(void);

/**
 * @brief  Read a key's internal state (for debug / `lin state` CLI).
 * @param  id       logical key id
 * @param  pressed  out: 1 = currently held, 0 = released
 * @param  toggle   out: local toggle state (toggle-type keys)
 * @return 0 on success, -1 on invalid id.
 */
int  hcn_lin_key_get_state(lin_key_id_t id, uint8_t *pressed, uint8_t *toggle);

/**
 * @brief  Entry point invoked by the LIN signal layer for every steering
 *         wheel related signal update.
 *
 * @param  sig_id   LIN signal identifier (LIN_SIG_xxx above).
 * @param  value    Current signal value (0=No Press, 1=Press;
 *                   2=Reserved / 3=Error treated as released).
 */
void hcn_lin_key_on_signal(uint8_t sig_id, uint8_t value);

#ifdef __cplusplus
}
#endif

#endif /* __HCN_LIN_KEY_H__ */
