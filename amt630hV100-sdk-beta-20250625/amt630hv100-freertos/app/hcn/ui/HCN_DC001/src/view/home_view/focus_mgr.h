// src/view/home_view/focus_mgr.h — 轻量焦点管理器
// 规则：根域环 = dock(3)+右列(3) 扁平链，UP/DOWN 只在根域环移动；
// 压栈域(左面板/右面板/设置菜单/设置内容卡/搜索弹层)只能 SET 下钻、BACK 弹出；
// 触摸同步焦点位置与当前域跟随命中控件移动，但不压栈/弹栈；确认 = 对焦点控件派发 EVT_CLICK。
#ifndef FOCUS_MGR_H
#define FOCUS_MGR_H

#include "awtk.h"

BEGIN_C_DECLS

typedef enum {
    FOCUS_SCOPE_ROOT = 0,     /* dock 3项 + 右列 3项 扁平链 */
    FOCUS_SCOPE_LEFT_PANEL,   /* 左面板控件(音乐/收音机/电话页) */
    FOCUS_SCOPE_RIGHT_PANEL,  /* 右面板行(空调/灯光) */
    FOCUS_SCOPE_SETTINGS_MENU,
    FOCUS_SCOPE_SETTINGS_CARD,
    FOCUS_SCOPE_RADIO_SEARCH,
    FOCUS_SCOPE_MAX,
} focus_scope_e;

typedef enum {
    FOCUS_DIR_UP = -1,
    FOCUS_DIR_DOWN = 1,
} focus_dir_e;

ret_t focus_mgr_init(widget_t* win);
ret_t focus_mgr_deinit(void);

ret_t focus_mgr_move(focus_dir_e dir);      /* UP/DOWN：当前域内移动(根域环跨界互跳) */
ret_t focus_mgr_confirm(void);              /* SET/ENTER：焦点控件派发 EVT_CLICK */
ret_t focus_mgr_back(void);                 /* BACK：弹栈到根域,根域无操作 */

/* 下钻(由按键桥/各view调用)。
 * 契约：调用方必须保证仅在对应模式/弹层可见时才下钻，本模块不校验模式门禁
 * （焦点在哪是机制、何时允许是策略，模式可见性归 mode_ctrl/settings_view 管），
 * 违规下钻由调用方负责。
 * enter_scope 从域记忆点进入；enter_scope_at 从 start_index 起环形找第一个
 * 可聚焦项再进入——跨页下钻(左面板按 dock 页/设置卡按内容卡页)应传页首索引，
 * 页内无可聚焦项(如系统信息卡)则不进入、保持原域。 */
ret_t focus_mgr_enter_scope(focus_scope_e scope);
ret_t focus_mgr_enter_scope_at(focus_scope_e scope, int32_t start_index);
focus_scope_e focus_mgr_current_scope(void);
/* 返回当前焦点控件；裸指针无引用计数，仅限当前事件循环内使用 */
widget_t* focus_mgr_focused_widget(void);

ret_t focus_mgr_sync(widget_t* target);     /* 触摸同步：焦点位置与当前域跟随命中控件移动,但不压栈/弹栈 */
/* 全局点击钩子(home_page_init 注册一次)。EVT_CLICK 只派发给命中叶子自身、不冒泡到 window,
 * 故挂 window 级 EVT_POINTER_UP 捕获全窗点击(内部按坐标命中测试定位实际控件)。 */
ret_t focus_mgr_attach_click_sync(widget_t* win);

END_C_DECLS

#endif /* FOCUS_MGR_H */
