// src/view/home_view/settings_view.c — 设置：左菜单 + 9 内容卡
// 逻辑层与新 XML（根节点 settings_view，）配套；
// 控件名 lookup 不到时 init 为安全空操作（s_root == NULL），仅作防御性兜底。
#include "settings_view.h"
#include "awtk.h"
#include "slide_view/slide_view.h"
#include "text_selector/text_selector.h"
#include "common.h"
#include "MVVM/viewModel/settings_vm.h"
#include "MVVM/viewModel/time_vm.h"
#include "MVVM/model/bt_model.h"
#include "view/home_view/focus_mgr.h"
#include "MVVM/core/binding.h"
#include "common/navigator.h"

// ------------------------------------------------------------------
// 文件级常量表（C89：全部静态初始化，不用 designated initializer）
// ------------------------------------------------------------------

/* 菜单项控件名，下标即 st_page_e（与 focus_mgr 的 s_settings_menu_names 同序） */
static const char* const s_menu_names[ST_PAGE_MAX] = {
    "st_menu_lang", "st_menu_sound", "st_menu_bt",
    "st_menu_display", "st_menu_system", "st_menu_time",
    "st_menu_alarm", "st_menu_bright", "st_menu_regen",
    "st_menu_unit",
};

/* 内容卡标题 = 字符串资源名（用 locale_info_tr 查词后 set 文本） */
static const char* const s_page_titles[ST_PAGE_MAX] = {
    "st_lang_title", "st_sound_title", "st_bt_title", "st_display_title",
    "st_system_title", "st_time_title", "st_alarm_title", "st_bright_title",
    "st_regen_title", "st_unit_title",
};

/* 互斥选项组：高亮 = opt_pill/opt_pill_on 样式切换 */
static const char* const s_lang_opts[] = { "st_lang_zh", "st_lang_en", "st_lang_ja" };
static const char* const s_disp_opts[] = { "st_disp_day", "st_disp_night" };
static const char* const s_alarm_opts[] = { "st_alarm_off", "st_alarm_low", "st_alarm_high" };
static const char* const s_brt_opts[] = { "st_brt_1", "st_brt_2", "st_brt_3" };
static const char* const s_regen_opts[] = { "st_regen_1", "st_regen_2" };
static const char* const s_unit_opts[] = { "st_unit_mile", "st_unit_km" };

/* 卡页首索引 → focus_mgr 卡域链(s_settings_card_names)的下标，链序为：
 * 0 st_lang_zh, 1 st_lang_en, 2 st_lang_ja, 3 st_volume_slider, 4 st_bt_switch,
 * 5 st_disp_day, 6 st_disp_night,
 * 7 st_time_12h, 8 st_time_24h,
 * 9 st_alarm_off, 10 st_alarm_low, 11 st_alarm_high,
 * 12 st_brt_1, 13 st_brt_2, 14 st_brt_3,
 * 15 st_regen_1, 16 st_regen_2。
 * 蓝牙页只留开关可聚焦（当前连接名 st_bt_dev 仅展示，无焦点）；
 * 时间页滚轮不设 focusable（SET 对 text_selector 无动作，避免按键死端，
 * 同收音机调频页取舍；调时靠触摸滚动，按键可切 12h/24h）。
 * -1 = 系统页只有 label，卡内无可聚焦控件，开卡不进卡域（焦点留在菜单域）。 */
static const int32_t s_card_first[ST_PAGE_MAX] = { 0, 3, 4, 5, -1, 7, 9, 12, 15, 17 };

typedef struct {
    const char* name;
    ret_t (*fn)(void*, event_t*);
} st_click_map_t;

