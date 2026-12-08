#include <stdio.h>
#include <string.h>
#include "design_hooks.h"
#include "home_view_interface.h"
#include "vehicle_data.h"
#include "vehicle_argument.h"
#include "vehicle_status.h"
#include "vehicle_bt.h"
#include "vehicle_carlink.h"
#include "vehicle_ota.h"
#include "vehicle_volume.h"
#include "aic_lang.h"
#include "language.h"
#include "logic.h"
#include "selfcheck.h"
#include "aic_ui.h"
#include "design_page.h"

#define CYAN   0x1afcfc
#define WHITE  0xffffff

/* ---------- 按占位文字找控件 ---------- */
static int find_text(const sc_inst_t *inst, const char *text, int nth)
{
    for (int i = 0; i < inst->page->n; i++) {
        const sc_item_t *it = &inst->page->items[i];
        if (it->kind == SC_TEXT && it->text && !strcmp(it->text, text) && nth-- == 0)
            return i;
    }
    return -1;
}

static int find_prefix(const sc_inst_t *inst, const char *prefix)
{
    size_t n = strlen(prefix);
    for (int i = 0; i < inst->page->n; i++) {
        const sc_item_t *it = &inst->page->items[i];
        if (it->kind == SC_TEXT && it->text && !strncmp(it->text, prefix, n))
            return i;
    }
    return -1;
}

static void put(const sc_inst_t *inst, int idx, const char *text)
{
    if (idx >= 0)
        design_scene_set_text(inst, inst->page->items[idx].id, text);
}

static void put_text(const sc_inst_t *inst, const char *placeholder, int nth, const char *text)
{
    put(inst, find_text(inst, placeholder, nth), text);
}

static void put_id(const sc_inst_t *inst, const char *id, const char *text)
{
    design_scene_set_text(inst, id, text);
}


/* ---------- 滑条 / 进度条 / 开关（设计稿里是简单形状：轨道 + 填充 + 旋钮，不是整块图）----------
 * 填充条两端圆角不变，只改宽度（= 轨道宽 × 比例）；旋钮跟着填充末端走。 */
static int find_id_suffix(const sc_inst_t *inst, const char *suffix)
{
    size_t sl = strlen(suffix);
    for (int i = 0; i < inst->page->n; i++) {
        const char *id = inst->page->items[i].id;
        size_t n = id ? strlen(id) : 0;
        if (n >= sl && !strcmp(id + n - sl, suffix))
            return i;
    }
    return -1;
}

typedef struct { const char *track, *fill, *knob, *knob_in; } slider_t;

/* ratio_x1000: 0..1000；<0 表示没有有效值（填充清零，旋钮停在最左） */
static void set_slider(const sc_inst_t *inst, const slider_t *sl, int ratio_x1000)
{
    int ti = find_id_suffix(inst, sl->track), fi = find_id_suffix(inst, sl->fill);
    if (ti < 0 || fi < 0)
        return;
    const sc_item_t *tr = &inst->page->items[ti];
    int fw = ratio_x1000 <= 0 ? 0 : tr->w * (ratio_x1000 > 1000 ? 1000 : ratio_x1000) / 1000;
    if (fw > 0 && fw < tr->h) fw = tr->h;                 /* 太短时保证两端圆角完整 */
    lv_obj_set_width(inst->objs[fi], fw > 0 ? fw : 1);
    if (fw <= 0) lv_obj_add_flag(inst->objs[fi], LV_OBJ_FLAG_HIDDEN);
    else         lv_obj_remove_flag(inst->objs[fi], LV_OBJ_FLAG_HIDDEN);
    if (sl->knob) {
        int ki = find_id_suffix(inst, sl->knob);
        if (ki >= 0) {
            int kx = tr->x + fw - inst->page->items[ki].w / 2;
            if (kx < tr->x) kx = tr->x;
            lv_obj_set_x(inst->objs[ki], kx);
            int ni = sl->knob_in ? find_id_suffix(inst, sl->knob_in) : -1;
            if (ni >= 0) lv_obj_set_x(inst->objs[ni], kx + (inst->page->items[ki].w - inst->page->items[ni].w) / 2);
        }
    }
}

static const slider_t vol_sliders[3] = {
    { "35:4185", "35:4187", "35:4186", "35:4188" },
    { "35:4245", "35:4246", "35:4247", "35:4248" },
    { "35:4268", "35:4269", "35:4270", "35:4271" },
};
static const slider_t music_slider = { "39:14296", "39:14297", "39:14298", "39:14299" };
static const slider_t ota_slider   = { "104:13530", "104:13529", NULL, NULL };

#define TOGGLE_PILL "39:1185"
#define TOGGLE_KNOB "39:1186"

static void set_toggle(const sc_inst_t *inst, bool on)
{
    int pi = find_id_suffix(inst, TOGGLE_PILL), ki = find_id_suffix(inst, TOGGLE_KNOB);
    if (pi < 0 || ki < 0)
        return;
    const sc_item_t *pill = &inst->page->items[pi], *knob = &inst->page->items[ki];
    lv_obj_set_style_bg_color(inst->objs[pi], lv_color_hex(on ? 0x1afcfc : 0x56666c), 0);
    lv_obj_set_x(inst->objs[ki], on ? knob->x : pill->x + 4);     /* 设计稿是开：旋钮在右 */
}

