/**
 * @file    hcn_lin_key.c
 * @brief   LIN steering wheel key recognition framework implementation.
 *
 * Responsibilities:
 *   1) Map incoming LIN signal IDs to logical lin_key_id_t.
 *   2) Perform short/long press detection (aligned with hcn_gpio_key /
 *      hcn_adc_key): held >= LIN_KEY_LONG_PRESS_TIME fires LONG_PR while
 *      held; release before that fires SHORT_PR (0.5~2s release also
 *      counts as short press); after LONG_PR fired, release sends nothing.
 *   3) Dispatch lin_key_event_t to up to HCN_LIN_KEY_CB_SLOTS (=5)
 *      registered callback slots; SHORT_PR/LONG_PR are additionally
 *      forwarded to the unified key event path (hcn_key_common ->
 *      send_key_event / key_event_e), so the UI layer sees the same
 *      key event stream regardless of ADC/GPIO/LIN origin.
 *
 * Signal source (S01 LIN communication LDF_V1.0_20240620_Release):
 *   Single frame SWB_01 (ID=0x31, 8 bytes) published by slave SWB every
 *   20ms. All key signals are 2-bit momentary status fields:
 *   0=No Press, 1=Press, 2=Reserved, 3=Error (Reserved/Error are
 *   treated as released so a bus glitch does not fake a key press).
 *
 * Toggle-type keys (phone answer/hangup, media, mute) are 复位式开关
 * per 方向盘按键功能定义.xlsx: the ECU only reports the momentary press,
 * and the HMI decides the on/off action by itself -- so the local
 * toggle state flips once per confirmed press (short or long) and
 * TOGGLE_ON/OFF is emitted together with SHORT_PR/LONG_PR.
 *
 * Scroll wheel (key number 11) is an infinite rotary encoder realized
 * as two discrete signals: SlideUp (Plus) and SlideDown (Minus). A short
 * press of either signal yields one SCROLL_CW / SCROLL_CCW step event
 * (callback slots) plus the unified SHORT_PR event. The third signal of
 * the cluster, OK, is the wheel press (play/pause) and is dispatched as
 * LIN_KEY_ID_SCROLL_R_PRESS.
 */

#include "hcn_lin_key.h"
#include <stddef.h>
#include <string.h>
#include <FreeRTOS.h>
#include "task.h"

/* ================================================================== */
/*  External bridge to hcn_key_common's key event emit path.          */
/*  IAR 8.30's preprocessor does not support __has_include            */
/*  (Pe059/Pe031 at #if __has_include), include unconditionally.      */
/* ================================================================== */
#include "hcn_key_common.h"

/* ================================================================== */
/*  Signal -> logical key id mapping table                             */
/*  (LIN_SIG_xxx values defined in hcn_lin_key.h; scroll cluster       */
/*  0x20..0x22 handled specially in sig_to_key_id)                     */
/* ================================================================== */
typedef struct {
    uint8_t      sig_id;
    lin_key_id_t key_id;
} lin_sig_map_t;

static const lin_sig_map_t g_sig_to_key[] = {
    { LIN_SIG_DIR_UP,         LIN_KEY_ID_DIR_UP         },
    { LIN_SIG_DIR_DOWN,       LIN_KEY_ID_DIR_DOWN       },
    { LIN_SIG_DIR_LEFT,       LIN_KEY_ID_DIR_LEFT       },
    { LIN_SIG_DIR_RIGHT,      LIN_KEY_ID_DIR_RIGHT      },
    { LIN_SIG_CONFIRM,        LIN_KEY_ID_CONFIRM        },
    { LIN_SIG_PREV_TRACK,     LIN_KEY_ID_PREV_TRACK     },
    { LIN_SIG_PHONE_ANSWER,   LIN_KEY_ID_PHONE_ANSWER   },
    { LIN_SIG_NEXT_TRACK,     LIN_KEY_ID_NEXT_TRACK     },
    { LIN_SIG_PHONE_HANGUP,   LIN_KEY_ID_PHONE_HANGUP   },
    { LIN_SIG_SCROLL_OK,      LIN_KEY_ID_SCROLL_R_PRESS },
    { LIN_SIG_HIGH_LOW_BEAM,  LIN_KEY_ID_HIGH_LOW_BEAM  },
    { LIN_SIG_AC,             LIN_KEY_ID_AC             },
    { LIN_SIG_BACK,           LIN_KEY_ID_BACK           },
    { LIN_SIG_MEDIA,          LIN_KEY_ID_MEDIA          },
    { LIN_SIG_HOME,           LIN_KEY_ID_HOME           },
    { LIN_SIG_MUTE,           LIN_KEY_ID_MUTE           },
};