/* 内容卡内各选项点击处理：每个动作一个薄壳，动作一目了然 */
static ret_t on_lang_zh(void* ctx, event_t* e) {
    (void)ctx; (void)e;
    return settings_vm_set_lang(SETTINGS_LANG_ZH);
}
static ret_t on_lang_en(void* ctx, event_t* e) {
    (void)ctx; (void)e;
    return settings_vm_set_lang(SETTINGS_LANG_EN);
}
static ret_t on_lang_ja(void* ctx, event_t* e) {
    (void)ctx; (void)e;
    return settings_vm_set_lang(SETTINGS_LANG_JA);
}
static ret_t on_bt_toggle(void* ctx, event_t* e) {
    bool_t next = FALSE;
    (void)ctx; (void)e;
    /* 以底层快照为当前态取反；图标不等此处，等底层回报（bt_model 轮询）后刷新 */
    next = bt_model_get_data()->switch_on ? FALSE : TRUE;
    return settings_vm_set_bluetooth(next);
}
static ret_t on_disp_day(void* ctx, event_t* e) {
    (void)ctx; (void)e;
    return settings_vm_set_display(SETTINGS_DISPLAY_DAY);
}
static ret_t on_disp_night(void* ctx, event_t* e) {
    (void)ctx; (void)e;
    return settings_vm_set_display(SETTINGS_DISPLAY_NIGHT);
}
static ret_t on_alarm_off(void* ctx, event_t* e) {
    (void)ctx; (void)e;
    return settings_vm_set_alarm(SETTINGS_ALARM_OFF);
}
static ret_t on_alarm_low(void* ctx, event_t* e) {
    (void)ctx; (void)e;
    return settings_vm_set_alarm(SETTINGS_ALARM_LOW);
}
static ret_t on_alarm_high(void* ctx, event_t* e) {
    (void)ctx; (void)e;
    return settings_vm_set_alarm(SETTINGS_ALARM_HIGH);
}
static ret_t on_brt_1(void* ctx, event_t* e) {
    (void)ctx; (void)e;
    return settings_vm_set_brightness(1);
}
static ret_t on_brt_2(void* ctx, event_t* e) {
    (void)ctx; (void)e;
    return settings_vm_set_brightness(2);
}
static ret_t on_brt_3(void* ctx, event_t* e) {
    (void)ctx; (void)e;
    return settings_vm_set_brightness(3);
}
static ret_t on_regen_1(void* ctx, event_t* e) {
    (void)ctx; (void)e;
    return settings_vm_set_regen_level(0);
}
static ret_t on_regen_2(void* ctx, event_t* e) {
    (void)ctx; (void)e;
    return settings_vm_set_regen_level(1);
}
static ret_t on_unit_mile(void* ctx, event_t* e) {
    (void)ctx; (void)e;
    return settings_vm_set_unit(SETTINGS_UNIT_MILE);
}
static ret_t on_unit_km(void* ctx, event_t* e) {
    (void)ctx; (void)e;
    return settings_vm_set_unit(SETTINGS_UNIT_KM);
}
static ret_t on_time_12h(void* ctx, event_t* e) {
    (void)ctx; (void)e;
    return settings_vm_set_time_format(1);
}
static ret_t on_time_24h(void* ctx, event_t* e) {
    (void)ctx; (void)e;
    return settings_vm_set_time_format(0);
}

/* 点击映射：init 时按名 lookup 并绑定，XML 未落地时 lookup NULL → 跳过 */
static const st_click_map_t s_clicks[] = {
    { "st_lang_zh",    on_lang_zh    },
    { "st_lang_en",    on_lang_en    },
    { "st_lang_ja",    on_lang_ja    },
    { "st_bt_switch",  on_bt_toggle  },
    { "st_disp_day",   on_disp_day   },
    { "st_disp_night", on_disp_night },
    { "st_alarm_off",  on_alarm_off  },
    { "st_alarm_low",  on_alarm_low  },
    { "st_unit_mile",  on_unit_mile  },
    { "st_unit_km",    on_unit_km    },
    { "st_alarm_high", on_alarm_high },
    { "st_brt_1",      on_brt_1      },
    { "st_brt_2",      on_brt_2      },
    { "st_brt_3",      on_brt_3      },
    { "st_regen_1",    on_regen_1    },
    { "st_regen_2",    on_regen_2    },
    { "st_time_12h",   on_time_12h   },
    { "st_time_24h",   on_time_24h   },
};

// ------------------------------------------------------------------
// 文件级状态
// ------------------------------------------------------------------