/* ---------- 数值格式化 ---------- */
static void fmt_x10(char *o, size_t n, vehicle_val_t v)
{
    if (!v.valid) { snprintf(o, n, "--"); return; }
    int a = v.value < 0 ? -v.value : v.value;
    snprintf(o, n, "%s%d.%d", v.value < 0 ? "-" : "", a / 10, a % 10);
}

static void fmt_x10_int(char *o, size_t n, vehicle_val_t v)
{
    if (!v.valid) { snprintf(o, n, "--"); return; }
    snprintf(o, n, "%d", (int)((v.value + (v.value >= 0 ? 5 : -5)) / 10));
}

static void fmt_int(char *o, size_t n, vehicle_val_t v)
{
    if (!v.valid) { snprintf(o, n, "--"); return; }
    snprintf(o, n, "%d", (int)v.value);
}

/* "13796112548" -> "137 9611 2548" */
static void group_number(char *o, size_t n, const char *num)
{
    size_t len = strlen(num);
    if (len == 11)
        snprintf(o, n, "%.3s %.4s %.4s", num, num + 3, num + 7);
    else
        snprintf(o, n, "%s", num);
}


/* ---------- 仪表：速度弧 / 指针 / 电量格 ----------
 * 速度弧（设计稿「圆形 76 / 80」）270°，左下 135° 顺时针到右下 45°，进度 = 车速 / SPEED_MAX；
 * 指针是一张 380×380 的图（针尖朝正上方 = 270°），绕中心转到 135° + 270° × 比例；
 * 电量格 10 个：前 (电量/10) 个用亮格图，其余用暗格图（取第一个和最后一个格子的图当亮 / 暗）。 */
static int cells_state = -1;      /* 上次的亮格位掩码，没变就不重设图片（重设 = 重新解码 PNG）*/

/* 速度弧 + 指针按时间插值：数据每 200ms 才更新一次，直接设值弧和指针就是 5fps 跳变。
 * 这里用 LVGL 自带的 lv_anim 从当前显示值走到目标值（做法同 esp32-car-dashboard 的 ui_speed.c），
 * 动画绑在弧控件上，页面切换删控件时 LVGL 会自动删掉动画。
 * 指针素材是窄图（设计稿「指针」里的矢量本体，如 6x148），旋转中心不在图中心：
 * 条目的 cx,cy = 旋转中心（相对图左上角，可以在图外）；老的整框指针图 cx=cy=0，仍按图中心转。
 * 做法同厂商 aic_demo/meter_demo 的 LV_METER_SIMPLE_POINT。 */
#define GAUGE_ANIM_MS 200
static lv_obj_t *g_arc, *g_needle;
static int g_cur = -1;            /* 当前显示的比例（‰），-1 = 页面刚建好 */
static int g_target = -1;

static int arc_shown = -1, rot_shown = -1;   /* 已经设给控件的值：没变就不碰 LVGL（做法同 CarCYD ring_gauge.cpp 的 apply_arc_value） */

static void gauge_apply(int ratio)
{
    if (g_arc && ratio != arc_shown) {
        arc_shown = ratio;
        lv_arc_set_value(g_arc, ratio);
    }
    if (g_needle) {
        double deg = 135.0 + 270.0 * ratio / 1000.0 - 270.0;        /* 素材里针尖在 270° */
        int a10 = ((int)(deg * 10) % 3600 + 3600) % 3600;
        if (a10 != rot_shown) {
            rot_shown = a10;
            lv_image_set_rotation(g_needle, a10);
        }
    }
    g_cur = ratio;
}

static void gauge_anim_cb(void *var, int32_t v)
{
    (void)var;
    gauge_apply(v);
}

/* ---- 开机扫表（移植自 Pan-wh/esp32-car-dashboard 的 ui_speed.c: ui_speed_sweep）----
 * 两段 lv_anim：0 → 满量程 ease_out，满量程 → 当前车速 ease_in_out；
 * 扫表期间 g_sweeping 屏蔽数据驱动（bind_gauge 不再起动画），否则 200ms 一次的数据会把扫表打断。
 * 和原版的差别只有两点：动画绑在弧/指针控件上（页面重建时 LVGL 自动删动画，不会访问已删控件），
 * 第二段用 completed_cb 收尾而不是另起定时器；时长取自检半程（SELF_CHECK_DURATION/2），和电池弧同步。 */
#define GAUGE_SWEEP_UP_MS   1250
#define GAUGE_SWEEP_DOWN_MS 1250
static bool g_sweeping;
static bool g_sweep_anim_done;       /* 动画跑完了；但屏蔽要等自检整体结束，否则自检最后几步写的速度会让指针抖一下 */

static void gauge_sweep_done_cb(lv_anim_t *a)
{
    (void)a;
    g_sweep_anim_done = true;
}

static void gauge_sweep_up_done_cb(lv_anim_t *a)
{
    int ratio = speed_view_current() * 1000 / SPEED_MAX;      /* 回落到真实车速（自检写进 design_live 的是扫表值） */
    if (ratio < 0) ratio = 0;
    if (ratio > 1000) ratio = 1000;

    lv_anim_t b;
    lv_anim_init(&b);
    lv_anim_set_var(&b, a->var);
    lv_anim_set_exec_cb(&b, gauge_anim_cb);
    lv_anim_set_values(&b, 1000, ratio);
    lv_anim_set_duration(&b, GAUGE_SWEEP_DOWN_MS);
    lv_anim_set_path_cb(&b, lv_anim_path_ease_in_out);
    lv_anim_set_completed_cb(&b, gauge_sweep_done_cb);
    lv_anim_start(&b);
}

