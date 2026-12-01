#ifndef UI_INIT_H
#define UI_INIT_H

#ifdef __cplusplus
extern "C" {
#endif

/* 仪表界面入口：由 LVGL 线程在 INIT_LATE_APP 调用。界面是 MasterGo 设计稿（design_ui/），
 * 业务逻辑（logic/、selfcheck、mileage_calc、button_manager……）沿用原来的。 */
void ui_init(void);

#ifdef __cplusplus
}
#endif

#endif