static widget_t* s_root = NULL;
static widget_t* s_menu_scroll = NULL;
static widget_t* s_card_title = NULL;
static widget_t* s_card_slider = NULL;
static widget_t* s_menu_items[ST_PAGE_MAX];
static widget_t* s_time_hour = NULL;    // 时间页滚轮：时（options 按制式 00-23/00-11 重建）
static widget_t* s_time_min = NULL;     // 时间页滚轮：分（00-59 文本项，value=索引即分钟）
static bool_t s_wheel_syncing = FALSE;  // 程序回填滚轮时抑制 VALUE_CHANGED 回写 model
static bool_t s_time_page_active = FALSE;  // 停留在时间设置页：屏蔽外部事件对滚轮的回填抢占
static uint8_t s_time_fmt_cache = 0xFF;    // 时滚轮 options 对应的制式（0xFF 强制下次重建）
static st_page_e s_current_page = ST_PAGE_LANG;

// ------------------------------------------------------------------
// 内部辅助
// ------------------------------------------------------------------

/* 互斥组高亮：on_index 命中项换 on 样式，其余换普通样式。
 * 用 WIDGET_PROP_STYLE 整体换 style 名（主题里两态样式均已定义），lookup NULL 安全 */
static void pill_group(const char* const* names, uint32_t num, uint32_t on_index) {
    uint32_t i = 0;
    for (i = 0; i < num; i++) {
        widget_t* w = widget_lookup(s_root, names[i], TRUE);
        if (w == NULL) continue;
        widget_set_prop_str(w, WIDGET_PROP_STYLE, (i == on_index) ? "opt_pill_on" : "opt_pill");
    }
}

/* 按制式重建时滚轮 options。
 *
 * 【24h ↔ 12h 转换总则】model/vehicle 内部恒为 24h（0-23），换算只发生在显示/编辑层：
 *   24h → 12h 显示：0→12；1..12 原值；13..23 → 值-12（与顶栏 time_vm convert_hour 同式）
 *   12h → 24h 内部：钟面 D∈{12,01..11} 对应滚轮 value V∈0..11（D==12 即 V==0）；
 *                   实际小时 = V + (raw>=12 ? 12 : 0)——无 AM/PM 选择器，滚轮只调
 *                   半天内的小时，上/下午归属沿用当前时间（见 on_time_wheel_changed）
 *
 * 【为什么 value 还是 0-11】12h 钟面没有"0"但有"12"，两者的都是"那一天的第 0 个
 * 半天小时"——用 V=0 统一编号，显示文本由 options 的 value:text 对翻译（0→"12"）。
 * 这样回填(h=raw%12)/写回(V→实际小时)始终以 value 为准，与显示文本解耦，顶栏
 * convert_hour 渲染同一规则，三处口径一致。
 *
 * 24h：start=0 共 24 项，value 即小时（00..23）。
 * 重建后由 sync_time_wheels 回填当前值；s_wheel_syncing 抑制重建过程的 VALUE_CHANGED */
static void rebuild_time_hour_options(uint8_t fmt) {
    if (s_time_hour == NULL) return;
    s_wheel_syncing = TRUE;
    text_selector_reset_options(s_time_hour);
    if (fmt == 1) {
        text_selector_parse_options(s_time_hour,
            "0:12;1:01;2:02;3:03;4:04;5:05;6:06;7:07;8:08;9:09;10:10;11:11");
    } else {
        text_selector_set_range_options_ex(s_time_hour, 0, 24, 1, "%02d");   /* 00..23 */
    }
    s_time_fmt_cache = fmt;
    s_wheel_syncing = FALSE;
}

/* 时间滚轮 ← model 原始时间（24h 量纲）：12h 制下 V = raw%12（0-11 编号，0 即钟面
 * "12"），分不变。仅与滚轮当前值不同才回填（时间 emitter 冒泡含 colon 闪烁 2次/秒，
 * 值相等直接跳过）；s_wheel_syncing 抑制回填期间的 VALUE_CHANGED 回写，
 * 避免"回填→事件→再写 model"回环 */
