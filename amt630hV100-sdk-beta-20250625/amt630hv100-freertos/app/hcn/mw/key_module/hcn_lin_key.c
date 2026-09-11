/**
 * @file    hcn_lin_key.c
 * @brief   LIN steering wheel key recognition framework implementation.
 *
 * Responsibilities:
 *   1) Map incoming LIN signal IDs to logical lin_key_id_t.
 *   2) Perform edge / toggle / scroll-wheel detection.
 *   3) Dispatch lin_key_event_t to up to HCN_LIN_KEY_CB_SLOTS (=5)
 *      registered callback slots.
 *   4) Forward to the existing key_module event path (hcn_key_common)
 *      so that the UI layer sees the same key events regardless of
 *      whether they originated from ADC/GPIO keys or from LIN.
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
 * toggle state flips once per press edge and TOGGLE_ON/OFF is emitted
 * together with PRESS.
 *
 * Scroll wheel (key number 11) is an infinite rotary encoder realized
 * as two discrete signals: SlideUp (Plus) and SlideDown (Minus). Each
 * rising edge of either signal yields one SCROLL_CW / SCROLL_CCW step.
 * The third signal of the cluster, OK, is the wheel press (play/pause)
 * and is dispatched as LIN_KEY_ID_SCROLL_R_PRESS.
 */

#include "hcn_lin_key.h"
#include <stddef.h>
#include <string.h>

/* ================================================================== */
/*  External bridge to hcn_key_common's key event emit path.          */
/*  IAR 8.30's preprocessor does not support __has_include            */
/*  (Pe059/Pe031 at #if __has_include), include unconditionally.      */
/* ================================================================== */
#include "hcn_key_common.h"

/* ================================================================== */
/*  Signal -> logical key id mapping table                             */
/*  (LIN_SIG_xxx values defined in hcn_lin_key.h; scroll cluster       */
/*  0x20..0x22 handled specially in hcn_lin_key_on_signal)             */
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
/*  Per-key state for edge / toggle detection                          */
/* ================================================================== */
typedef struct {
    lin_key_id_t id;
    uint8_t      last_val;        /* previous raw value byte             */
    uint8_t      pressed;         /* 1 = currently held (momentary keys) */
    uint8_t      toggle_state;    /* local toggle state (toggle keys)    */
} lin_key_state_t;

static lin_key_state_t g_state[LIN_KEY_ID_MAX];

/* Scroll wheel slide signals share LIN_KEY_ID_SCROLL_R, so their
 * edge states are kept separately (one entry per slide direction). */
typedef enum {
    LIN_SCROLL_IDX_UP = 0,   /* SlideUp   -> SCROLL_CW */
    LIN_SCROLL_IDX_DOWN,     /* SlideDown -> SCROLL_CCW */
    LIN_SCROLL_IDX_CNT
} lin_scroll_idx_e;

static uint8_t g_scroll_pressed[LIN_SCROLL_IDX_CNT];

/* ================================================================== */
/*  5-slot callback array                                              */
/* ================================================================== */
static hcn_lin_key_cb_t g_cb[HCN_LIN_KEY_CB_SLOTS];

/* ------------------------------------------------------------------ */
static void dispatch(lin_key_id_t id, lin_key_event_t ev, uint8_t value)
{
    uint8_t i;

    /* 1) fan out to every registered slot */
    for (i = 0; i < HCN_LIN_KEY_CB_SLOTS; i++) {
        if (g_cb[i] != NULL) {
            g_cb[i](id, ev, value);
        }
    }

    /* 2) forward to the existing key_module event path so that UI
     *    layer subscribers receive a uniform key event stream. */
    hcn_key_common_emit_key_event((uint8_t)id, (uint8_t)ev, value);
}

/* ------------------------------------------------------------------ */
static lin_key_id_t lookup(uint8_t sig_id)
{
    uint8_t i;
    for (i = 0; i < SIG_MAP_CNT; i++) {
        if (g_sig_to_key[i].sig_id == sig_id) {
            return g_sig_to_key[i].key_id;
        }
    }
    return LIN_KEY_ID_RESERVED_0;
}

/* ------------------------------------------------------------------ */
static int is_toggle_key(lin_key_id_t id)
{
    return (id == LIN_KEY_ID_PHONE_ANSWER)
        || (id == LIN_KEY_ID_PHONE_HANGUP)
        || (id == LIN_KEY_ID_MEDIA)
        || (id == LIN_KEY_ID_MUTE);
}

