/* 旧「主界面」接口的实现：逻辑层照旧调用 home_refresh_*，数据落到 design_live，
 * 设计稿页面按需取用。业务逻辑（logic/、selfcheck、mileage_calc……）不用改。 */
#include <stdlib.h>
#include <string.h>
#include "home_view_interface.h"
#include "display.h"
#include "language.h"
#include "aic_lang.h"
#include "design_page.h"
#include "design_theme.h"
#include "design_hooks.h"

design_live_t design_live = { .clock_colon = true };

void home_refresh_speed(uint32_t v)             { design_live.speed = (int)v; }
void home_refresh_speed_sweep(void)             { design_hooks_gauge_sweep(); }
void home_refresh_speed_power(uint32_t pct)     { design_live.power = (int)pct; }
void home_refresh_speed_unit(unit_e u)          { design_live.unit = u; }
void home_refresh_stop_state(bool istop)        { design_live.stopped = istop; }
void home_refresh_gear(gear_e g)                { design_live.gear = (int)g; }
void home_refresh_drv_mode(drv_mode_e m)        { (void)m; }
void home_refresh_mode_index(int idx)           { design_live.mode_index = idx; }
void home_refresh_battery(int a, int b, int c)  { design_live.soc[0] = a; design_live.soc[1] = b; design_live.soc[2] = c; }
void home_refresh_battery_voltage(int v)        { design_live.battery_voltage = v; }
void home_refresh_odo(double odo)               { design_live.odo = odo; }
void home_refresh_trip(double trip)             { design_live.trip = trip; }
void home_refresh_range(int32_t v, unit_e u)    { design_live.range = v; design_live.unit = u; }
void home_refresh_mileage_unit(unit_e u)        { design_live.unit = u; }
void home_refresh_electrical(int m)             { (void)m; }
void home_refresh_electrical_unit(unit_e u)     { design_live.unit = u; }
void home_refresh_rpm(int rpm)                  { (void)rpm; }
void home_refresh_signal(signal_e i, int32_t s) { if ((int)i >= 0 && i < ICON_SIGNAL_NUM_MAX) design_live.signal[i] = s; }
void home_refresh_signal_visible(bool v)        { design_live.signal_visible = v; }
void home_refresh_clock_min(int m)              { design_live.clock_min = m; }
void home_refresh_clock_hour(int h)             { design_live.clock_hour = h; }
void home_refresh_clock_colon(bool v)           { design_live.clock_colon = v; design_nav_refresh_clock(); }
void home_refresh_clock_valid(bool v)           { design_live.clock_valid = v; }

/* 换语言：设计稿页面下次创建时按新语言取字体；已显示的页面这里重建一次 */
void home_page_update_current_language(void)    { design_nav_relayout(); }

/* 主题：option 只是触发，实际模式（自动时看光感）以中间层 vehicle_get_cur_display_mode() 为准；变了就重建当前页 */
void global_refresh_display(display_option_e option)
{
    (void)option;
    if (design_theme_poll())
        design_nav_theme_changed();
}

/* ---- 语言选项 -> 系统语言（设计稿语言页：中文 / English / ไทย，其余回落英文） ---- */
lang_type_t language_option_to_lang_type(language_option_e o)
{
    switch (o) {
    case LANGUAGE_CHINESE_OPTION: return AIC_LANG_CH;
    case LANGUAGE_THAI_OPTION:    return AIC_LANG_TH;
    case LANGUAGE_ENGLISH_OPTION:
    default:                      return AIC_LANG_EN;
    }
}

/* ---- 速度 / 功率平滑累加器（原样搬自 view/home_view/speed_view.c） ---- */
typedef struct { int previous, current, data, accumulated; } data_accumulator_t;
static data_accumulator_t acc       = { .current = 0, .accumulated = 1, .previous = 0 };
static data_accumulator_t power_acc = { .current = 0, .accumulated = 1, .previous = 0 };

static void run(data_accumulator_t *a, int max_step, int step)
{
    int target = a->data;
    if (a->previous != target) {
        int diff = abs(a->previous - target);
        if (diff > max_step) a->accumulated = diff / 5;
        else                 a->accumulated = step;
        a->previous = target;
    }
    int inc = a->accumulated;
    if (a->current < target)      a->current = (a->current + inc > target) ? target : a->current + inc;
    else if (a->current > target) a->current = (a->current - inc < target) ? target : a->current - inc;
}

static inline bool should_update(int target, int current)
{
    return (target <= 2 || target > current || (target + 2) < current);
}

void speed_view_run(int target)       { acc.data = target; if (should_update(acc.data, acc.current)) run(&acc, 20, 1); }
int  speed_view_current(void)         { return acc.current; }
void speed_view_set_current(int v)    { acc.current = v; }
void power_view_run(int target)       { power_acc.data = target; if (should_update(power_acc.data, power_acc.current)) run(&power_acc, 2700, 270); }
int  power_view_current(void)         { return power_acc.current; }
void power_view_set_current(int v)    { power_acc.current = v; }
