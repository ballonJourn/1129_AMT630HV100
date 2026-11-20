// src/view/home_view/focus_mgr.c — 轻量焦点管理器实现
// 规则见 focus_mgr.h 头注释：
//  - 根域环：dock 3 项 + 右列 3 项 = 6 项扁平链，UP/DOWN 环形互跳（dock 末项↓→右列首项），域内记忆位置；
//  - 压栈域：只能 SET 下钻(enter_scope)/BACK 弹出(back)，永远不会被 UP/DOWN 从根域直接移入；
//  - 触摸点击：focus_mgr_sync 同步焦点位置与当前域（跟随命中控件），不压栈/弹栈；
//  - 确认：对焦点控件派发 EVT_CLICK（按键与触摸同一路径，enable/sensitive 门槛与触摸一致）。
// 全模块 NULL 安全：home_page.xml（Task 15 落地）之前所有 lookup 返回 NULL，
// 此时 init/move/confirm/back/enter_scope/sync 均为无操作，不会崩溃。
#include "focus_mgr.h"
#include "awtk.h"

#include <string.h>

#define FOCUS_ROOT_NUM 6 /* dock 3 + 右列 3 */

/* 取数组元素个数（不用 designated initializer，MSVC C 模式兼容） */
#define FOCUS_CNT(a) (uint32_t)(sizeof(a) / sizeof((a)[0]))


/*
 * 控件名对应 design/default/ui/home_page.xml。
 * 根域环控件名：dock 3项 + 右列 3项，扁平链顺序即 UP/DOWN 环形顺序。
 */
static const char* s_root_names[FOCUS_ROOT_NUM] = {
    "dk_music", "dk_radio", "dk_phone",
    "rc_ac", "rc_light", "rc_settings",
}; //FOCUS_SCOPE_ROOT

/*
 * 控件名对应 design/default/ui/home_page.xml。
 * 各压栈域的控件名链（按 XML 树序 = 上下顺序）。
 */
static const char* s_left_panel_names[] = {
    "lp_music_prev", "lp_music_play", "lp_music_next",
    "lp_radio_prev", "lp_radio_play", "lp_radio_next",
    "lp_phone_accept", "lp_phone_end", "lp_phone_call_icon",
};//FOCUS_SCOPE_LEFT_PANEL

static const char* s_right_panel_names[] = {
    "rp_ac_off",  "rp_ac_vent", "rp_ac_cool",  "rp_ac_heat",  "rp_ac_demist",
     "rp_fan_1",  "rp_fan_2",  "rp_fan_3", 
    "rp_air_external", "rp_air_internal",
    "rp_lt_auto", "rp_lt_low", "rp_lt_position", "rp_lt_close",
};//FOCUS_SCOPE_RIGHT_PANEL

static const char* s_settings_menu_names[] = {
    "st_menu_lang", "st_menu_sound", "st_menu_bt", "st_menu_display",
    "st_menu_system", "st_menu_time", "st_menu_bright",
    "st_menu_regen", "st_menu_parking", "st_menu_unit",
};//FOCUS_SCOPE_SETTINGS_MENU（链序=菜单视觉顺序，驻车电源项在 能量回馈/单位 之间）

static const char* s_settings_card_names[] = {
    "st_lang_zh", "st_lang_en", "st_lang_ja",
    "st_volume_slider",
    "st_bt_switch",
    "st_disp_day", "st_disp_night",
    "st_time_12h", "st_time_24h",
    "st_brt_1", "st_brt_2", "st_brt_3",
    "st_regen_1", "st_regen_2",
    "st_unit_mile", "st_unit_km",
    "st_park_epb", "st_park_power",
};//FOCUS_SCOPE_SETTINGS_CARD（16/17 = 驻车电源页，settings_view s_card_first[ST_PAGE_PARKING]=16）

static const char* s_search_names[] = {
    "rs_search_btn", "rs_tap_btn", "rs_go",
};//FOCUS_SCOPE_RADIO_SEARCH

typedef struct {
    const char** names;
    uint32_t num;
    int32_t last_index; /* 每个域的记忆点 */
} scope_chain_t;

/* 不用 designated initializer（MSVC C 模式兼容），由 init_chain_table() 在 focus_mgr_init 时填表 */
static scope_chain_t s_chains[FOCUS_SCOPE_MAX];