#define SIG_MAP_CNT  (sizeof(g_sig_to_key) / sizeof(g_sig_to_key[0]))

/* ================================================================== */
/*  Per-signal state for short/long press detection                    */
/*  (indexed by LIN sig id: 2..17 and 0x20..0x22)                      */
/* ================================================================== */
typedef struct {
    TickType_t press_tick;   /* tick of press edge, 0 = released          */
    bool       long_fired;   /* LONG_PR already fired for this press      */
    bool       toggle_state; /* local toggle state (toggle keys)          */
} lin_key_state_t;

static lin_key_state_t g_state[LIN_SIG_ID_MAX];

/* ================================================================== */
/*  5-slot callback array                                              */
/* ================================================================== */
static hcn_lin_key_cb_t g_cb[HCN_LIN_KEY_CB_SLOTS];

/* ------------------------------------------------------------------ */
static lin_key_id_t sig_to_key_id(uint8_t sig_id)
{
    uint8_t i;

    /* scroll cluster: both slide signals report the wheel key id and
     * are distinguished by SCROLL_CW/CCW events on short press */
    if ((sig_id == LIN_SIG_SCROLL_UP) || (sig_id == LIN_SIG_SCROLL_DOWN)) {
        return LIN_KEY_ID_SCROLL_R;
    }

    for (i = 0; i < SIG_MAP_CNT; i++) {
        if (g_sig_to_key[i].sig_id == sig_id) {
            return g_sig_to_key[i].key_id;
        }
    }

    return LIN_KEY_ID_RESERVED_0;
}

/* ------------------------------------------------------------------ */
static void dispatch(uint8_t sig_id, lin_key_event_t ev, uint8_t value)
{
    lin_key_id_t key_id = sig_to_key_id(sig_id);
    uint8_t i;

    /* 1) fan out to every registered slot */
    for (i = 0; i < HCN_LIN_KEY_CB_SLOTS; i++) {
        if (g_cb[i] != NULL) {
            g_cb[i](key_id, ev, value);
        }
    }

    /* 2) forward into the unified key event path so that UI layer
     *    subscribers receive a uniform key event stream; SHORT_PR /
     *    LONG_PR are mapped to key_event_e there, other events are
     *    logged only. */
    hcn_key_common_emit_key_event(sig_id, (uint8_t)ev, value);
}

/* ------------------------------------------------------------------ */
static int sig_is_valid(uint8_t sig_id)
{
    uint8_t i;

    if ((sig_id == LIN_SIG_SCROLL_UP) || (sig_id == LIN_SIG_SCROLL_DOWN)) {
        return 1;
    }

    for (i = 0; i < SIG_MAP_CNT; i++) {
        if (g_sig_to_key[i].sig_id == sig_id) {
            return 1;
        }
    }

    return 0;
}

/* ------------------------------------------------------------------ */
static int is_toggle_sig(uint8_t sig_id)
{
    return (sig_id == LIN_SIG_PHONE_ANSWER)
        || (sig_id == LIN_SIG_PHONE_HANGUP)
        || (sig_id == LIN_SIG_MEDIA)
        || (sig_id == LIN_SIG_MUTE);
}

/* 2-bit status fields: only 1 is a real press; Reserved(2)/Error(3)
 * are treated as released so a bus glitch never fakes a key press. */
#define LIN_VAL_PRESSED(v)   ((v) == 1u)

/* ------------------------------------------------------------------ */
/*  按压确认(短/长):toggle 键一次按压翻转一次本地状态,滚轮滑动短按   */
/*  补发 CW/CCW 步进,最后派发统一短/长按事件                            */
/* ------------------------------------------------------------------ */
static void finish_press(uint8_t sig_id, lin_key_event_t ev, uint8_t value)
{
    lin_key_state_t *s = &g_state[sig_id];

    /* 复位式开关:ECU 只上报瞬态按压,HMI 按压一次(无论长短)翻转一次,
     * TOGGLE_ON/OFF 与 SHORT_PR/LONG_PR 同拍发出 */
    if (is_toggle_sig(sig_id)) {
        s->toggle_state ^= 1u;
        dispatch(sig_id,
                 s->toggle_state ? LIN_KEY_EVT_TOGGLE_ON : LIN_KEY_EVT_TOGGLE_OFF,
                 value);
    }

    /* 无极滚轮:滑动信号短按 = 一个 CW/CCW 步进(回调槽事件,
     * 统一通路上已由 SHORT_PR 表达) */
    if (ev == LIN_KEY_EVT_SHORT_PR) {
        if (sig_id == LIN_SIG_SCROLL_UP) {
            dispatch(sig_id, LIN_KEY_EVT_SCROLL_CW, value);
        } else if (sig_id == LIN_SIG_SCROLL_DOWN) {
            dispatch(sig_id, LIN_KEY_EVT_SCROLL_CCW, value);
        }
    }

    dispatch(sig_id, ev, value);
}