void design_hooks_gauge_sweep(void)
{
    void *var = g_arc ? (void *)g_arc : (void *)g_needle;
    if (!var) return;
    lv_anim_delete(var, (lv_anim_exec_xcb_t)gauge_anim_cb);
    g_sweeping = true;
    g_sweep_anim_done = false;

    lv_anim_t a;
    lv_anim_init(&a);
    lv_anim_set_var(&a, var);
    lv_anim_set_exec_cb(&a, gauge_anim_cb);
    lv_anim_set_values(&a, 0, 1000);
    lv_anim_set_duration(&a, GAUGE_SWEEP_UP_MS);
    lv_anim_set_path_cb(&a, lv_anim_path_ease_out);
    lv_anim_set_completed_cb(&a, gauge_sweep_up_done_cb);
    lv_anim_start(&a);
}

static void gauge_attach(const sc_inst_t *inst)
{
    g_arc = g_needle = NULL;
    g_cur = g_target = -1;
    arc_shown = rot_shown = -1;
    g_sweeping = false;                  /* 页面重建：旧控件上的扫表动画已随控件删除 */
    int fi = design_scene_find_role(inst, SC_ROLE_ARC_FILL, 0);
    if (fi >= 0) g_arc = inst->objs[fi];
    int ni = design_scene_find_role(inst, SC_ROLE_NEEDLE, 0);
    if (ni >= 0) {
        const sc_item_t *it = &inst->page->items[ni];
        g_needle = inst->objs[ni];
        bool own_pivot = it->cx || it->cy;
        lv_image_set_pivot(g_needle, own_pivot ? it->cx : it->w / 2, own_pivot ? it->cy : it->h / 2);
        lv_image_set_antialias(g_needle, true);
    }
}

static void bind_gauge(const sc_inst_t *inst)
{
    int ratio = design_live.speed * 1000 / SPEED_MAX;
    if (ratio < 0) ratio = 0;
    if (ratio > 1000) ratio = 1000;

    if (g_sweeping && g_sweep_anim_done && checkself_get_state() == CHECK_STATE_FINISHED) {
        g_sweeping = false;                                   /* 扫表和自检都结束：数据接管，起点 = 扫表落点 */
        g_target = g_cur;
    }
    if (g_sweeping) {
        /* 扫表中：弧和指针归扫表动画管 */
    } else if (g_cur < 0 || (!g_arc && !g_needle)) {
        gauge_apply(ratio);                                   /* 页面刚建好：直接到位 */
    } else if (ratio != g_target) {
        lv_anim_t a;
        lv_anim_init(&a);
        lv_anim_set_var(&a, g_arc ? (void *)g_arc : (void *)g_needle);
        lv_anim_set_exec_cb(&a, gauge_anim_cb);
        lv_anim_set_values(&a, g_cur, ratio);
        lv_anim_set_duration(&a, GAUGE_ANIM_MS);
        lv_anim_set_path_cb(&a, lv_anim_path_linear);
        lv_anim_start(&a);
    }
    if (!g_sweeping) g_target = ratio;

    int first = design_scene_find_role(inst, SC_ROLE_BATT_CELL, 0), n = 0;
    while (design_scene_find_role(inst, SC_ROLE_BATT_CELL, n) >= 0) n++;
    if (first >= 0 && n >= 2) {
        vehicle_status_t st;
        vehicle_status_get(&st);
        int lit = st.battery_soc.valid ? ((int)st.battery_soc.value + 5) / 10 : 0;
        if (lit > n) lit = n;
        int mask = (1 << lit) - 1;
        if (mask != cells_state) {
            cells_state = mask;
            const char *lit_src = inst->page->items[first].src;
            const char *dim_src = inst->page->items[design_scene_find_role(inst, SC_ROLE_BATT_CELL, n - 1)].src;
            for (int k = 0; k < n; k++) {
                int idx = design_scene_find_role(inst, SC_ROLE_BATT_CELL, k);
                char path[200];
                snprintf(path, sizeof path, LVGL_DIR "image/%s", k < lit ? lit_src : dim_src);
                lv_image_set_src(inst->objs[idx], path);
            }
        }
    }
}

/* 功率箭头条：灰色底 10 个，前 N 个换成绿色图（N = 功率 / 量程 × 10）。设计稿里绿色那组只有 6 个，这里统一用灰色位置换图，绿色那组藏起来。 */
static int chev_state = -1;