static widget_t* s_win = NULL;        
static focus_scope_e s_scope = FOCUS_SCOPE_ROOT;    //当前域
static int32_t s_root_index = 0;                    //根域索引
static int32_t s_scope_index = 0;                   //压栈域索引
static bool_t s_click_sync_attached = FALSE; /* 全窗点击钩子已注册标记（防重复注册） */

/* ---------------------------------------------------------------- */
/* 内部辅助                                                         */
/* ---------------------------------------------------------------- */

/* 压栈域链表取控件：scope/index 越界或窗口未初始化返回 NULL */
static widget_t* chain_widget(focus_scope_e scope, int32_t index) {
    if (s_win == NULL || scope <= FOCUS_SCOPE_ROOT || scope >= FOCUS_SCOPE_MAX) {
        return NULL;
    }
    if (s_chains[scope].names == NULL || index < 0 || (uint32_t)index >= s_chains[scope].num) {
        return NULL;
    }
    return widget_lookup(s_win, s_chains[scope].names[index], TRUE);
}

/* 根域环取控件：越界或窗口未初始化返回 NULL */
static widget_t* root_widget(int32_t index) {
    if (s_win == NULL || index < 0 || index >= FOCUS_ROOT_NUM) {
        return NULL;
    }
    return widget_lookup(s_win, s_root_names[index], TRUE);
}

/* 焦点样式开关：w==NULL 直接返回（XML 未落地时全模块无操作的基础） */
static void set_focused(widget_t* w, bool_t on) {
    if (w == NULL) {
        return;
    }
    widget_set_focusable(w, on);
    widget_set_focused(w, on);
    widget_invalidate(w, NULL);
}

/*
 * 链式有效可见：slide_view 容器里只有 active 页子树对外实际可见。AWTK 不会把
 * 非活动页子控件 visible 置 FALSE（slide_view 仅在 get/set_prop 处理 active/value，
 * 页内控件 own-flag 恒 TRUE），焦点链若只看 widget_get_visible 会走进隐藏页——
 * 按键可聚焦/确认到看不见的控件。故沿祖先链检查 slide_view：
 * 控件所在顶层子页 index != 容器 value（active 页索引）即视为不可见。
 * 注：按 vt->type 识别而非 vtable 标志——本工程编译所用的 AWTK SDK（D:\AWStudio）
 * vtable 无 only_active_child_visible 成员（那是新版源码才有的字段）。
 */
static bool_t chain_visible(widget_t* w) {
    widget_t* it = w;
    while (it != NULL && it->parent != NULL) {
        widget_t* parent = it->parent;
        if (parent->vt != NULL && parent->vt->type != NULL &&
            tk_str_eq(parent->vt->type, WIDGET_TYPE_SLIDE_VIEW)) {
            widget_t* top = it;
            int32_t active = (int32_t)widget_get_value(parent); /* slide_view: value = active 页索引 */
            int32_t idx = 0;
            while (top->parent != parent) {
                top = top->parent;
            }
            idx = widget_index_of(top);
            if (idx != active) {
                return FALSE;
            }
        }
        it = parent;
    }
    return TRUE;
}

/* 可聚焦三要素 + 链式有效可见（visible/enable/sensitive 为 own-flag，
 * 与 AWTK 触摸路由的 widget_find_target_default 门槛对齐；chain_visible 补足
 * own-flag 覆盖不到的 slide_view 隐藏页） */
static bool_t focusable_now(widget_t* w) {
    return w != NULL && widget_get_visible(w) && widget_get_enable(w) &&
           widget_get_sensitive(w) && chain_visible(w);
}

/* 清除当前焦点（模块自跟踪位置）；查不到控件时同样无操作 */
static void clear_current_focus(void) {
    set_focused(focus_mgr_focused_widget(), FALSE);
}

/* 焦点落到根域环第 index 项：clear → 记忆 s_root_index → set_focused */
static void focus_root_at(int32_t index) {
    clear_current_focus();
    s_root_index = index;
    set_focused(root_widget(index), TRUE);
}

/* 焦点落到压栈域 scope 第 index 项：控件查不到则拒绝（不切换，保持原状） */
static ret_t focus_scope_at(focus_scope_e scope, int32_t index) {
    widget_t* w = chain_widget(scope, index);
    if (w == NULL) {
        return RET_FAIL;
    }
    clear_current_focus();
    s_scope = scope;
    s_scope_index = index;
    s_chains[scope].last_index = index;
    set_focused(w, TRUE);
    return RET_OK;
}

