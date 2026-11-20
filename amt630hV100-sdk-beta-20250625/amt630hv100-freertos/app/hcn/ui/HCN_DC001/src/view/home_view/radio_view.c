#include "radio_view.h"
#include "awtk.h"
#include "text_selector/text_selector.h"
#include "slide_view/slide_view.h"
#include "common.h"
#include "MVVM/viewModel/radio_vm.h"
#include "MVVM/viewModel/ui_state_vm.h"
#include "MVVM/core/binding.h"

#define RADIO_LIST_MAX 18   // 弹层列表最多显示行数（超出靠 scroll_view 滑动）
// src/view/home_view/radio_view.c — 左面板收音机页 + 展开弹层（列表/调频两页）
// 弹层结构见 home_page.xml radio_search_view：rs_body(slide_view) 0=列表页/1=调频页；
// 页签 rs_search_btn/rs_tap_btn 切页（当前页 p 变体高亮），rs_go 触发自动搜台，

static widget_t* s_freq = NULL;
static widget_t* s_band = NULL;
static widget_t* s_unit = NULL;
static widget_t* s_prev = NULL;
static widget_t* s_play = NULL;
static widget_t* s_next = NULL;
static widget_t* s_r_freq = NULL;       // 弹层左半复刻 rs_radio_page（展开时替代 lp_radio_page 显示）
static widget_t* s_r_band = NULL;
static widget_t* s_r_unit = NULL;
static widget_t* s_r_prev = NULL;
static widget_t* s_r_play = NULL;
static widget_t* s_r_next = NULL;
static widget_t* s_search_btn = NULL;   // 弹层页签：列表页（放大镜）
static widget_t* s_tap_btn = NULL;      // 弹层页签：调频页（点击手势）
static widget_t* s_body = NULL;         // 弹层内容 slide_view：0=列表 / 1=调频
static widget_t* s_go_btn = NULL;       // 搜索按钮（触发自动搜台）
static widget_t* s_list = NULL;
static widget_t* s_rows[RADIO_LIST_MAX];
static widget_t* s_ts[4];               // 调频四位滚轮
static widget_t* s_dot = NULL;          // 小数点（AM 整数 kHz，隐藏）
static widget_t* s_tune_unit = NULL;    // 调频页单位 MHz/kHz
static int8_t s_last_row_index = -2;    // 行高亮缓存（-2 强制首刷；与 station_index -1 含义不同）
static bool_t s_ts_syncing = FALSE;     // 程序回填滚轮时抑制 VALUE_CHANGED 回写 model

static ret_t on_prev(void* ctx, event_t* e)
{
    // 判台（预设表非 8750 项 ≥2）：有台→列表上下切换；无台→freq ±0.1 手动步进
    const radio_model_t* m = radio_vm_get_data();
    uint8_t shown = 0;
    if (!radio_vm_has_station()) {
        return radio_vm_freq_step(-1);
    }
    shown = m->station_count > RADIO_LIST_MAX ? RADIO_LIST_MAX : m->station_count;
    if(s_last_row_index >= 0)
        return radio_vm_station_select( (s_last_row_index - 1 + shown) % shown );
    else
        return radio_vm_station_select(0);

}
static ret_t on_next(void* ctx, event_t* e)
{
    // 判台（预设表非 8750 项 ≥2）：有台→列表上下切换；无台→freq ±0.1 手动步进
    const radio_model_t* m = radio_vm_get_data();
    uint8_t shown = 0;
    if (!radio_vm_has_station()) {
        return radio_vm_freq_step(1);
    }
    shown = m->station_count > RADIO_LIST_MAX ? RADIO_LIST_MAX : m->station_count;
    if(s_last_row_index >= 0)
        return radio_vm_station_select( (s_last_row_index + 1) % shown );
    else
        return radio_vm_station_select(0);
}
static ret_t on_play(void* ctx, event_t* e) {
    (void)ctx; (void)e;

    printf("Play-Pause button pressed\n");
    return radio_vm_play_toggle();
}
static ret_t on_search(void* ctx, event_t* e) { (void)ctx; (void)e; return radio_vm_scan_toggle(); }
static ret_t on_row(void* ctx, event_t* e) {
    (void)e;
    return radio_vm_station_select((int8_t)(intptr_t)ctx);
}