static void sync_time_wheels(void) {
    int32_t h = 0;
    int32_t m = 0;
    if (s_time_hour == NULL || s_time_min == NULL) return;
    time_vm_get_raw_time(&h, &m);
    if (s_time_fmt_cache == 1) {
        h %= 12;   /* 12h 制滚轮 0-11 */
    }
    s_wheel_syncing = TRUE;
    if ((int32_t)widget_get_value(s_time_hour) != h) {
        widget_set_prop_int(s_time_hour, WIDGET_PROP_VALUE, h);
    }
    if ((int32_t)widget_get_value(s_time_min) != m) {
        widget_set_prop_int(s_time_min, WIDGET_PROP_VALUE, m);
    }
    s_wheel_syncing = FALSE;
}

/* 蓝牙卡名称区：本机名常显（未就绪占位 "-"），对方设备名仅连接时显示
 * （panel_text 样式随主题自适应黑/白天）。数据由 bt_model 500ms 轮询——
 * 页面初开时 BT 库可能未就绪，靠 emitter 推送晚到刷新 */
static void refresh_bt_names(void) {
    const bt_model_t* bt = bt_model_get_data();
    widget_t* w = NULL;

    if (bt == NULL) return;
    w = widget_lookup(s_root, "st_bt_local", TRUE);
    if (w != NULL) {
        widget_set_text_utf8(w, bt->local_name[0] ? bt->local_name : "----");
    }
    w = widget_lookup(s_root, "st_bt_dev", TRUE);
    if (w != NULL) {
        bool_t show = bt->connected && bt->phone_name[0] != '\0';
        widget_set_visible(w, show, FALSE);
        if (show) {
            widget_set_text_utf8(w, bt->phone_name);
        }
    }
}

/* 蓝牙开关图标：只认 bt_model 底层快照（点击后等底层回报才翻转，不做乐观刷新）。
 * 由 bt_model emitter 与 refresh_all 双路调用，任何路径绘制取的都是同一快照值 */
static void refresh_bt_switch_icon(void) {
    const bt_model_t* bt = bt_model_get_data();
    widget_t* w = NULL;
    const char* sw_icon = NULL;

    if (bt == NULL) return;
    w = widget_lookup(s_root, "st_bt_switch", TRUE);
    if (w == NULL) return;
    sw_icon = bt->switch_on ? "icon_switch_on" : "icon_switch_off";
    widget_set_style_str(w, "normal:icon", sw_icon);
    widget_set_style_str(w, "pressed:icon", sw_icon);
    widget_set_style_str(w, "focused:icon", sw_icon);
}

static void on_bt_model_change(void* ctx, const void* value) {
    (void)ctx;
    (void)value;
    refresh_bt_names();
    refresh_bt_switch_icon();
}

/* 全量刷一遍设置域：由 init 快照和 settings emitter 事件驱动。
 * 主题里本 SDK 无 tr() 宏，用 locale_info_tr(locale_info(), key)（与 update_view 一致） */