/* 填域链表：names/num 填表，last_index 统一清零（不用 designated initializer） */
static void init_chain_table(void) {
    memset(s_chains, 0, sizeof(s_chains));

    s_chains[FOCUS_SCOPE_LEFT_PANEL].names = s_left_panel_names;
    s_chains[FOCUS_SCOPE_LEFT_PANEL].num = FOCUS_CNT(s_left_panel_names);

    s_chains[FOCUS_SCOPE_RIGHT_PANEL].names = s_right_panel_names;
    s_chains[FOCUS_SCOPE_RIGHT_PANEL].num = FOCUS_CNT(s_right_panel_names);

    s_chains[FOCUS_SCOPE_SETTINGS_MENU].names = s_settings_menu_names;
    s_chains[FOCUS_SCOPE_SETTINGS_MENU].num = FOCUS_CNT(s_settings_menu_names);

    s_chains[FOCUS_SCOPE_SETTINGS_CARD].names = s_settings_card_names;
    s_chains[FOCUS_SCOPE_SETTINGS_CARD].num = FOCUS_CNT(s_settings_card_names);

    s_chains[FOCUS_SCOPE_RADIO_SEARCH].names = s_search_names;
    s_chains[FOCUS_SCOPE_RADIO_SEARCH].num = FOCUS_CNT(s_search_names);
}

/* ---------------------------------------------------------------- */
/* 对外接口                                                          */
/* ---------------------------------------------------------------- */

ret_t focus_mgr_init(widget_t* win) {
    if (win == NULL) {
        return RET_BAD_PARAMS;
    }
    s_win = win;
    s_scope = FOCUS_SCOPE_ROOT;
    s_root_index = 0;
    s_scope_index = 0;
    s_click_sync_attached = FALSE; /* init 即复位：调用方漏调 deinit 也能重新挂钩 */
    init_chain_table();
    return RET_OK;
}

ret_t focus_mgr_deinit(void) {
    s_win = NULL;
    s_scope = FOCUS_SCOPE_ROOT;
    s_root_index = 0;
    s_scope_index = 0;
    s_click_sync_attached = FALSE; /* 允许新窗口重新注册 */
    return RET_OK;
}

focus_scope_e focus_mgr_current_scope(void) {
    return s_scope;
}

widget_t* focus_mgr_focused_widget(void) {
    if (s_win == NULL) {
        return NULL;
    }
    if (s_scope == FOCUS_SCOPE_ROOT) {
        return root_widget(s_root_index);
    }
    return chain_widget(s_scope, s_scope_index);
}

/*
 * 从 cur 沿 dir 找下一个可聚焦项：控件查得到且 visible/enable/sensitive 才接受
 * （enable/sensitive 门槛与 AWTK 触摸路由一致——widget_find_target_default 与指针按下路径
 * 均跳过禁用控件——保证按键与触摸行为不分叉）。
 * 最多绕 num 项封顶，不死循环；全失败返回 -1（调用方原地不动、不提交索引）。
 * 环形归一化：根域环用边界互跳式（<0→num-1 / >=num→0），压栈域用取模式（%=num，负数补 num）。
 */
static int32_t find_next_focusable(focus_scope_e scope, int32_t cur, int32_t num, focus_dir_e dir) {
    bool_t is_root = (scope == FOCUS_SCOPE_ROOT);
    int32_t next = 0;
    int32_t tried = 0;

    if (num <= 0) {
        return -1;
    }
    next = cur + (int32_t)dir;
    if (is_root) {
        if (next < 0) {
            next = num - 1;
        } else if (next >= num) {
            next = 0;
        }
    } else {
        next %= num;
        if (next < 0) {
            next += num;
        }
    }
    
    for (tried = 0; tried < num; tried++) {
        widget_t* w = is_root ? root_widget(next) : chain_widget(scope, next);
        if (focusable_now(w)) {
            return next;
        }
        next++;
        if (next >= num) {
            next = 0;
        }
    }
    return -1;
}

