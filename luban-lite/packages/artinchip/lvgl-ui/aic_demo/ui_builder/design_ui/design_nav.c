/* 设计稿页面的切换与按键。
 *
 * 页面（dock 四个标签 + 主页，一个环）：
 *   主页 1.1 → 手机互联 1.2/1.3 → 音乐 3.1 → 设置 2.x → 车辆状态 1.4 → 回主页
 * 叠加：倒车（挡位 R）1.5、行车记录仪 1.6（vehicle_get_dvr_playing）
 * 主页 / 互联 / 音乐 / 设置 里随数据换的版本（驾驶模式、蓝牙连接、来电、亿联连接）按下面 want_page() 选。
 *
 * 按键（button_manager 传来）：
 *   UP / DOWN : 页面环里前后一页；在设置列表里是上下一项
 *   SET       : 设置标签→进入列表→（有选项的页）进入选项态：上下移光标，SET 应用并落盘，BACK 放弃；
 *               音乐标签→播放/暂停（来电时=接听）；OTA 选 HMI 升级→升级页
 *   BACK      : 退一级（升级页→列表→标签→主页）
 *   长按 SET  : 来电 / 通话时挂断
 *   HOME      : 直接回主页
 *
 * 页面由 tools/design_gen 从设计稿生成（scenes/），数据绑定见 design_hooks.c。 */
#include <stdio.h>
#include <string.h>
#include "design_nav.h"
#include "design_mode.h"
#include "design_scene.h"
#include "design_theme.h"
#include "design_hooks.h"
#include "aic_ui.h"
#include "vehicle_data.h"
#include "vehicle_bt.h"
#include "vehicle_carlink.h"

enum { TAB_HOME, TAB_LINK, TAB_MUSIC, TAB_SETTINGS, TAB_STATUS, TAB_NUM };

/* 设置列表：每项一张设计稿（左侧导航高亮 + 右侧内容） */
static const char *const set_ref[] = {
    "set_lang", "set_volume", "set_bt", "set_display", "set_time",
    "set_unit", "set_bright", "set_system", "set_ota", "set_fault",
};
#define SET_NUM   ((int)(sizeof set_ref / sizeof set_ref[0]))
#define SET_OTA   8

static int  tab;
static int  set_idx;
static bool in_list, in_ota, in_opt;
static bool dvr_on;
static bool started;
static bool preload_hold;
static lv_timer_t *toast_timer;
static bool debug_hold;            /* sim 调试：PAGE= 显示的页不被轮询换回去，下一次按键解除 */

static lv_obj_t *cur_obj;
static sc_inst_t cur_inst;          /* 当前页是生成的场景时有效 */
static char      cur_name[32];     /* 当前页名：场景名 / ref 图名 / "status" */
static lv_timer_t *poll_timer;

static const char *prefix = LVGL_IMAGE_PATH(design/ref/);

/* 场景用到导出的素材（assets/image/design/a/）；没有 READY 标记说明素材没装，页面只显示一行提示，不会黑屏卡死 */
static bool design_scenes_ready(void)
{
    static int ready = -1;
    if (ready < 0) {
        lv_fs_file_t f;
        ready = (lv_fs_open(&f, LVGL_DIR "image/design/a/READY", LV_FS_MODE_RD) == LV_FS_RES_OK);
        if (ready) lv_fs_close(&f);
    }
    return ready;
}

static lv_obj_t *missing_create(const char *name)
{
    lv_obj_t *page = design_page_new();
    lv_obj_t *l = lv_label_create(page);
    lv_label_set_text_fmt(l, "design assets missing: %s", name);
    lv_obj_set_style_text_color(l, lv_color_hex(0x9cd3dc), 0);
    lv_obj_center(l);
    return page;
}

static bool call_incoming(void)
{
    vehicle_call_t c;
    return vehicle_call_get(&c) && (c.state == VEHICLE_CALL_INCOMING || c.state == VEHICLE_CALL_OUTGOING);
}

static bool call_active(void)
{
    vehicle_call_t c;
    return vehicle_call_get(&c) && c.state == VEHICLE_CALL_ACTIVE;
}

static window_e window_of_tab(void)
{
    switch (tab) {
    case TAB_LINK:     return WINDOW_MOBILE;
    case TAB_MUSIC:    return WINDOW_MUSIC;
    case TAB_SETTINGS: return WINDOW_MENU;
    case TAB_STATUS:   return WINDOW_STATUS;
    default:           return WINDOW_MAIN;
    }
}