static void refresh_all(void) {
    const settings_model_t* m = NULL;
    widget_t* w = NULL;
    uint32_t brt_on = 1;

    if (s_root == NULL) return;
    m = settings_vm_get_data();

    /* 卡标题跟随语言：open_page 只在切页时写标题，语言切换（locale 变化）须重查词。
     * tr_text 控件由 EVT_LOCALE_CHANGED 自动重翻，C 写死的标题不在此列 */
    if (s_card_title != NULL) {
        widget_set_text_utf8(s_card_title,
                             locale_info_tr(locale_info(), s_page_titles[s_current_page]));
    }

    /* 语言高亮：LANG_ZH=0/LANG_EN=1/LANG_JA=2，枚举值即组内下标 */
    pill_group(s_lang_opts, (uint32_t)(sizeof(s_lang_opts) / sizeof(s_lang_opts[0])),
               (uint32_t)m->lang);
    /* 显示高亮：本 UI 只提供日/夜两项，NIGHT 落第 1 项，DAY/AUTO 兜底落第 0 项 */
    pill_group(s_disp_opts, (uint32_t)(sizeof(s_disp_opts) / sizeof(s_disp_opts[0])),
               (m->display == SETTINGS_DISPLAY_NIGHT) ? 1u : 0u);
    /* 报警高亮：OFF/LOW/HIGH 枚举值即组内下标（set 时已校验 0-2） */
    pill_group(s_alarm_opts, (uint32_t)(sizeof(s_alarm_opts) / sizeof(s_alarm_opts[0])),
               (uint32_t)m->alarm);
    /* 亮度高亮：三档 pill 对应 1/2/3，越界值收敛（<1→1 档，>3→3 档） */
    if (m->brightness >= 3) {
        brt_on = 2;
    } else if (m->brightness <= 1) {
        brt_on = 0;
    } else {
        brt_on = 1;
    }
    pill_group(s_brt_opts, (uint32_t)(sizeof(s_brt_opts) / sizeof(s_brt_opts[0])), brt_on);
    
    /* 能量回馈高亮：两档 pill 对应 1/2，越界值收敛（<1→1 档，>2→2 档） */
    pill_group(s_regen_opts, (uint32_t)(sizeof(s_regen_opts) / sizeof(s_regen_opts[0])),
               (m->regen_level == 0) ? 0u : 1u);

    /* 单位高亮：英制落第 0 项，公制(KM)兜底落第 1 项（组序 英制/公制） */
    pill_group(s_unit_opts, (uint32_t)(sizeof(s_unit_opts) / sizeof(s_unit_opts[0])),
               (m->unit == SETTINGS_UNIT_MILE) ? 0u : 1u);

    /* 时间制式分段开关高亮：st_seg_on=当前制式（0=24h 1=12h，与 model 同量纲） */
    w = widget_lookup(s_root, "st_time_12h", TRUE);
    if (w != NULL) {
        widget_set_prop_str(w, WIDGET_PROP_STYLE, m->time_format ? "st_seg_on" : "st_seg");
    }
    w = widget_lookup(s_root, "st_time_24h", TRUE);
    if (w != NULL) {
        widget_set_prop_str(w, WIDGET_PROP_STYLE, m->time_format ? "st_seg" : "st_seg_on");
    }
    /* 时间制式选中态图片 */
    w = widget_lookup(s_root, "st_time_seg_on", TRUE);
    if (w != NULL) {
        widget_set_prop_str(w, WIDGET_PROP_IMAGE,
                            m->time_format ? "time_12h_selected" : "time_24h_selected");
        widget_set_visible(w, TRUE, FALSE);
    }
    /* 时间滚轮：制式变化 → 重建时滚轮范围（12h:00-11 / 24h:00-23）并回填一次；
     * 其余 settings 事件不回填——停留在时间页时不受外部刷新抢占（用户正在调整） */
    if (m->time_format != s_time_fmt_cache) {
        rebuild_time_hour_options(m->time_format);
        sync_time_wheels();
    } else if (!s_time_page_active) {
        sync_time_wheels();
    }

    /* 蓝牙开关图标：bt_model 底层快照驱动（不读 model.bluetooth），见 refresh_bt_switch_icon */
    refresh_bt_switch_icon();

    /* 音量滑块：widget_set_prop_int(WIDGET_PROP_VALUE) 走 slider_set_value，
     * 值变化会派发 EVT_VALUE_CHANGED → on_volume_changed 里与 model 比值后再回写，
     * 相同值不写，编程设值不会形成回环 */
    w = widget_lookup(s_root, "st_volume_slider", TRUE);
    if (w != NULL) {
        widget_set_prop_int(w, WIDGET_PROP_VALUE, (int32_t)m->volume);
    }

    /* 音量数值 label：单向显示 model 值（与 slider 同源同刷新链，不回写） */
    w = widget_lookup(s_root, "st_volume_value", TRUE);
    if (w != NULL) {
        char buf[8] = {0};
        tk_snprintf(buf, sizeof(buf), "%u", (unsigned)m->volume);
        widget_set_text_utf8(w, buf);
    }

    /* 蓝牙卡名称区（本机名/对方设备名）：bt_model 快照驱动，见 refresh_bt_names */
    refresh_bt_names();
}

static void on_settings_change(void* ctx, const void* value) {
    (void)ctx;
    (void)value;
    refresh_all();
}

/* 菜单项点击：ctx = 页序号 */
static ret_t on_menu_item(void* ctx, event_t* e) {
    (void)e;
    return settings_view_open_page((st_page_e)(intptr_t)ctx);
}