ret_t focus_mgr_move(focus_dir_e dir) {
    int32_t num = 0;
    int32_t cur = 0;
    int32_t next = 0;

    if (s_win == NULL) {
        return RET_OK;
    }

    if (s_scope == FOCUS_SCOPE_ROOT) {
        num = FOCUS_ROOT_NUM; /* 根域环：dock 3 项 + 右列 3 项 扁平链 */
        cur = s_root_index;
    } else if (s_scope > FOCUS_SCOPE_ROOT && s_scope < FOCUS_SCOPE_MAX) {
        num = (int32_t)s_chains[s_scope].num;
        cur = s_scope_index;
    } else {
        return RET_OK; /* 域状态异常：原地不动 */
    }

    /* 跳过查不到/隐藏/禁用的项；全部不可聚焦则原地不动（根域不提交 s_root_index） */
    next = find_next_focusable(s_scope, cur, num, dir);
    if (next < 0) {
        return RET_OK;
    }
    if (s_scope == FOCUS_SCOPE_ROOT) {
        focus_root_at(next);
    } else {
        (void)focus_scope_at(s_scope, next);
    }
    return RET_OK;
}

ret_t focus_mgr_confirm(void) {
    widget_t* w = focus_mgr_focused_widget();
    pointer_event_t evt;

    if (w == NULL) {
        return RET_FAIL;
    }
    /* 与 AWTK 触摸路径同门槛（widget.c 指针按下路由要求 enable && sensitive，
     * find_target 跳过 invisible）+ chain_visible 补足 slide_view 隐藏页：
     * 禁用/不可见/隐藏页控件不响应按键确认 */
    if (!focusable_now(w)) {
        return RET_FAIL;
    }
    /* 按键确认 = 对焦点控件派发 EVT_CLICK，与触摸点击同一路径 */
    pointer_event_init(&evt, EVT_CLICK, w, 0, 0);
    widget_dispatch(w, (event_t*)&evt);
    return RET_OK;
}

ret_t focus_mgr_back(void) {
    if (s_scope == FOCUS_SCOPE_ROOT) {
        return RET_OK; /* 根域无操作 */
    }
    /* 弹栈回根域（记忆位置）：多级回退由按键桥组合 enter_scope + back 完成 */
    clear_current_focus();
    s_scope = FOCUS_SCOPE_ROOT;
    focus_root_at(s_root_index);
    return RET_OK;
}

ret_t focus_mgr_enter_scope_at(focus_scope_e scope, int32_t start_index) {
    int32_t num = 0;
    int32_t next = 0;
    int32_t tried = 0;

    if (s_win == NULL || scope <= FOCUS_SCOPE_ROOT || scope >= FOCUS_SCOPE_MAX) {
        return RET_BAD_PARAMS;
    }
    num = (int32_t)s_chains[scope].num;
    if (num <= 0 || s_chains[scope].names == NULL) {
        return RET_FAIL;
    }
    /* 从 start_index 起环形找第一个可聚焦项再进入：跨页下钻传页首索引，
     * 页内无可聚焦项（如系统信息卡）则不进入、保持原域 */
    next = start_index % num;
    if (next < 0) {
        next += num;
    }
    for (tried = 0; tried < num; tried++) {
        if (focusable_now(chain_widget(scope, next))) {
            return focus_scope_at(scope, next);
        }
        next++;
        if (next >= num) {
            next = 0;
        }
    }
    return RET_FAIL;
}

ret_t focus_mgr_enter_scope(focus_scope_e scope) {
    if (scope <= FOCUS_SCOPE_ROOT || scope >= FOCUS_SCOPE_MAX) {
        return RET_BAD_PARAMS;
    }
    return focus_mgr_enter_scope_at(scope, s_chains[scope].last_index);
}

/* 触摸同步：焦点位置与当前域跟随命中控件移动，但不压栈/弹栈。
 * 只更新簿记（域+索引），不置 focused——聚焦边框是按键导航专属视觉，
 * 触摸点击后不留边框（用户要求）；此前焦点经 clear_current_focus 清除。
 * 按键链路不受影响：confirm 的点击目标按簿记解析（focus_mgr_focused_widget），
 * 后续 UP/DOWN 从触摸项的位置继续移动（focus_scope_at 才置 focused）。 */