// 长按列表项：当前频点存为该台号预设（列表索引 0 起 → 协议台号 1-18），
// 新预设表由快照 0x1802 回流经 LIST 事件重灌
static ret_t on_row_long_press(void* ctx, event_t* e) {
    (void)e;
    return radio_vm_save_preset((uint8_t)((intptr_t)ctx + 1));
}

// ---- 弹层页签与换页 ---------------------------------------------------------

// 页签图标态：当前页 normal 用 p 变体（pressed/focused 恒 p，见 XML）
static void refresh_tab_icons(void) {
    int32_t page = (s_body != NULL) ? (int32_t)widget_get_value(s_body) : 0;
    if (s_search_btn != NULL) {
        widget_set_style_str(s_search_btn, "normal:icon", page == 0 ? "icon_search_p" : "icon_search_n");
    }
    if (s_tap_btn != NULL) {
        widget_set_style_str(s_tap_btn, "normal:icon", page == 1 ? "icon_tap_p" : "icon_tap_n");
    }
}

static ret_t show_page(int32_t page) {
    if (s_body != NULL) {
        slide_view_set_active_ex(s_body, (uint32_t)page, FALSE);   // 直接切换不出动画
    }
    refresh_tab_icons();
    return RET_OK;
}

static ret_t on_search_tab(void* ctx, event_t* e) {
    (void)ctx; (void)e;

    // radio_vm_scan_start(); 切换页面时无需搜索
    return show_page(0);
}
static ret_t on_tap_tab(void* ctx, event_t* e) { (void)ctx; (void)e; return show_page(1); }

// ---- 调频页：四位滚轮 <-> model 频率 ----------------------------------------
static char s_ts_opts[4][16];   // 各轮选项串缓存：与目标一致则不重建（避免打断滚动位置）


static void ts_read_digits(int32_t d[4]) {
    uint8_t i = 0;
    for (i = 0; i < 4; i++) {
        d[i] = (s_ts[i] != NULL) ? (int32_t)widget_get_value(s_ts[i]) : 0;
        if (d[i] < 0) d[i] = 0;
    }
}

static void sync_ts_options(int32_t d[4]) {
    radio_band_e band = radio_vm_get_band();
    int32_t vmin = (band == RADIO_BAND_FM) ? RADIO_FM_MIN / 10 : RADIO_AM_MIN;
    int32_t vmax = (band == RADIO_BAND_FM) ? RADIO_FM_MAX / 10 : RADIO_AM_MAX;
    const int32_t w[4] = {1000, 100, 10, 1};
    char opts[16];
    uint8_t i = 0;
    uint8_t j = 0;
    for (i = 0; i < 4; i++) {
        int32_t base = 0;
        int32_t lo = 0;
        int32_t hi = 9;
        for (j = 0; j < i; j++) base += d[j] * w[j];
        while (hi > 0 && base + hi * w[i] > vmax) {
            hi--;
        }
        while (lo < 9 && base + lo * w[i] + (w[i] - 1) < vmin) { // 用最大补全（低位全补9）
            lo++;
        }
        if (d[i] < lo || d[i] > hi) {
            d[i] = lo;   /* 越界位回退到允许区间最小值 */
        }
        tk_snprintf(opts, sizeof(opts), lo == hi ? "%d" : "%d-%d", lo, hi);
        if (s_ts[i] != NULL) {
            if (!tk_str_eq(opts, s_ts_opts[i])) {
                text_selector_set_options(s_ts[i], opts);
                tk_strncpy(s_ts_opts[i], opts, sizeof(s_ts_opts[i]) - 1);
            }
            if ((int32_t)widget_get_value(s_ts[i]) != d[i]) {
                widget_set_prop_int(s_ts[i], WIDGET_PROP_VALUE, d[i]);
            }
        }
    }
}