/* 系统页透明按钮（st_sys_hidden，视觉不可见）：5s 内连点 10 次进隐藏功能页。
 * 首击起算时间窗，超窗从当前重新计数；达成即切页并复位计数 */
static ret_t on_sys_hidden(void* ctx, event_t* e) {
    static uint32_t count = 0;
    static uint64_t first_tick = 0;
    uint64_t now = time_now_ms();
    (void)ctx;
    (void)e;
    if (now - first_tick > 5000) {
        count = 0;
        first_tick = now;
    }
    if (++count >= 10) {
        count = 0;
        log_debug("settings: hidden page triggered\n");
        return navigator_switch_to(HIDDEN_PAGE, FALSE);
    }
    return RET_OK;
}

/* 时间滚轮滚动（触摸）→ 实际小时：
 *   24h：V 即小时（0-23）；
 *   12h：实际小时 = V + (raw>=12 ? 12 : 0)——滚轮只编辑半天内的小时（0-11），
 *        上/下午归属沿用当前时间。例：下午 15:30（raw=15）滚到"05"（V=5）→ 写 17:30，
 *        顶栏 convert_hour(17)=05；滚到"12"（V=0）→ 写 12:30，顶栏显示 12。
 * 写回时间 model → vehicle_set_time → time_vm 轮询重发 → 顶栏与本页同步刷新 */
static ret_t on_time_wheel_changed(void* ctx, event_t* e) {
    int32_t h = 0;
    int32_t m = 0;
    int32_t raw_h = 0;
    (void)ctx; (void)e;
    if (s_wheel_syncing) return RET_OK;
    if (s_time_hour == NULL || s_time_min == NULL) return RET_OK;
    h = (int32_t)widget_get_value(s_time_hour);
    m = (int32_t)widget_get_value(s_time_min);
    if (s_time_fmt_cache == 1) {
        time_vm_get_raw_time(&raw_h, NULL);
        h += (raw_h >= 12) ? 12 : 0;
    }
    return time_vm_set_time(h, m);
}

/* 时间 emitter（与顶栏同源，colon 闪烁 2次/秒也会冒泡）：停留在时间设置页时
 * 不回填——用户正在滚动调整，外部时间事件会抢占滚轮；非激活态静默跟随 */
static void on_raw_time_changed(void* ctx, const void* value) {
    (void)ctx; (void)value;
    if (s_root == NULL) return;
    if (!s_time_page_active) sync_time_wheels();
}

// ------------------------------------------------------------------
// 对外接口
// ------------------------------------------------------------------

/* 音量滑块 EVT_VALUE_CHANGED（不是点击）：拖动松手/键盘/编程设值后触发。
 * 仅当与 model 当前值不同才回写——refresh_all 编程设值同样走 slider_set_value
 * 触发本回调，比值相等直接忽略，避免"设值→事件→再设值"回环 */
static ret_t on_volume_changed(void* ctx, event_t* e) {
    widget_t* slider = (widget_t*)ctx;
    uint8_t v = 0;
    (void)e;
    if (slider == NULL) return RET_OK;
    /* 本 SDK widget_get_value 返回 float_t，取整后回写（model 内部再钳制 0-100） */
    v = (uint8_t)tk_roundi(widget_get_value(slider));
    if (v != settings_vm_get_data()->volume) {
        settings_vm_set_volume(v);
    }
    return RET_OK;
}

// ------------------------------------------------------------------
// 对外接口
// ------------------------------------------------------------------