/* ------------------------------------------------------------------ */
/*  统一按压状态机(对齐 hcn_gpio_key/hcn_adc_key 的短/长按语义):
 *    上升沿        -> PRESS(仅回调槽),记录按下时刻
 *    持续按住      -> 达到 LIN_KEY_LONG_PRESS_TIME 触发一次 LONG_PR
 *    下降沿        -> 未触发过长按则 SHORT_PR(0.5~2s 松手同样算短按),
 *                     已触发过长按则不再发短按;随后 RELEASE(仅回调槽)
 * ------------------------------------------------------------------ */
static void process_key(uint8_t sig_id, uint8_t value)
{
    lin_key_state_t *s = &g_state[sig_id];
    uint8_t pressed_now = LIN_VAL_PRESSED(value) ? 1u : 0u;

    if (pressed_now && (s->press_tick == 0)) {
        /* rising edge */
        s->press_tick = xTaskGetTickCount();
        s->long_fired = false;
        dispatch(sig_id, LIN_KEY_EVT_PRESS, value);
        return;
    }

    if (pressed_now && (s->press_tick != 0)) {
        /* still held: fire LONG_PR once when threshold reached */
        if (!s->long_fired &&
            ((xTaskGetTickCount() - s->press_tick) >=
             pdMS_TO_TICKS(LIN_KEY_LONG_PRESS_TIME))) {
            s->long_fired = true;
            finish_press(sig_id, LIN_KEY_EVT_LONG_PR, value);
        }
        return;
    }

    if (!pressed_now && (s->press_tick != 0)) {
        /* falling edge: short press if long press not yet fired */
        if (!s->long_fired) {
            finish_press(sig_id, LIN_KEY_EVT_SHORT_PR, value);
        }
        s->press_tick = 0;
        dispatch(sig_id, LIN_KEY_EVT_RELEASE, value);
    }
}

/* ================================================================== */
/*  Public API                                                         */
/* ================================================================== */
int hcn_lin_key_register(uint8_t slot, hcn_lin_key_cb_t cb)
{
    if (slot >= HCN_LIN_KEY_CB_SLOTS || cb == NULL) {
        return -1;
    }
    g_cb[slot] = cb;
    return 0;
}

int hcn_lin_key_unregister(uint8_t slot)
{
    if (slot >= HCN_LIN_KEY_CB_SLOTS) {
        return -1;
    }
    g_cb[slot] = NULL;
    return 0;
}

void hcn_lin_key_init(void)
{
    (void)memset(g_cb, 0, sizeof(g_cb));
    (void)memset(g_state, 0, sizeof(g_state));
}

void hcn_lin_key_deinit(void)
{
    (void)memset(g_cb, 0, sizeof(g_cb));
    (void)memset(g_state, 0, sizeof(g_state));
}

int hcn_lin_key_get_state(lin_key_id_t id, uint8_t *pressed, uint8_t *toggle)
{
    uint8_t i;

    if ((uint8_t)id >= LIN_KEY_ID_MAX) {
        return -1;
    }

    /* scroll wheel press shares one logical id; report the OK signal */
    if (id == LIN_KEY_ID_SCROLL_R_PRESS) {
        if (pressed) {
            *pressed = (g_state[LIN_SIG_SCROLL_OK].press_tick != 0) ? 1u : 0u;
        }
        if (toggle) {
            *toggle = 0;
        }
        return 0;
    }

    /* find the signal holding this logical key id */
    for (i = 0; i < LIN_SIG_ID_MAX; i++) {
        if (sig_is_valid(i) && (sig_to_key_id(i) == id)) {
            if (pressed) {
                *pressed = (g_state[i].press_tick != 0) ? 1u : 0u;
            }
            if (toggle) {
                *toggle = g_state[i].toggle_state ? 1u : 0u;
            }
            return 0;
        }
    }

    return -1;
}

void hcn_lin_key_on_signal(uint8_t sig_id, uint8_t value)
{
    if ((sig_id >= LIN_SIG_ID_MAX) || !sig_is_valid(sig_id)) {
        return; /* unknown signal */
    }

    process_key(sig_id, value);
}