ret_t focus_mgr_sync(widget_t* target) {
    widget_t* w = NULL;
    uint32_t i = 0;
    focus_scope_e scope = FOCUS_SCOPE_ROOT;

    if (target == NULL) {
        return RET_OK;
    }
    /* 向上找有名控件：无名控件沿 parent 链向上归并到最近的有名控件 */
    w = target;
    while (w != NULL && (w->name == NULL || *(w->name) == '\0')) {
        w = w->parent;
    }
    if (w == NULL || w->name == NULL) {
        return RET_OK;
    }
    /* 只同步“实际可见”的命中控件（触摸路径本就只命中 active 页，此处兜底编程调用） */
    if (!focusable_now(w)) {
        return RET_OK;
    }

    /* 先匹配根域环：命中即把键焦点位置回到根域对应项（不压栈/弹栈，不置 focused） */
    for (i = 0; i < FOCUS_ROOT_NUM; i++) {
        if (s_root_names[i] != NULL && tk_str_eq(w->name, s_root_names[i])) {
            clear_current_focus();
            s_scope = FOCUS_SCOPE_ROOT;
            s_root_index = (int32_t)i;
            set_focused(w, FALSE);   /* AWTK 指针按下阶段已给命中控件置焦（widget.c
                                        pointer_down 路径），抬起后清除——首次点击残留边框即此因 */
            return RET_OK;
        }
    }

    /* 再遍历 5 个压栈域链：命中则同步该域记忆点（供后续 UP/DOWN 在该域内移动） */
    for (scope = FOCUS_SCOPE_LEFT_PANEL; scope < FOCUS_SCOPE_MAX; scope++) {
        const char** names = s_chains[scope].names;
        uint32_t num = s_chains[scope].num;
        for (i = 0; names != NULL && i < num; i++) {
            if (names[i] != NULL && tk_str_eq(w->name, names[i])) {
                clear_current_focus();
                s_scope = scope;
                s_scope_index = (int32_t)i;
                s_chains[scope].last_index = s_scope_index;
                set_focused(w, FALSE);   /* 同上：清指针按下阶段 AWTK 置的焦 */
                return RET_OK;
            }
        }
    }

    /* 不在任何链上（如遮罩按钮）：忽略 */
    return RET_OK;
}

/* 命中测试最大下钻深度（防 grab_widget 自引用等异常路径导致死循环） */
#define FOCUS_HITTEST_MAX_DEPTH 16

/*
 * 全局点击钩子（挂 window 级 EVT_POINTER_UP，见 focus_mgr_attach_click_sync）。
 * 两个关键事实（对照 lib/awtk 源码）：
 *  1. EVT_CLICK 只由命中叶子（如 button.c）对自己 dispatch，不冒泡到 window ——
 *     window 级 EVT_CLICK 钩子永不触发，故必须用 EVT_POINTER_UP；
 *  2. widget_dispatch（widget.c）派发到控件 emitter 前会临时覆盖 e->target = 该控件，
 *     因此 window 级钩子里 e->target == window 而非命中的叶子控件，
 *     不能读 e->target，须按指针坐标向下命中测试定位实际点击的控件。
 * 副作用（可接受）：slide_view 拖动结束的 POINTER_UP 也会触发 sync——仅同步焦点位置，
 * 无域栈变化。
 */
static ret_t on_global_pointer_up(void* ctx, event_t* e) {
    widget_t* win = WIDGET(ctx);
    pointer_event_t* evt = NULL;
    widget_t* target = NULL;
    uint32_t tries = 0;

    if (win == NULL || e == NULL || e->type != EVT_POINTER_UP) {
        return RET_OK;
    }
    evt = pointer_event_cast(e);

    /* 自 window 起按坐标逐层下钻到最深命中控件（与 AWTK 事件路由 widget_find_target 同源）；
     * 点在空白处时停在 window 本身，视为未点击任何控件 */
    target = win;
    for (tries = 0; tries < FOCUS_HITTEST_MAX_DEPTH; tries++) {
        widget_t* next = widget_find_target(target, evt->x, evt->y);
        if (next == NULL || next == target) {
            break;
        }
        target = next;
    }
    if (target == win) {
        return RET_OK;
    }
    return focus_mgr_sync(target);
}

ret_t focus_mgr_attach_click_sync(widget_t* win) {
    uint32_t token = 0;
    if (win == NULL) {
        return RET_BAD_PARAMS;
    }
    if (s_click_sync_attached) {
        return RET_OK; /* 重复注册防护：全窗钩子只允许挂一次（deinit 后可重新注册） */
    }
    /* EVT_CLICK 不冒泡，window 级钩子必须挂 EVT_POINTER_UP 才能收到全窗点击 */
    token = widget_on(win, EVT_POINTER_UP, on_global_pointer_up, win);
    if (token > 0) {
        s_click_sync_attached = TRUE;
        return RET_OK;
    }
    return RET_FAIL;
}