ret_t settings_view_init(widget_t* win) {
    uint32_t i = 0;
    uint32_t n = 0;
    widget_t* slider = NULL;
    widget_t* hidden_btn = NULL;

    return_value_if_fail(win != NULL, RET_BAD_PARAMS);

    /* 重复 init 兜底：先把状态清干净再继续。
     * 订阅(MVVM_BIND/EVT_VALUE_CHANGED)不在此退订——同一窗口重复 init 会双订阅，
     * 但两个 handler 均幂等且订阅随窗口 EVT_DESTROY 释放，与 radio_view 惯例一致 */
    settings_view_deinit();

    s_root = widget_lookup(win, "settings_view", TRUE);
    if (s_root == NULL) {
        /* 防御性兜底（新 XML 已落地，正常构建查得到）：缺控件时设置域整体空操作，
         * 聚焦/模式控制不受影响 */
        return RET_OK;
    }

    s_menu_scroll = widget_lookup(s_root, "st_menu_scroll", TRUE);
    s_card_title  = widget_lookup(s_root, "st_card_title", TRUE);
    s_card_slider = widget_lookup(s_root, "st_card_slider", TRUE);
    slide_view_disable_drag(s_card_slider);   // 设置卡只能经菜单逻辑下钻切换

    for (i = 0; i < (uint32_t)ST_PAGE_MAX; i++) {
        s_menu_items[i] = widget_lookup(s_root, s_menu_names[i], TRUE);
        MVVM_BIND_CLICK(s_menu_items[i], on_menu_item, (void*)(intptr_t)i);
    }

    n = (uint32_t)(sizeof(s_clicks) / sizeof(s_clicks[0]));
    for (i = 0; i < n; i++) {
        widget_t* w = widget_lookup(s_root, s_clicks[i].name, TRUE);
        MVVM_BIND_CLICK(w, s_clicks[i].fn, NULL);
    }

    /* 先 init 再订阅：首次 init 会重置 emitter，顺序反了订阅被静默清空 */
    settings_vm_init();
    MVVM_BIND(win, settings_vm_get_emitter(), on_settings_change);
    /* time_vm_init 在 home_page 先于本 init 执行（emitter 已建立），订阅安全 */
    MVVM_BIND(win, time_vm_get_time_emitter(), on_raw_time_changed);
    /* bt_model_init 在 home_page 先于本 init 执行（emitter 已建立），订阅安全 */
    MVVM_BIND(win, bt_model_get_emitter(), on_bt_model_change);

    /* 时间滚轮：滚动即调时（程序回填由 s_wheel_syncing 抑制） */
    s_time_hour = widget_lookup(s_root, "st_time_hour", TRUE);
    s_time_min = widget_lookup(s_root, "st_time_min", TRUE);
    if (s_time_hour != NULL) {
        widget_on(s_time_hour, EVT_VALUE_CHANGED, on_time_wheel_changed, NULL);
    }
    if (s_time_min != NULL) {
        widget_on(s_time_min, EVT_VALUE_CHANGED, on_time_wheel_changed, NULL);
    }

    slider = widget_lookup(s_root, "st_volume_slider", TRUE);
    if (slider != NULL) {
        widget_on(slider, EVT_VALUE_CHANGING, on_volume_changed, slider);
    }

    /* 系统页透明隐藏入口（纯触摸，不进焦点链） */
    hidden_btn = widget_lookup(s_root, "st_sys_hidden", TRUE);
    if (hidden_btn != NULL) {
        widget_on(hidden_btn, EVT_CLICK, on_sys_hidden, NULL);
    }

    refresh_all();
    overlay_set_active(s_root, FALSE);   // 隐藏+解除拦截：否则吞掉覆盖区（含 rp_slider）触摸
    return RET_OK;
}

/* 菜单项高亮：当前页项 on 样式，其余普通样式（show_menu 与 open_page 共用，
 * 点击菜单项后高亮须立即跟随——此前只有 show_menu 刷，点击路径漏刷） */
static void refresh_menu_styles(void) {
    uint32_t i = 0;
    for (i = 0; i < (uint32_t)ST_PAGE_MAX; i++) {
        if (s_menu_items[i] == NULL) continue;
        widget_set_prop_str(s_menu_items[i], WIDGET_PROP_STYLE,
                            (i == (uint32_t)s_current_page) ? "st_menu_item_on" : "st_menu_item");
    }
}

ret_t settings_view_show_menu(void) {
    if (s_root == NULL) return RET_FAIL;

    s_time_page_active = FALSE;   // 归位菜单页即离开时间卡：恢复外部回填
    overlay_set_active(s_root, TRUE);
    if (s_card_slider != NULL) {
        /* 对齐到当前页而非硬编码 0：slider 无独立菜单页（菜单是左侧 scroll_view），
         * 索引 0 即语言卡。首次进设置 s_current_page==slider 值(0)为无操作；
         * 从内容卡 back 回菜单时卡片停留当前页，不跳回语言页 */
        slide_view_set_active_ex(s_card_slider, (uint32_t)s_current_page, FALSE);
    }
    /* 菜单项高亮跟随上次停留页 */
    refresh_menu_styles();
    return focus_mgr_enter_scope(FOCUS_SCOPE_SETTINGS_MENU);
}