static void bind_chevrons(const sc_inst_t *inst)
{
    int ng = 0;
    while (design_scene_find_role(inst, SC_ROLE_CHEV_GRAY, ng) >= 0) ng++;
    int g0 = design_scene_find_role(inst, SC_ROLE_CHEV_GREEN, 0);
    if (!ng || g0 < 0)
        return;
    for (int k = 0; design_scene_find_role(inst, SC_ROLE_CHEV_GREEN, k) >= 0; k++)
        if (!lv_obj_has_flag(inst->objs[design_scene_find_role(inst, SC_ROLE_CHEV_GREEN, k)], LV_OBJ_FLAG_HIDDEN))   /* 变更检测 */
            lv_obj_add_flag(inst->objs[design_scene_find_role(inst, SC_ROLE_CHEV_GREEN, k)], LV_OBJ_FLAG_HIDDEN);
    int p = design_live.power;
    if (p < POWER_MIN) p = POWER_MIN;
    if (p > POWER_MAX) p = POWER_MAX;
    int lit = ((p - POWER_MIN) * ng + (POWER_MAX - POWER_MIN) / 2) / (POWER_MAX - POWER_MIN);
    if (lit == chev_state)
        return;
    chev_state = lit;
    for (int k = 0; k < ng; k++) {
        int idx = design_scene_find_role(inst, SC_ROLE_CHEV_GRAY, k);
        char path[200];
        snprintf(path, sizeof path, LVGL_DIR "image/%s", k < lit ? inst->page->items[g0].src : inst->page->items[idx].src);
        lv_image_set_src(inst->objs[idx], path);
    }
}

/* ---------- 各页都有的：车速 / 小计 / 总里程 / 电量 / 时间 ---------- */
static void bind_common(const sc_inst_t *inst)
{
    char t[40];
    vehicle_status_t st;
    int i;

    /* 车速：设计稿占位 "100"（同一页可能有两个：仪表和侧栏） */
    snprintf(t, sizeof t, "%d", design_live.speed);
    for (int nth = 0; nth < 2; nth++)
        put_text(inst, "100", nth, t);

    const char *unit = (design_live.unit == MPH) ? "mile" : "km";
    snprintf(t, sizeof t, "TRIP:%.1f%s", (double)((int)(design_live.trip / 100.0)) / 10.0, unit);
    if ((i = find_prefix(inst, "TRIP:")) >= 0) put(inst, i, t);
    snprintf(t, sizeof t, "ODO:%.1f%s", (double)((int)(design_live.odo / 100.0)) / 10.0, unit);
    if ((i = find_prefix(inst, "ODO:")) >= 0) put(inst, i, t);

    vehicle_status_get(&st);
    if (st.battery_soc.valid) snprintf(t, sizeof t, "%d%%", (int)st.battery_soc.value);
    else                      snprintf(t, sizeof t, "--%%");
    put_text(inst, "60%", 0, t);

    bind_gauge(inst);
    bind_chevrons(inst);

    /* 主页 / 互联页圆盘里的当前歌曲："歌名-歌手"（设计稿占位 Starboy-The Weeknd） */
    {
        vehicle_music_t m;
        if (vehicle_music_get(&m) && m.title[0])
            snprintf(t, sizeof t, "%s%s%s", m.title, m.artist[0] ? "-" : "", m.artist);
        else
            snprintf(t, sizeof t, "--");
        put_text(inst, "Starboy-The Weeknd", 0, t);
    }

    /* 状态栏时钟：逻辑层还没有时间来源（home_refresh_clock_* 恒为 0）时不显示示例时间 */
    if (design_live.clock_hour || design_live.clock_min)
        snprintf(t, sizeof t, "%02d:%02d", design_live.clock_hour, design_live.clock_min);
    else
        snprintf(t, sizeof t, "--:--");
    put_text(inst, "15:25", 0, t);
}

/* ---------- 1.4 车辆状态 ---------- */
static void bind_status(const sc_inst_t *inst)
{
    vehicle_status_t st;
    char t[24];
    vehicle_status_get(&st);
    fmt_x10(t, sizeof t, st.battery_voltage_x10);   put_id(inst, "84:5859", t);
    fmt_int(t, sizeof t, st.battery_soc);           put_id(inst, "84:5878", t);
    fmt_int(t, sizeof t, st.battery_temp);          put_id(inst, "84:5902", t);
    fmt_int(t, sizeof t, st.tire_pressure[VEHICLE_STATUS_TIRE_FRONT]);       put_id(inst, "84:5913", t);
    fmt_int(t, sizeof t, st.tire_pressure[VEHICLE_STATUS_TIRE_REAR_RIGHT]);  put_id(inst, "84:5926", t);
    fmt_int(t, sizeof t, st.tire_pressure[VEHICLE_STATUS_TIRE_REAR_LEFT]);   put_id(inst, "84:5939", t);
    fmt_x10(t, sizeof t, st.trip_distance_x10);     put_id(inst, "84:5810", t);
    fmt_x10_int(t, sizeof t, st.avg_speed_x10);     put_id(inst, "84:5823", t);
    fmt_x10(t, sizeof t, st.avg_consumption_x10);   put_id(inst, "84:5836", t);
}

