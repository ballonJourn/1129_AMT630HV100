#ifndef HOME_VIEW_INTERFACE_H
#define HOME_VIEW_INTERFACE_H

/* 逻辑层（logic.c / selfcheck.c / custom.c）当年对「主界面」的全部调用。
 * 旧 view/home_view 删除后，由 design_ui/design_compat.c 实现：值先落到 design_live，
 * 设计稿页面要用时从那里取。接口名和签名保持不变，所以业务逻辑一行没改。 */

#include <stdint.h>
#include <stdbool.h>
#include "design_types.h"

/* 主界面实时数据（逻辑层每次刷新都会更新这里） */
typedef struct {
    int      speed, power;
    int      soc[3];
    int      battery_voltage;
    int      gear, mode_index;
    double   odo, trip;
    int32_t  range;           /* <0 无效 */
    unit_e   unit;
    int      clock_hour, clock_min;
    bool     clock_colon;
    bool     clock_valid;          /* RTC 时间有效（没设过时间时为 false，显示 "--:--"）*/
    int32_t  signal[ICON_SIGNAL_NUM_MAX];
    bool     signal_visible;
    bool     stopped;
} design_live_t;
extern design_live_t design_live;

void home_refresh_speed(uint32_t speed);
void home_refresh_speed_sweep(void);   /* 自检开始：速度弧 + 指针按时间扫一遍（扫表期间 home_refresh_speed 对弧/指针不起作用） */
void home_refresh_speed_power(uint32_t pct);
void home_refresh_speed_unit(unit_e unit);
void home_refresh_stop_state(bool istop);
void home_refresh_gear(gear_e g);
void home_refresh_drv_mode(drv_mode_e m);
void home_refresh_mode_index(int idx);
void home_refresh_battery(int soc1, int soc2, int soc3);
void home_refresh_battery_voltage(int vol);
void home_refresh_odo(double odo);
void home_refresh_trip(double trip);
void home_refresh_range(int32_t value, unit_e unit);
void home_refresh_mileage_unit(unit_e unit);
void home_refresh_electrical(int mileage);
void home_refresh_electrical_unit(unit_e unit);
void home_refresh_rpm(int rpm);
void home_refresh_signal(signal_e icon, int32_t state);
void home_refresh_signal_visible(bool visible);
void home_refresh_clock_min(int m);
void home_refresh_clock_hour(int h);
void home_refresh_clock_colon(bool visible);
void home_refresh_clock_valid(bool valid);
void home_page_update_current_language(void);

/* 速度 / 功率平滑累加器（原样搬自 speed_view.c） */
void speed_view_run(int target);
int  speed_view_current(void);
void speed_view_set_current(int value);
void power_view_run(int target);
int  power_view_current(void);
void power_view_set_current(int value);

#endif