ret_t settings_view_open_page(st_page_e page) {
    const char* title = NULL;
    if (s_root == NULL || (int32_t)page < 0 || page >= ST_PAGE_MAX) {
        return RET_BAD_PARAMS;
    }
    s_current_page = page;
    refresh_menu_styles();   // 菜单高亮跟随点击项（触摸/按键同路径）

    /* 时间页激活标志：仅在切入时同步一次滚轮（含按当前制式重建 options），
     * 停留期间屏蔽外部时间事件/settings 刷新的回填抢占，离开（切其它页/收起）复位 */
    if (page == ST_PAGE_TIME) {
        s_time_page_active = TRUE;
        if (settings_vm_get_data()->time_format != s_time_fmt_cache) {
            rebuild_time_hour_options(settings_vm_get_data()->time_format);
        }
        sync_time_wheels();
    } else {
        s_time_page_active = FALSE;
    }

    if (s_card_title != NULL) {
        title = locale_info_tr(locale_info(), s_page_titles[page]);
        widget_set_text_utf8(s_card_title, title);
    }
    if (s_card_slider != NULL) {
        slide_view_set_active_ex(s_card_slider, (uint32_t)page, FALSE);   // 直接切换不出动画
    }
    /* 系统页无卡内控件：不进卡域，焦点留在菜单域 */
    if (s_card_first[page] < 0) {
        return RET_OK;
    }
    /* enter_scope_at：从页首索引环形找第一个可聚焦项（slide_view 非活动页控件
     * 会被"链式有效可见"检查跳过），无可聚焦项返回 RET_FAIL 不进入 */
    return focus_mgr_enter_scope_at(FOCUS_SCOPE_SETTINGS_CARD, s_card_first[page]);
}

ret_t settings_view_hide(void) {
    if (s_root == NULL) return RET_FAIL;
    s_time_page_active = FALSE;          // 收起设置域即离开时间卡：恢复外部回填
    overlay_set_active(s_root, FALSE);   // 隐藏+解除拦截
    /* 不动焦点：退出设置模式的弹出由 mode_ctrl/按键桥统一负责 */
    return RET_OK;
}

/* 系统页 SN/版本文本刷新：沿用旧 set_view/device.c 的 refresh_sn/ver/mcu 逻辑
 * （入参判空 + 控件查不到即空操作），控件名换成新 XML 的 st_sys_*；
 * 不在 init 时缓存控件指针——s_root 销毁后迟到调用靠判空兜底 */
static ret_t settings_view_refresh_sys_text(const char* name, const char* text) {
    widget_t* w = NULL;
    if (s_root == NULL || text == NULL) return RET_OK;
    w = widget_lookup(s_root, name, TRUE);
    if (w == NULL) return RET_OK;
    return widget_set_text_utf8(w, text);
}

ret_t settings_view_refresh_sn(const char* sn) {
    return settings_view_refresh_sys_text("st_sys_sn", sn);
}

ret_t settings_view_refresh_ver(const char* ver) {
    return settings_view_refresh_sys_text("st_sys_ver", ver);
}

ret_t settings_view_refresh_mcu(const char* mcu) {
    return settings_view_refresh_sys_text("st_sys_mcu", mcu);
}

ret_t settings_view_deinit(void) {
    uint32_t i = 0;
    s_root = NULL;
    s_menu_scroll = NULL;
    s_card_title = NULL;
    s_card_slider = NULL;
    s_time_hour = NULL;
    s_time_min = NULL;
    s_wheel_syncing = FALSE;
    s_time_page_active = FALSE;
    s_time_fmt_cache = 0xFF;   // 下次 init 按 model 制式强制重建时滚轮
    for (i = 0; i < (uint32_t)ST_PAGE_MAX; i++) s_menu_items[i] = NULL;
    s_current_page = ST_PAGE_LANG;
    return RET_OK;
}