/* ---------- 3.x 音乐 / 来电 ---------- */
static void bind_music(const sc_inst_t *inst)
{
    vehicle_music_t m;
    char t[160];
    int i;
    if (vehicle_music_get(&m)) {
        put_text(inst, "Die For You", 0, m.title[0] ? m.title : "--");
        snprintf(t, sizeof t, "%s%s%s", m.artist, (m.artist[0] && m.album[0]) ? " · " : "", m.album);
        put_text(inst, "Justin Bieber ·  Justice", 0, t[0] ? t : "--");
        put_text(inst, "Just know that I would die for you", 0, m.lyric);
    } else {
        put_text(inst, "Die For You", 0, "--");
        put_text(inst, "Justin Bieber ·  Justice", 0, "--");
        put_text(inst, "Just know that I would die for you", 0, "");
    }

    set_slider(inst, &music_slider, (vehicle_music_get(&m) && m.duration_s) ? (int)((uint32_t)m.position_s * 1000 / m.duration_s) : -1);

    vehicle_call_t c;
    if ((i = find_text(inst, "137 9611 2548", 0)) >= 0) {
        if (vehicle_call_get(&c)) {
            group_number(t, sizeof t, c.number);
            put(inst, i, t);
            if (c.state == VEHICLE_CALL_ACTIVE) {
                snprintf(t, sizeof t, "%02u:%02u", (unsigned)(c.duration_s / 60), (unsigned)(c.duration_s % 60));
                put_text(inst, "来电中...", 0, "通话中...");
                put_text(inst, "00:02...", 0, t);
            } else if (c.state == VEHICLE_CALL_IDLE) {
                snprintf(t, sizeof t, "%02u:%02u", (unsigned)(c.last_duration_s / 60), (unsigned)(c.last_duration_s % 60));
                put_text(inst, "00:02...", 0, t);
            }
        } else {
            put(inst, i, "--");
        }
    }
}

/* ---------- 主页来电：号码 + 归属地 ---------- */
static void bind_home_call(const sc_inst_t *inst)
{
    vehicle_call_t c;
    char t[80];
    if (!vehicle_call_get(&c))
        return;
    group_number(t, sizeof t, c.number);
    put_text(inst, "13796112548", 0, t);
    put_text(inst, "中国 北京", 0, c.location[0] ? c.location : "");
}


/* ---------- 1.2 亿联二维码：设计稿里是一张 180×180 的图（图层名「亿联」），换成按真实内容生成的 lv_qrcode ----------
 * 内容来自 vehicle_carlink_get_qr_payload()；取不到就不显示二维码（不放设计稿里那张示例码，扫出来是假的）。 */
#define QR_ID_SUFFIX "84:5477"
static char qr_last[160];
static lv_obj_t *qr_obj;

static void bind_qr(const sc_inst_t *inst)
{
    int i = find_id_suffix(inst, QR_ID_SUFFIX);
    if (i < 0)
        return;
    char payload[160];
    bool ok = vehicle_carlink_get_qr_payload(payload, sizeof payload) && payload[0];
    lv_obj_add_flag(inst->objs[i], LV_OBJ_FLAG_HIDDEN);              /* 设计稿的示例二维码图，一律不用 */
    if (!ok) {
        if (qr_obj) lv_obj_add_flag(qr_obj, LV_OBJ_FLAG_HIDDEN);
        qr_last[0] = '\0';
        return;
    }
    const sc_item_t *it = &inst->page->items[i];
    if (!qr_obj) {
        qr_obj = lv_qrcode_create(inst->root);
        lv_qrcode_set_size(qr_obj, it->w);
        lv_qrcode_set_dark_color(qr_obj, lv_color_black());
        lv_qrcode_set_light_color(qr_obj, lv_color_white());
        lv_obj_set_pos(qr_obj, it->x, it->y);
        lv_obj_set_style_border_color(qr_obj, lv_color_white(), 0);        /* 白边：扫码要有静区 */
        lv_obj_set_style_border_width(qr_obj, 6, 0);
    }
    if (strcmp(payload, qr_last)) {                                   /* 内容变了才重新编码 */
        snprintf(qr_last, sizeof qr_last, "%s", payload);
        lv_qrcode_update(qr_obj, payload, strlen(payload));
    }
    lv_obj_remove_flag(qr_obj, LV_OBJ_FLAG_HIDDEN);
}

/* ---------- 1.2 亿联未连接 ---------- */
static void bind_link(const sc_inst_t *inst)
{
    char name[48], t[80];
    int i = find_prefix(inst, "设备名称");
    if (i < 0) return;
    if (vehicle_carlink_get_device_name(name, sizeof name) && name[0])
        snprintf(t, sizeof t, "设备名称：%s", name);
    else
        snprintf(t, sizeof t, "设备名称：--");
    put(inst, i, t);
}

/* ---------- 2.8 系统信息 ---------- */
static void bind_system(const sc_inst_t *inst)
{
    char t[48];
    if (!vehicle_sys_get_mcu_version(t, sizeof t) || !t[0]) snprintf(t, sizeof t, "--");
    put_text(inst, "SS522MCU_EES_28", 0, t);
    const char *v = veicle_get_data_version();
    put_text(inst, "V1.1", 0, (v && v[0]) ? v : "--");
}

/* ---------- 2.3 蓝牙：已配对设备 ---------- */
static void bind_bt(const sc_inst_t *inst)
{
    static const char *const ph_name[2]  = { "iphone15", "iphone16" };
    static const char *const ph_state[2] = { "已连接", "未连接" };
    set_toggle(inst, vehicle_get_param_bluetooth() != 0);
    uint8_t cnt = vehicle_bt_paired_count();
    for (int k = 0; k < 2; k++) {
        vehicle_bt_device_t d;
        int ni = find_text(inst, ph_name[k], 0), si = find_text(inst, ph_state[k], 0);
        if (k < cnt && vehicle_bt_get_paired((uint8_t)k, &d)) {
            put(inst, ni, d.name);
            put(inst, si, d.connected ? "已连接" : "未连接");
            if (si >= 0) design_scene_set_text_color(inst, inst->page->items[si].id, d.connected ? CYAN : WHITE);
        } else {
            put(inst, ni, "");
            put(inst, si, "");
        }
    }
}

