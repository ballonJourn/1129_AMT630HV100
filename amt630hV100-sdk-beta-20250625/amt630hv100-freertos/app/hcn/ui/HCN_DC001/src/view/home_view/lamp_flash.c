// src/view/home_view/lamp_flash.c
#include "lamp_flash.h"
#include <string.h>

#define LAMP_FLASH_PERIOD_MS 500   /* 时间间隔 */
#define LAMP_FLASH_MAX       16

static widget_t* s_items[LAMP_FLASH_MAX];
static uint32_t  s_count   = 0;
static uint32_t  s_timer_id = 0;
static bool_t    s_on      = TRUE;   /* 当前相位：TRUE=ON 半周期 */
static bool_t    s_inited  = FALSE;

static ret_t on_flash_timer(const timer_info_t* info) {
    (void)info;
    s_on = !s_on;
    for (uint32_t i = 0; i < s_count; i++) {
        if (s_items[i] != NULL) {
            widget_set_visible(s_items[i], s_on, FALSE);
        }
    }
    return RET_REPEAT;
}

ret_t lamp_flash_init(void) {
    if (s_inited) return RET_OK;
    memset(s_items, 0x00, sizeof(s_items));
    s_count = 0;
    s_timer_id = 0;
    s_on = TRUE;
    s_inited = TRUE;
    return RET_OK;
}

ret_t lamp_flash_register(widget_t* w) {
    return_value_if_fail(w != NULL && s_inited, RET_BAD_PARAMS);
    for (uint32_t i = 0; i < s_count; i++) {
        if (s_items[i] == w) return RET_OK;          /* 已登记 */
    }
    return_value_if_fail(s_count < LAMP_FLASH_MAX, RET_FAIL);
    s_items[s_count++] = w;
    if (s_timer_id == 0) {
        s_timer_id = timer_add(on_flash_timer, NULL, LAMP_FLASH_PERIOD_MS);
        if (s_timer_id == 0) {                       /* 本 SDK TK_INVALID_ID==0；不返回，保留下次 register 重试语义 */
            log_warn("lamp_flash: timer_add failed\n");
        }
    }
    widget_set_visible(w, s_on, FALSE);              /* 立即对齐当前相位 */
    return RET_OK;
}

ret_t lamp_flash_unregister(widget_t* w) {
    return_value_if_fail(w != NULL, RET_BAD_PARAMS);
    for (uint32_t i = 0; i < s_count; i++) {
        if (s_items[i] == w) {
            memmove(&s_items[i], &s_items[i + 1],
                    (s_count - i - 1) * sizeof(widget_t*));
            s_count--;
            s_items[s_count] = NULL;
            widget_set_visible(w, TRUE, FALSE);      /* 归还常显 */
            break;
        }
    }
    if (s_count == 0 && s_timer_id != 0) {
        timer_remove(s_timer_id);
        s_timer_id = 0;
        s_on = TRUE;
    }
    return RET_OK;
}

ret_t lamp_flash_deinit(void) {
    if (s_timer_id != 0) {
        timer_remove(s_timer_id);
        s_timer_id = 0;
    }
    memset(s_items, 0x00, sizeof(s_items));
    s_count = 0;
    s_on = TRUE;
    return RET_OK;
}