/* 当前状态该显示哪一页：返回 ref 图名，车辆状态返回 ""，用 static 缓冲 */
static const char *want_page(void)
{
    if (dvr_on)
        return "dvr";
    if (vehicle_get_data_gear() == GEAR_R)
        return "reverse";

    switch (tab) {
    case TAB_LINK:
        return vehicle_carlink_is_connected() ? "link_nav" : "link_wait";
    case TAB_MUSIC:
        if (call_incoming()) return "music_call";
        if (call_active())   return "music_hangup";
        return "music";
    case TAB_SETTINGS:
        return in_ota ? "ota_hmi" : set_ref[set_idx];
    case TAB_STATUS:
        return "status";
    default:   /* 主页：来电 > 蓝牙未连接 > 驾驶模式 */
        if (call_incoming())            return "home_call";
        if (!vehicle_bt_is_connected()) return "home_nolink";
        return design_mode_page(vehicle_get_data_mode_index());
    }
}

static void show(const char *name, bool force)
{
    if (!force && cur_obj && !strcmp(name, cur_name))
        return;

    lv_obj_t *old = cur_obj;
    sc_inst_t old_inst = cur_inst;
    memset(&cur_inst, 0, sizeof cur_inst);
    snprintf(cur_name, sizeof cur_name, "%s", name);

    const sc_page_t *sc = design_scenes_ready() ? design_scene_find(name) : NULL;
    if (sc) {
        cur_obj = design_page_new();
        design_scene_build(sc, cur_obj, &cur_inst);
    } else {
        cur_obj = missing_create(name);
    }
    if (!preload_hold)
        lv_scr_load(cur_obj);
    if (old)            lv_obj_delete(old);          /* 先切屏再删旧页 */
    if (old_inst.objs)  design_scene_free(&old_inst);
    if (cur_inst.objs)  design_hooks_show(cur_name, &cur_inst);
    fprintf(stderr, "[design] page: %s%s\n", name, sc ? "" : " (assets missing)");
}

static void refresh(bool force)
{
    if (!started)
        return;
    if (debug_hold && !force)
        return;
    show(want_page(), force);
    window_manager_notify(dvr_on ? WINDOW_DVR : window_of_tab());
}

static lv_obj_t *toast_bar, *toast_lab;

static void toast_hide_cb(lv_timer_t *t)
{
    (void)t;
    if (toast_bar) lv_obj_add_flag(toast_bar, LV_OBJ_FLAG_HIDDEN);
    toast_timer = NULL;
}

/* 顶部圆角提示条（风格同设计稿来电条）；用设计稿字库，字形由 genfonts 扫本目录代码里的中文生成 */
void design_toast(const char *text)
{
    if (!toast_bar) {
        toast_bar = lv_obj_create(lv_layer_top());
        lv_obj_remove_style_all(toast_bar);
        lv_obj_set_size(toast_bar, 420, 56);
        lv_obj_align(toast_bar, LV_ALIGN_TOP_MID, 0, 74);
        lv_obj_remove_flag(toast_bar, LV_OBJ_FLAG_SCROLLABLE | LV_OBJ_FLAG_CLICKABLE);
        lv_obj_set_style_radius(toast_bar, 14, 0);
        lv_obj_set_style_bg_color(toast_bar, lv_color_hex(0x3e4447), 0);       /* 设计稿来电条的底色 */
        lv_obj_set_style_bg_opa(toast_bar, LV_OPA_COVER, 0);
        toast_lab = lv_label_create(toast_bar);
        lv_obj_set_style_text_color(toast_lab, lv_color_hex(0xffffff), 0);
    }
    lv_obj_set_style_text_font(toast_lab, design_font(22, false, text), 0);
    lv_label_set_text(toast_lab, text);
    lv_obj_center(toast_lab);
    lv_obj_remove_flag(toast_bar, LV_OBJ_FLAG_HIDDEN);
    lv_obj_move_foreground(toast_bar);
    if (toast_timer) lv_timer_delete(toast_timer);
    toast_timer = lv_timer_create(toast_hide_cb, 1500, NULL);
    lv_timer_set_repeat_count(toast_timer, 1);
}

static void poll_cb(lv_timer_t *t)
{
    (void)t;
    if (design_theme_poll())            /* 串口 hmi_theme / 设置页 / 光感都落到中间层，这里统一接 */
        design_nav_theme_changed();
    else
        refresh(false);
    if (cur_inst.objs)
        design_hooks_tick(cur_name, &cur_inst);
}

void design_nav_start(void)
{
    started = true;
    refresh(true);
    if (!poll_timer)
        poll_timer = lv_timer_create(poll_cb, 200, NULL);   /* 蓝牙 / 来电 / 模式 / 挡位 / 亿联变化时换页 */
}

void design_nav_preload(void)
{
    if (started || cur_obj)
        return;
    preload_hold = true;
    show(want_page(), true);
    preload_hold = false;
}

void design_nav_show_preloaded(void)
{
    if (!cur_obj) {
        design_nav_start();
        return;
    }
    started = true;
    lv_scr_load(cur_obj);
    if (cur_inst.objs)
        design_hooks_show(cur_name, &cur_inst);
    if (!poll_timer)
        poll_timer = lv_timer_create(poll_cb, 200, NULL);
}

void design_nav_relayout(void)
{
    refresh(true);
}

void design_nav_refresh_clock(void)
{
    if (cur_inst.objs)
        design_hooks_refresh_clock(&cur_inst);
}