/* ---------- 2.2 音量 ---------- */
static void bind_volume(const sc_inst_t *inst)
{
    static const char *const ids[3] = { "35:4176", "35:4253", "35:4276" };
    for (int k = 0; k < 3; k++) {
        int32_t lv;
        char t[8];
        bool okv = vehicle_volume_get((vehicle_volume_ch_e)k, &lv);
        if (okv) snprintf(t, sizeof t, "%d", (int)lv);
        else     snprintf(t, sizeof t, "--");
        put_id(inst, ids[k], t);
        set_slider(inst, &vol_sliders[k], okv ? (int)(lv * 1000 / VEHICLE_VOLUME_MAX) : -1);
    }
}


/* ---------- 音量页的编辑态：UP 加 / DOWN 减当前一路，SET 换下一路 ---------- */
static int vol_row = -1;

static void panel_focus(const sc_inst_t *inst, int row)
{
    for (int k = 0; k < 3; k++) {
        char id[12];
        snprintf(id, sizeof id, "decor%d", k);
        lv_obj_t *o = design_scene_obj(inst, id);
        if (!o) continue;
        lv_obj_set_style_border_width(o, k == row ? 2 : 1, 0);
        lv_obj_set_style_border_color(o, lv_color_hex(k == row ? CYAN : 0x0f7781), 0);
        lv_obj_set_style_border_opa(o, k == row ? LV_OPA_COVER : 110, 0);
    }
}

static void vol_step(const sc_inst_t *inst, int delta)
{
    int32_t lv;
    if (vol_row < 0 || !vehicle_volume_get((vehicle_volume_ch_e)vol_row, &lv))
        return;
    lv += delta;
    if (lv < 0) lv = 0;
    if (lv > VEHICLE_VOLUME_MAX) lv = VEHICLE_VOLUME_MAX;
    if (vehicle_volume_set((vehicle_volume_ch_e)vol_row, lv) == 0)
        bind_volume(inst);
}

/* ---------- 蓝牙页编辑态：UP/DOWN 在「开关 / 已配对设备…」之间移，SET 切换开关 / 连接 / 断开，BACK 退出 ---------- */
static int bt_row = -1;

static int bt_rows(void)
{
    uint8_t n = vehicle_bt_paired_count();
    return 1 + (n > 2 ? 2 : n);                  /* 设计稿有三行 */
}

static void bt_apply(const sc_inst_t *inst)
{
    if (bt_row == 0) {
        vehicle_set_param_bluetooth(vehicle_get_param_bluetooth() ? 0 : 1);
        vehicle_save_param();
    } else {
        vehicle_bt_device_t d;
        if (vehicle_bt_get_paired((uint8_t)(bt_row - 1), &d)) {
            if (d.connected) vehicle_bt_disconnect();
            else             vehicle_bt_connect((uint8_t)(bt_row - 1));
        }
    }
    bind_bt(inst);
}

/* ---------- 故障信息页：BMS1/2/3、MCU 的当前故障码，一次显示两条（设计稿的 2×2 表），编辑态里 UP/DOWN 滚动 ---------- */
static int fault_off;
static lv_obj_t *fault_lab[4];

static void fault_label(const sc_inst_t *inst, int i, const char *text, bool left)
{
    const int col_x = left ? 428 : 517, col_w = left ? 73 : 423;
    if (!fault_lab[i]) {
        fault_lab[i] = lv_label_create(inst->root);
        lv_obj_set_style_text_color(fault_lab[i], lv_color_hex(WHITE), 0);
    }
    lv_obj_t *l = fault_lab[i];
    lv_label_set_text(l, text);
    lv_obj_set_style_text_font(l, design_font(22, false, text), 0);
    lv_obj_update_layout(l);
    int lw = lv_obj_get_width(l), lh = lv_obj_get_height(l), y0 = 185 + 69 * (i / 2);
    lv_obj_set_pos(l, left ? col_x + (col_w - lw) / 2 : col_x + 16, y0 + (69 - lh) / 2);
}

static int fault_collect(const char *names[4], char texts[4][40])
{
    static const char *const nm[4] = { "BMS1", "BMS2", "BMS3", "MCU" };
    int n = 0;
    for (int k = 0; k < VEH_FAULT_ITEM_NUM && n < 4; k++) {
        int32_t code = vehicle_get_fault_code((veh_fault_item_e)k);
        if (!code) continue;
        names[n] = nm[k];
        if (k == VEH_FAULT_MCU) snprintf(texts[n], 40, "故障位 0x%02X", (unsigned)code);
        else                    snprintf(texts[n], 40, "故障码 0x%04X", (unsigned)code);
        n++;
    }
    return n;
}

static void bind_fault(const sc_inst_t *inst)
{
    const char *names[4];
    char texts[4][40];
    int n = fault_collect(names, texts);
    if (fault_off > n - 2) fault_off = n - 2;
    if (fault_off < 0) fault_off = 0;
    for (int r = 0; r < 2; r++) {
        int k = fault_off + r;
        if (k < n) {
            fault_label(inst, r * 2, names[k], true);
            fault_label(inst, r * 2 + 1, texts[k], false);
        } else if (n == 0 && r == 0) {
            fault_label(inst, 0, "--", true);
            fault_label(inst, 1, "无故障", false);
        } else {
            fault_label(inst, r * 2, "", true);
            fault_label(inst, r * 2 + 1, "", false);
        }
    }
}

