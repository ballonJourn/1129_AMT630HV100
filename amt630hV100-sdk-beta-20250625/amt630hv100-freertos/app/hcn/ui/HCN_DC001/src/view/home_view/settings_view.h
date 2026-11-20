// src/view/home_view/settings_view.h — 设置：菜单 + 内容卡(11页)
#ifndef SETTINGS_VIEW_H
#define SETTINGS_VIEW_H

#include "awtk.h"

BEGIN_C_DECLS

// 页序与 home_page.xml st_card_slider 子页顺序一一对应（slide_view 按索引换页；
// 驻车电源页在 XML 中位于最后，菜单显示位置由 st_menu_parking 的 y 坐标决定）
typedef enum {
    ST_PAGE_LANG = 0,
    ST_PAGE_SOUND,
    ST_PAGE_BT,
    ST_PAGE_DISPLAY,
    ST_PAGE_SYSTEM,
    ST_PAGE_TIME,
    ST_PAGE_BRIGHT,
    ST_PAGE_REGEN,
    ST_PAGE_UNIT,
    ST_PAGE_PARKING,
    ST_PAGE_MAX,
} st_page_e;

ret_t settings_view_init(widget_t* win);
ret_t settings_view_deinit(void);

ret_t settings_view_show_menu(void);               // 进设置模式：显示菜单域
ret_t settings_view_open_page(st_page_e page);     // 打开某内容卡(菜单点击)
ret_t settings_view_hide(void);                    // 退出设置模式

/* 系统页 SN/MCU 版本/软件版本文本刷新（原旧 set_view/device.c 的 refresh_sn/ver/mcu，
 * Task 16 迁入：控件名换成新 XML 的 st_sys_*，s_root 为 NULL 时安全空操作） */
ret_t settings_view_refresh_sn(const char* sn);
ret_t settings_view_refresh_ver(const char* ver);
ret_t settings_view_refresh_mcu(const char* mcu);

END_C_DECLS
#endif