void design_nav_theme_changed(void)
{
    if (!started)
        return;
    if (debug_hold)
        show(cur_name, true);       /* sim 的 PAGE= 调试页：换主题后仍停在这一页 */
    else
        refresh(true);
}

/* 调试 / sim：不管当前状态，直接显示某一页（页名 = scenes 里的名字）；下一次 refresh 会按真实状态换回去，
 * 所以只在 sim 脚本里用（PAGE=<name>），之后马上截图 */
void design_nav_debug_show(const char *name)
{
    debug_hold = true;
    show(name, true);
}

bool design_nav_active(void)
{
    return started && cur_obj && lv_screen_active() == cur_obj;
}

/* DVR 叠加：logic.c 在检测到 VEH_DVR_PLAYING 变化时通过 window_manager_set_target 来 */
void design_nav_window(window_e w)
{
    switch (w) {
    case WINDOW_DVR:
        dvr_on = true;
        break;
    case WINDOW_MAIN:
        dvr_on = false; tab = TAB_HOME; in_list = in_ota = false;
        break;
    case WINDOW_MENU:
        dvr_on = false; tab = TAB_SETTINGS;
        break;
    case WINDOW_MOBILE:
    case WINDOW_LINK:
    case WINDOW_CP:
        dvr_on = false; tab = TAB_LINK; in_list = in_ota = false;
        break;
    case WINDOW_MUSIC:
        dvr_on = false; tab = TAB_MUSIC; in_list = in_ota = false;
        break;
    case WINDOW_STATUS:
        dvr_on = false; tab = TAB_STATUS; in_list = in_ota = false;
        break;
    default:
        return;
    }
    refresh(false);
}

void design_nav_click(click_e click)
{
    if (!started)
        return;
    debug_hold = false;
    if (dvr_on)                         /* 行车记录仪、倒车是全屏叠加页：按键先不动页面（HOME 例外） */
        { if (click == CLICK_SHORT_HOME) { dvr_on = false; tab = TAB_HOME; refresh(false); } return; }

    bool opt_page = (tab == TAB_SETTINGS && in_list && !in_ota && design_hooks_has_options(cur_name));

    switch (click) {
    case CLICK_SHORT_UP:
    case CLICK_SHORT_DOWN: {
        int d = (click == CLICK_SHORT_UP) ? -1 : 1;
        if (in_opt) {                                   /* 选项态：移光标，不换页 */
            design_hooks_opt_move(cur_name, &cur_inst, d);
            return;
        }
        if (tab == TAB_SETTINGS && in_list && !in_ota)
            set_idx = (set_idx + SET_NUM + d) % SET_NUM;
        else if (!in_ota) {
            int nt = (tab + TAB_NUM + d) % TAB_NUM;
            if (nt == TAB_SETTINGS && vehicle_get_data_speed() != 0) {   /* 沿用的规则：行驶中不能停留在设置页，直接跳过并提示 */
                design_toast("行驶中无法进入设置");
                nt = (nt + TAB_NUM + d) % TAB_NUM;
            }
            tab = nt;
            in_list = false;
        }
        break;
    }
    case CLICK_SHORT_SET:
        if (in_opt) {                                   /* 应用光标项（OTA 开始升级会打开进度页）；音量页是切下一路 */
            int r = design_hooks_opt_apply(cur_name, &cur_inst);
            if (r == DESIGN_OPT_STAY)
                return;
            in_opt = false;
            if (r == DESIGN_OPT_OPEN_OTA)
                in_ota = true;
        } else if (tab == TAB_SETTINGS) {
            if (!in_list)        in_list = true;
            else if (design_hooks_press(cur_name, &cur_inst)) break;
            else if (opt_page) { in_opt = true; design_hooks_opt_enter(cur_name, &cur_inst); return; }
        } else if (tab == TAB_MUSIC) {
            vehicle_call_t c;
            if (vehicle_call_get(&c) && c.state == VEHICLE_CALL_INCOMING)
                vehicle_call_cmd(VEHICLE_CALL_CMD_ANSWER);
            else
                vehicle_music_cmd(VEHICLE_MUSIC_CMD_PLAYPAUSE);
        }
        break;
    case CLICK_LONG_SET:
        if (call_incoming() || call_active())
            vehicle_call_cmd(VEHICLE_CALL_CMD_HANGUP);
        break;
    case CLICK_SHORT_BACK:
    case CLICK_LONG_BACK:
        if (in_opt) {                                   /* 放弃：高亮回到当前值 */
            in_opt = false;
            design_hooks_show(cur_name, &cur_inst);
            return;
        }
        if (in_ota)       in_ota = false;
        else if (in_list) in_list = false;
        else              tab = TAB_HOME;
        break;
    case CLICK_SHORT_HOME:
        tab = TAB_HOME; in_list = in_ota = in_opt = false;
        break;
    default:
        return;
    }
    refresh(false);
}