/* ---------- OTA 升级进度页 ---------- */
static void bind_ota(const sc_inst_t *inst)
{
    vehicle_ota_info_t o;
    char t[16];
    if (vehicle_ota_get(VEHICLE_OTA_TARGET_HMI, &o) && o.state == VEHICLE_OTA_UPGRADING)
        snprintf(t, sizeof t, "%d%%", (int)o.progress_pct);
    else
        snprintf(t, sizeof t, "--%%");
    put_text(inst, "8%", 0, t);
    if (vehicle_ota_get(VEHICLE_OTA_TARGET_HMI, &o)) {
        if (o.state == VEHICLE_OTA_SUCCESS) { put_text(inst, "升级过程中不能断电。", 0, "升级完成"); put_text(inst, "8%", 0, "100%"); }
        else if (o.state == VEHICLE_OTA_FAILED) put_text(inst, "升级过程中不能断电。", 0, "升级失败");
    }
    {
        bool okg = vehicle_ota_get(VEHICLE_OTA_TARGET_HMI, &o);
        set_slider(inst, &ota_slider, (okg && o.state == VEHICLE_OTA_UPGRADING) ? o.progress_pct * 10 : (okg && o.state == VEHICLE_OTA_SUCCESS) ? 1000 : -1);
    }
}

/* ---------- 设置选项页 ---------- */
typedef struct {
    const char *page;
    int n;
    const char *opt[4];          /* 选项文字（设计稿占位）*/
    int  (*get)(void);           /* 当前值 -> 选项下标 */
    void (*apply)(int idx);
} opt_page_t;

static int get_lang(void)
{
    switch (vehicle_get_param_language()) {
    case LANGUAGE_CHINESE_OPTION: return 0;
    case LANGUAGE_THAI_OPTION:    return 2;
    default:                      return 1;           /* English */
    }
}
static void set_lang(int i)
{
    static const language_option_e v[3] = { LANGUAGE_CHINESE_OPTION, LANGUAGE_ENGLISH_OPTION, LANGUAGE_THAI_OPTION };
    vehicle_set_param_language((uint8_t)v[i]);
    global_refresh_language(language_option_to_lang_type(v[i]));
}
static int  get_display(void)      { return vehicle_get_param_display() > 2 ? 0 : vehicle_get_param_display(); }  /* 日 0 / 夜 1 / 自动 2 */
static void set_display(int i)     { vehicle_set_param_display((uint8_t)i); }
static int  get_time(void)         { return vehicle_get_param_time_format() ? 0 : 1; }                              /* 24h / 12h */
static void set_time(int i)        { vehicle_set_param_time_format(i == 0 ? 1 : 0); }
static int  get_unit(void)         { return vehicle_get_param_unit() == MPH ? 1 : 0; }
static void set_unit(int i)        { vehicle_set_param_unit(i == 1 ? MPH : KM_H); global_refresh_unit(i == 1 ? MPH : KM_H); }
static int  get_bright(void)       { return vehicle_get_brightness_is_auto() ? 0 : (vehicle_get_param_brightness() > 3 ? 3 : vehicle_get_param_brightness()); }
static void set_bright(int i)      { if (i == 0) vehicle_set_brightness_auto(); else vehicle_set_param_brightness((uint8_t)i); }
static int  get_ota(void)          { return 0; }
static void set_ota(int i)         { (void)i; }

static const opt_page_t opt_pages[] = {
    { "set_lang",    3, { "中 文", "English", "อักษรไทย" }, get_lang,    set_lang    },
    { "set_display", 3, { "日  间", "夜  间", "自  动" },       get_display, set_display },
    { "set_time",    2, { "24 h", "12 h" },                     get_time,    set_time    },
    { "set_unit",    2, { "公 制", "英 制" },                   get_unit,    set_unit    },
    { "set_bright",  4, { "自动调节", "1", "2", "3" },          get_bright,  set_bright  },
    { "set_ota",     4, { "HMI升级", "ADAS升级", "TBOX升级", "BMS升级" }, get_ota, set_ota },
};

static const opt_page_t *opt_find(const char *page)
{
    for (unsigned i = 0; i < sizeof opt_pages / sizeof opt_pages[0]; i++)
        if (!strcmp(opt_pages[i].page, page))
            return &opt_pages[i];
    return NULL;
}

static int cursor;

/* 高亮框 = 右侧 384×76 的矩形（设计稿的「矩形 66」），按光标项的行位移 */
static int find_highlight(const sc_inst_t *inst)
{
    for (int i = 0; i < inst->page->n; i++) {
        const sc_item_t *it = &inst->page->items[i];
        if ((it->kind == SC_RECT || it->kind == SC_IMG) && it->w == 384 && it->h == 76 && it->x >= 440)
            return i;
    }
    return -1;
}