/* 2-bit status fields: only 1 is a real press; Reserved(2)/Error(3)
 * are treated as released so a bus glitch never fakes a key press. */
#define LIN_VAL_PRESSED(v)   ((v) == 1u)

/* ------------------------------------------------------------------ */
static void process_momentary(lin_key_state_t *s, uint8_t value)
{
    uint8_t pressed_now = LIN_VAL_PRESSED(value) ? 1u : 0u;

    if (pressed_now && !s->pressed) {
        s->pressed = 1;
        dispatch(s->id, LIN_KEY_EVT_PRESS, value);
    } else if (!pressed_now && s->pressed) {
        s->pressed = 0;
        dispatch(s->id, LIN_KEY_EVT_RELEASE, value);
    } else if (pressed_now && s->pressed) {
        /* optional: long-press / repeat could be driven from a
         * periodic tick; left as a hook for now. */
        dispatch(s->id, LIN_KEY_EVT_LONG, value);
    }
    s->last_val = value;
}

/* ------------------------------------------------------------------ */
/*  复位式开关:ECU 只上报瞬态按压,HMI 按压一次翻转一次本地状态,        */
/*  TOGGLE_ON/OFF 与 PRESS 同拍发出,供订阅方做接通/关闭动作            */
static void process_toggle(lin_key_state_t *s, uint8_t value)
{
    uint8_t pressed_now = LIN_VAL_PRESSED(value) ? 1u : 0u;

    if (pressed_now && !s->pressed) {
        s->pressed = 1;
        s->toggle_state ^= 1u;
        dispatch(s->id,
                 s->toggle_state ? LIN_KEY_EVT_TOGGLE_ON : LIN_KEY_EVT_TOGGLE_OFF,
                 value);
        dispatch(s->id, LIN_KEY_EVT_PRESS, value);
    } else if (!pressed_now && s->pressed) {
        s->pressed = 0;
        dispatch(s->id, LIN_KEY_EVT_RELEASE, value);
    }
    s->last_val = value;
}

/* ------------------------------------------------------------------ */
/*  无极滚轮:SlideUp(Plus)/SlideDown(Minus)两个独立瞬态信号,           */
/*  各自的上升沿产生一个 CW/CCW 步进事件                               */
static void process_scroll_slide(uint8_t sig_id, uint8_t value)
{
    uint8_t idx = (sig_id == LIN_SIG_SCROLL_UP) ? LIN_SCROLL_IDX_UP
                                                : LIN_SCROLL_IDX_DOWN;
    uint8_t pressed_now = LIN_VAL_PRESSED(value) ? 1u : 0u;

    if (pressed_now && !g_scroll_pressed[idx]) {
        g_scroll_pressed[idx] = 1;
        dispatch(LIN_KEY_ID_SCROLL_R,
                 (idx == LIN_SCROLL_IDX_UP) ? LIN_KEY_EVT_SCROLL_CW
                                            : LIN_KEY_EVT_SCROLL_CCW,
                 value);
    } else if (!pressed_now && g_scroll_pressed[idx]) {
        g_scroll_pressed[idx] = 0;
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
    uint8_t i;

    (void)memset(g_cb, 0, sizeof(g_cb));
    (void)memset(g_state, 0, sizeof(g_state));
    (void)memset(g_scroll_pressed, 0, sizeof(g_scroll_pressed));

    for (i = 0; i < LIN_KEY_ID_MAX; i++) {
        g_state[i].id = (lin_key_id_t)i;
    }
}

void hcn_lin_key_deinit(void)
{
    (void)memset(g_cb, 0, sizeof(g_cb));
    (void)memset(g_state, 0, sizeof(g_state));
    (void)memset(g_scroll_pressed, 0, sizeof(g_scroll_pressed));
}

void hcn_lin_key_on_signal(uint8_t sig_id, uint8_t value)
{
    lin_key_id_t id = lookup(sig_id);

    if ((sig_id == LIN_SIG_SCROLL_UP) || (sig_id == LIN_SIG_SCROLL_DOWN)) {
        process_scroll_slide(sig_id, value);
        return;
    }

    if (id == LIN_KEY_ID_RESERVED_0 || id >= LIN_KEY_ID_MAX) {
        return; /* unknown signal */
    }
    lin_key_state_t *s = &g_state[id];

    if (is_toggle_key(id)) {
        process_toggle(s, value);
        return;
    }
    process_momentary(s, value);
}
