// src/view/reverse_view/reverse_view.c — 倒车页控制器
// 整页切换语义：window_open 后 reverse_page 为最顶 normal 窗，home 挂起不绘制
// （wm 每帧只画最顶 normal 窗 + 其上 overlay），页面透明区域留给底层摄像头视频流。
// 禁用 navigator_switch_to(REVERSE_PAGE, TRUE)：restack 在顶的 top_bar 会被
// 误当"当前窗口"关掉（view_manager.c:210 同款坑）。
// 订阅分两级：控制器档位监视锚 window_manager（幂等守卫，仿 view_manager_init）；
// 页内速度/单位刷新锚 reverse_page 窗口（MVVM_BIND，关窗随 EVT_DESTROY 自动注销）。
#include "reverse_view.h"
#include "awtk.h"
#include "MVVM/core/binding.h"
#include "MVVM/viewModel/dashboard_vm.h"
#include "MVVM/model/dashboard_model.h"
#include "MVVM/viewModel/settings_vm.h"
#include "view/home_view/dash_view.h"
#include "proxy/vehicle_data.h"

#define REVERSE_PAGE_NAME "reverse_page"

static widget_t* s_page = NULL;      /* 已开倒车页；窗口销毁(EVT_DESTROY)自清 */
static bool_t    s_hooked = FALSE;   /* wm 级订阅守卫（主题切换重开 home 重入） */
static int       s_ctrl_token;       /* 控制器订阅 ctx 令牌：off 按地址精确匹配 */

/* ---- 页内刷新（仅 s_page 非空时生效） ---- */

static const char* re_unit_text(void) {
    return (settings_vm_get_unit() == SETTINGS_UNIT_MILE) ? "mph" : "km/h";
}

static void page_refresh_speed(void) {
    widget_t* speed = (s_page != NULL) ? widget_lookup(s_page, "re_speed", TRUE) : NULL;
    if (speed != NULL) {
        char buf[16];
        const dashboard_model_t* m = dashboard_model_get_data();
        tk_snprintf(buf, sizeof(buf), "%d", dash_speed_display((int32_t)m->speed));
        widget_set_text_utf8(speed, buf);
    }
}

static void page_refresh_unit(void) {
    widget_t* unit = (s_page != NULL) ? widget_lookup(s_page, "re_unit", TRUE) : NULL;
    if (unit != NULL) {
        widget_set_text_utf8(unit, re_unit_text());
    }
}

/* ---- 页内订阅（锚 s_page，载荷与 dash_view 同构） ---- */

static void on_page_dash(void* ctx, const void* value) {
    (void)ctx;
    dashboard_vm_change_t* ch = (dashboard_vm_change_t*)value;
    if (ch == NULL || ch->field != DASHBOARD_FIELD_SPEED) return;
    page_refresh_speed();
}

static void on_page_unit(void* ctx, const void* value) {
    (void)ctx;
    settings_change_t* ch = (settings_change_t*)value;
    if (ch == NULL || ch->field != SETTINGS_FIELD_UNIT) return;
    page_refresh_unit();
    page_refresh_speed();   /* 单位切换按当前值重算（mph 四舍五入随值变化） */
}

/* ---- 开/关页 ---- */

/* 页被外部关闭（主题切换强关等）时自清指针（仿 alarm_view on_popup_destroy） */
static ret_t on_page_destroy(void* ctx, event_t* e) {
    (void)ctx;
    if ((widget_t*)e->target != s_page) return RET_OK;   /* 旧窗迟到销毁不误清 */
    s_page = NULL;
    return RET_OK;
}

#if ON_PC_CACLE == 0
extern void clear_rect(float x, float y, float w, float h, float a, float r, float g, float b);
#endif

ret_t on_clear_bg(void *ctx, event_t *e)
{
    (void)ctx ; 
    (void)e   ;
    printf("on_clear_bg\n");
#if ON_PC_CACLE == 0
  clear_rect(0, 0, HCN_LCD_WIDTH, HCN_LCD_HEIGHT, 0, 0, 0, 0);
#endif

  return RET_OK;
}

static void page_open(void) {
    return_if_fail(s_page == NULL);
    log_debug("reverse_view: page_open enter\n");   /* TODO-REMOVE 诊断 */
    s_page = window_open(REVERSE_PAGE_NAME);
    if (s_page == NULL) {
        log_debug("reverse_view: window_open FAILED\n");   /* TODO-REMOVE 诊断 */
    }
    return_if_fail(s_page != NULL);
    widget_on(s_page, EVT_DESTROY, on_page_destroy, NULL);
    widget_on(s_page , EVT_BEFORE_PAINT     , on_clear_bg, s_page );
    /* 页内订阅锚页窗口：关窗自动注销。emitter 迭代安全：on 前插当轮不访，
     * off 非 curr 节点立即摘除（emit 循环已缓存 next） */
    MVVM_BIND(s_page, dashboard_vm_emitter(), on_page_dash);
    MVVM_BIND(s_page, settings_vm_get_emitter(), on_page_unit);
    page_refresh_speed();
    page_refresh_unit();
}

static void page_close(void) {
    if (s_page != NULL) {
        widget_t* w = s_page;
        s_page = NULL;
        if (window_close(w) != RET_OK) {
            window_close_force(w);   /* 尚未 open 完成时的兜底（EVT_DESTROY 仍触发自清） */
        }
    }
}

/* ---- 控制器（档位驱动） ---- */

static void on_ctrl_dash(void* ctx, const void* value) {
    (void)ctx;
    dashboard_vm_change_t* ch = (dashboard_vm_change_t*)value;
    const dashboard_model_t* m = NULL;
    if (ch == NULL || ch->field != DASHBOARD_FIELD_GEAR) return;
    m = dashboard_model_get_data();
    log_debug("reverse_view: on_ctrl_dash gear=%d\n", (int)m->gear);   /* TODO-REMOVE 诊断 */
    if (m->gear == DASHBOARD_GEAR_REVERSE) {
        page_open();
    } else {
        page_close();   /* INVALID/N/P/D 一律退出倒车态 */
    }
}

ret_t reverse_view_init(void) {
    if (s_hooked) return RET_OK;
    s_hooked = TRUE;
    /* 不用 MVVM_BIND 绑 wm：wm 永不销毁，binding 结构体无释放路径，直挂直摘 */
    mvvm_emitter_on(dashboard_vm_emitter(), on_ctrl_dash, &s_ctrl_token);

    /* 防御性初始态查询：emit 仅变化时触发，开机即 R 档（或主题切换重开 home）补开窗 */
    if (dashboard_model_get_data()->gear == DASHBOARD_GEAR_REVERSE) {
        page_open();
    }
    return RET_OK;
}

ret_t reverse_view_deinit(void) {
    if (!s_hooked) return RET_OK;
    mvvm_emitter_off(dashboard_vm_emitter(), &s_ctrl_token);
    s_hooked = FALSE;
    page_close();
    return RET_OK;
}