static void opt_show_cursor(const opt_page_t *p, const sc_inst_t *inst)
{
    int hl = find_highlight(inst);
    int row0 = find_text(inst, p->opt[0], 0);
    if (row0 < 0)
        return;
    const sc_item_t *i0 = &inst->page->items[row0];
    for (int k = 0; k < p->n; k++) {
        int ti = find_text(inst, p->opt[k], 0);
        if (ti < 0) continue;
        design_scene_set_text_color(inst, inst->page->items[ti].id, k == cursor ? CYAN : WHITE);
        if (k == cursor && hl >= 0) {
            const sc_item_t *ik = &inst->page->items[ti];
            lv_obj_set_y(inst->objs[hl], inst->page->items[hl].y + (ik->y - i0->y));
        }
    }
}

/* 设置里不需要编辑态的「即时动作」页：目前没有 */
bool design_hooks_press(const char *page, sc_inst_t *inst)
{
    (void)page; (void)inst;               /* 蓝牙改成编辑态（可选设备），这里暂时没有即时动作页 */
    return false;
}

bool design_hooks_has_options(const char *page)
{
    return opt_find(page) != NULL || !strcmp(page, "set_volume") || !strcmp(page, "set_bt") || !strcmp(page, "set_fault");
}

void design_hooks_opt_enter(const char *page, sc_inst_t *inst)
{
    if (!strcmp(page, "set_volume")) { vol_row = 0; panel_focus(inst, vol_row); return; }
    if (!strcmp(page, "set_bt"))     { bt_row = 0; panel_focus(inst, bt_row); return; }
    if (!strcmp(page, "set_fault"))  { fault_off = 0; return; }
    const opt_page_t *p = opt_find(page);
    if (!p) return;
    cursor = p->get();
    if (cursor < 0 || cursor >= p->n) cursor = 0;
    opt_show_cursor(p, inst);
}

void design_hooks_opt_move(const char *page, sc_inst_t *inst, int dir)
{
    if (!strcmp(page, "set_volume")) { vol_step(inst, -dir); return; }     /* UP(dir=-1) = 加 */
    if (!strcmp(page, "set_bt"))     { int n = bt_rows(); bt_row = (bt_row + n + dir) % n; panel_focus(inst, bt_row); return; }
    if (!strcmp(page, "set_fault"))  { fault_off += dir; bind_fault(inst); return; }
    const opt_page_t *p = opt_find(page);
    if (!p) return;
    cursor = (cursor + p->n + dir) % p->n;
    opt_show_cursor(p, inst);
}

int design_hooks_opt_apply(const char *page, sc_inst_t *inst)
{
    if (!strcmp(page, "set_volume")) {
        if (++vol_row >= 3) { vol_row = -1; panel_focus(inst, -1); return DESIGN_OPT_DONE; }
        panel_focus(inst, vol_row);
        return DESIGN_OPT_STAY;
    }
    if (!strcmp(page, "set_bt"))    { bt_apply(inst); return DESIGN_OPT_STAY; }
    if (!strcmp(page, "set_fault")) return DESIGN_OPT_DONE;
    const opt_page_t *p = opt_find(page);
    if (!p) return DESIGN_OPT_DONE;
    if (!strcmp(page, "set_ota")) {
        static const vehicle_ota_target_e tgt[4] = { VEHICLE_OTA_TARGET_HMI, VEHICLE_OTA_TARGET_ADAS, VEHICLE_OTA_TARGET_TBOX, VEHICLE_OTA_TARGET_BMS };
        if (vehicle_ota_start(tgt[cursor]) == 0)
            return DESIGN_OPT_OPEN_OTA;
        design_toast("没有可用的升级包");
        return DESIGN_OPT_DONE;
    }
    p->apply(cursor);
    vehicle_save_param();                 /* 设置页改参数后立即落盘（值没变中间层会判重跳过） */
    (void)inst;
    return DESIGN_OPT_DONE;
}

/* ---------- 入口 ---------- */
static void bind_all(const char *page, sc_inst_t *inst)
{
    bind_common(inst);
    if (!strcmp(page, "status"))                 bind_status(inst);
    else if (!strncmp(page, "music", 5))         bind_music(inst);
    else if (!strcmp(page, "home_call"))         bind_home_call(inst);
    else if (!strncmp(page, "link_", 5))         { bind_link(inst); if (!strcmp(page, "link_wait")) bind_qr(inst); }
    else if (!strcmp(page, "set_system"))        bind_system(inst);
    else if (!strcmp(page, "set_bt"))            bind_bt(inst);
    else if (!strcmp(page, "set_volume"))        bind_volume(inst);
    else if (!strcmp(page, "set_fault"))         bind_fault(inst);
    else if (!strcmp(page, "ota_hmi"))           bind_ota(inst);
}

void design_hooks_show(const char *page, sc_inst_t *inst)
{
    cells_state = -1;
    chev_state = -1;
    gauge_attach(inst);
    qr_obj = NULL;
    qr_last[0] = '\0';
    vol_row = -1;
    bt_row = -1;
    fault_off = 0;
    memset(fault_lab, 0, sizeof fault_lab);
    bind_all(page, inst);
    if (!strcmp(page, "set_volume")) panel_focus(inst, -1);
    const opt_page_t *p = opt_find(page);
    if (p) {                                     /* 选项页：高亮先放在当前值上 */
        cursor = p->get();
        if (cursor < 0 || cursor >= p->n) cursor = 0;
        opt_show_cursor(p, inst);
    }
}

void design_hooks_tick(const char *page, sc_inst_t *inst)
{
    bind_all(page, inst);
}