// 滚轮调整（用户滚动）：读各位数字 → 重建低位选项/纠正越界位 → 组合频率回写 model
// （sync_ts_options 内部 set_value 触发的 VALUE_CHANGED 由 s_ts_syncing 抑制）
static ret_t on_ts_changed(void* ctx, event_t* e) {
    int32_t d[4] = {0, 0, 0, 0};
    radio_band_e band = radio_vm_get_band();
    int32_t v = 0;
    (void)ctx; (void)e;
    if (s_ts_syncing) return RET_OK;   // 程序回填触发的 VALUE_CHANGED 不回写 model
    ts_read_digits(d);
    printf("on_ts_changed: %d %d %d %d\n", d[0], d[1], d[2], d[3]);
    s_ts_syncing = TRUE;
    sync_ts_options(d);
    printf("on_ts_changed after: %d %d %d %d\n", d[0], d[1], d[2], d[3]);
    s_ts_syncing = FALSE;
    v = d[0] * 1000 + d[1] * 100 + d[2] * 10 + d[3];
    return radio_vm_tune((uint16_t)((band == RADIO_BAND_FM) ? v * 10 : v));
}

// model 频率 → 四位滚轮回填（仅开弹层/换频段时调用；FREQ 事件不回写，避免与用户滚动打架）。
// model 频率已在区间内，选项按其数字重建、各位原值回选。
static void sync_selectors(void) {
    const radio_model_t* m = radio_vm_get_data();
    int32_t v = 0;
    int32_t d[4] = {0, 0, 0, 0};

    if (s_ts[0] == NULL) return;
    v = (m->band == RADIO_BAND_FM) ? (int32_t)(m->freq / 10) : (int32_t)m->freq;
    d[0] = v / 1000;
    d[1] = v / 100 % 10;
    d[2] = v / 10 % 10;
    d[3] = v % 10;
    s_ts_syncing = TRUE;
    sync_ts_options(d);
    s_ts_syncing = FALSE;
}

// 频段联动调频页：FM 三位整数+小数点+MHz / AM 四位整数+kHz
// （四位滚轮选项范围两频段一致 0-1/0-9/0-9/0-9，无需重建选项）
static void refresh_tune_page(void) {
    radio_band_e band = radio_vm_get_band();
    if (s_dot != NULL) widget_set_visible(s_dot, band == RADIO_BAND_FM, FALSE);
    if (s_tune_unit != NULL) widget_set_text_utf8(s_tune_unit, radio_vm_format_unit(band));
    sync_selectors();
}

// 弹层打开：归位列表页 + 页签图标态 + 滚轮按当前频率回填
// （显隐与焦点进出归 mode_ctrl 订阅 UI_FIELD_RADIO_SEARCH，这里只管内容复位）
static void on_overlay_opened(void) {
    show_page(0);
    refresh_tune_page();
}

// ---- 左面板刷新 -------------------------------------------------------------

static void refresh_freq(void) {
    radio_band_e band = radio_vm_get_band();
    const char* freq = radio_vm_format_freq(radio_vm_get_freq(), band);
    const char* band_str = (band == RADIO_BAND_FM) ? "FM" : "AM";
    const char* unit = radio_vm_format_unit(band);
    if (s_freq != NULL) widget_set_text_utf8(s_freq, freq);
    if (s_band != NULL) widget_set_text_utf8(s_band, band_str);
    if (s_unit != NULL) widget_set_text_utf8(s_unit, unit);
    /* 弹层左半复刻件同步（隐藏时不产生绘制，仅字符串写入） */
    if (s_r_freq != NULL) widget_set_text_utf8(s_r_freq, freq);
    if (s_r_band != NULL) widget_set_text_utf8(s_r_band, band_str);
    if (s_r_unit != NULL) widget_set_text_utf8(s_r_unit, unit);
}

// 行高亮跟随 station_index（opt_pill/opt_pill_on 样式切换）
static void refresh_row_styles(void) {
    const radio_model_t* m = radio_vm_get_data();
    uint8_t i = 0;
    for (i = 0; i < RADIO_LIST_MAX; i++) {
        if (s_rows[i] == NULL) continue;
        widget_set_prop_str(s_rows[i], WIDGET_PROP_STYLE,
                            ((int8_t)i == m->station_index) ? "radio_menu_item_on" : "radio_menu_item");
    }
    s_last_row_index = m->station_index;
}

static void rebuild_list(void) {
    const radio_model_t* m = radio_vm_get_data();
    char buf[48];
    uint8_t i = 0;
    uint8_t shown = 0;
    if (s_list == NULL) return;
    widget_destroy_children(s_list);
    shown = m->station_count > RADIO_LIST_MAX ? RADIO_LIST_MAX : m->station_count;
    for (i = 0; i < shown; i++) {
        widget_t* row = button_create(s_list, 0 , i * 52, 307, 52);
        widget_t* image = image_create(row, 0, 0, 307, 2);
        image_set_image(image, "radio_list_line");
        widget_set_prop_int(image, WIDGET_PROP_Y, 50);   

        tk_snprintf(buf, sizeof(buf), "%s %s", radio_vm_format_freq(m->stations[i].freq, m->band),
                    radio_vm_format_unit(m->band));
        widget_set_text_utf8(row, buf);

        widget_set_prop_str(row, WIDGET_PROP_STYLE,
                            ((int8_t)i == m->station_index) ? "radio_menu_item_on" : "radio_menu_item");
        s_rows[i] = row;
        widget_on(row, EVT_CLICK, on_row, (void*)(intptr_t)i);
        // 长按列表项 2s
        button_set_enable_long_press(row, TRUE);
        button_set_long_press_time (row, 2000);   
        widget_on(row, EVT_LONG_PRESS, on_row_long_press, (void*)(intptr_t)i);
    }
    for (i = shown; i < RADIO_LIST_MAX; i++) {
        s_rows[i] = NULL;
    }
    s_last_row_index = m->station_index;
}


static void update_play_icon(bool_t scanning) {
    const char* icon_n = scanning ? "icon_pause_n" : "icon_play_n";
    const char* icon_p = scanning ? "icon_pause_p" : "icon_play_p";
    if (s_play != NULL) {
        widget_set_style_str(s_play, "normal:icon", icon_n);
        widget_set_style_str(s_play, "pressed:icon", icon_p);
        widget_set_style_str(s_play, "focused:icon", icon_p);
    }
    if (s_r_play != NULL) {   // 弹层左半复刻件同步
        widget_set_style_str(s_r_play, "normal:icon", icon_n);
        widget_set_style_str(s_r_play, "pressed:icon", icon_p);
        widget_set_style_str(s_r_play, "focused:icon", icon_p);
    }
}

static void on_radio_change(void* ctx, const void* value) {
    radio_change_t* ch = (radio_change_t*)value;
    (void)ctx;
    if (ch == NULL || ch->value == NULL) return;
    switch (ch->field) {
    case RADIO_FIELD_FREQ:
        refresh_freq();
        // 换台（步进/点选/滚轮调频）只发 FREQ 不发 LIST：行高亮需跟随 station_index 变化
        if (s_last_row_index != radio_vm_get_data()->station_index) {
            refresh_row_styles();
        }
        // 滚轮跟随频率文本
        sync_selectors();
        break;
    case RADIO_FIELD_BAND:
        refresh_freq();
        refresh_tune_page();   // 单位/小数点切换；滚轮回填由紧随的 FREQ 事件完成
        break;
    case RADIO_FIELD_LIST:
        rebuild_list();
        break;
    case RADIO_FIELD_SCANNING: {
        bool_t scanning = *(const bool_t*)ch->value;
        /* 搜台开始自动展开弹层（触摸/按键同一数据源）；搜台结束保持展开——
         * 用户在列表页查看结果，关闭由 dk_radio 再点/切页完成 */
        if (scanning) {
            // ui_state_vm_set_radio_search(TRUE);
        }
        break;
    }
    case RADIO_FIELD_PLAYING:
        update_play_icon(*(const bool_t*)ch->value);
        break;
    default:
        break;
    }
}

// 弹层打开时内容复位（页签切换由用户点页签驱动，这里只兜"每次打开归位列表页"）
static void on_ui_state_change(void* ctx, const void* value) {
    const ui_state_change_t* ch = (const ui_state_change_t*)value;
    (void)ctx;
    if (ch == NULL || ch->value == NULL) return;
    if (ch->field == UI_FIELD_RADIO_SEARCH && *(const bool_t*)ch->value) {
        on_overlay_opened();
    }
}

ret_t radio_view_init(widget_t* win) {
    uint8_t i = 0;
    return_value_if_fail(win != NULL, RET_BAD_PARAMS);
    radio_vm_init();   // 先 init 再订阅：首次 init 会重置 emitter

    s_freq = widget_lookup(win, "lp_radio_freq", TRUE);
    s_band = widget_lookup(win, "lp_radio_band", TRUE);
    s_unit = widget_lookup(win, "lp_radio_unit", TRUE);
    s_prev = widget_lookup(win, "lp_radio_prev", TRUE);
    s_play = widget_lookup(win, "lp_radio_play", TRUE);
    s_next = widget_lookup(win, "lp_radio_next", TRUE);
    s_r_freq = widget_lookup(win, "rs_radio_freq", TRUE);
    s_r_band = widget_lookup(win, "rs_radio_band", TRUE);
    s_r_unit = widget_lookup(win, "rs_radio_unit", TRUE);
    s_r_prev = widget_lookup(win, "rs_radio_prev", TRUE);
    s_r_play = widget_lookup(win, "rs_radio_play", TRUE);
    s_r_next = widget_lookup(win, "rs_radio_next", TRUE);
    s_search_btn = widget_lookup(win, "rs_search_btn", TRUE);
    s_tap_btn = widget_lookup(win, "rs_tap_btn", TRUE);
    s_go_btn = widget_lookup(win, "rs_go", TRUE);
    s_list = widget_lookup(win, "rs_list", TRUE);
    s_body = widget_lookup(win, "rs_body", TRUE);
    slide_view_disable_drag(s_body);   // 弹层列表/调频两页只能经页签逻辑切换
    s_dot = widget_lookup(win, "rs_dot", TRUE);
    s_tune_unit = widget_lookup(win, "rs_unit", TRUE);
    s_ts[0] = widget_lookup(win, "rs_ts_1", TRUE);
    s_ts[1] = widget_lookup(win, "rs_ts_2", TRUE);
    s_ts[2] = widget_lookup(win, "rs_ts_3", TRUE);
    s_ts[3] = widget_lookup(win, "rs_ts_4", TRUE);

    MVVM_BIND_CLICK(s_prev, on_prev, NULL);
    MVVM_BIND_CLICK(s_play, on_play, NULL);
    MVVM_BIND_CLICK(s_next, on_next, NULL);
    MVVM_BIND_CLICK(s_r_prev, on_prev, NULL);   // 弹层左半复刻三键：与 lp_radio 同动作
    MVVM_BIND_CLICK(s_r_play, on_play, NULL);
    MVVM_BIND_CLICK(s_r_next, on_next, NULL);
    MVVM_BIND_CLICK(s_search_btn, on_search_tab, NULL);   // 页签：列表页
    MVVM_BIND_CLICK(s_tap_btn, on_tap_tab, NULL);         // 页签：调频页
    MVVM_BIND_CLICK(s_go_btn, on_search, NULL);           // 搜索按钮：自动搜台

    // 四位滚轮：滚动即调频（程序回填由 s_ts_syncing 抑制）
    for (i = 0; i < 4; i++) {
        if (s_ts[i] != NULL) {
            widget_on(s_ts[i], EVT_VALUE_CHANGED, on_ts_changed, NULL);
        }
    }

    MVVM_BIND(win, radio_vm_get_emitter(), on_radio_change);
    // ui_state_vm_init 已在 dock_view_init 完成（home_page 初始化顺序保证），可直接绑定
    MVVM_BIND(win, ui_state_vm_get_emitter(), on_ui_state_change);

    // model 全局态、扫描定时器不随页面销毁：init 拉一次播放态，
    // 否则重进页面时播放键图标保持默认直到下一次 PLAYING 事件
    update_play_icon(radio_vm_get_data()->playing);
    refresh_freq();
    refresh_tab_icons();
    sync_selectors();
    rebuild_list();
    return RET_OK;
}

ret_t radio_view_deinit(void) {
    uint8_t i = 0;
    s_freq = NULL;
    s_band = NULL;
    s_unit = NULL;
    s_prev = NULL;
    s_play = NULL;
    s_next = NULL;
    s_r_freq = NULL;
    s_r_band = NULL;
    s_r_unit = NULL;
    s_r_prev = NULL;
    s_r_play = NULL;
    s_r_next = NULL;
    s_search_btn = NULL;
    s_tap_btn = NULL;
    s_go_btn = NULL;
    s_list = NULL;
    s_body = NULL;
    s_dot = NULL;
    s_tune_unit = NULL;
    for (i = 0; i < 4; i++) s_ts[i] = NULL;
    for (i = 0; i < RADIO_LIST_MAX; i++) s_rows[i] = NULL;
    s_last_row_index = -2;
    s_ts_syncing = FALSE;
    memset(s_ts_opts, 0x00, sizeof(s_ts_opts));
    return RET_OK;
}
