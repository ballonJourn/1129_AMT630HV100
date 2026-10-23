#include <stdio.h>
#include <stdlib.h>
#include "view/home_view/common.h"            /* HOME_PAGE/DEVICE_PAGE 等窗口名常量 */
#include "view/home_view/home_page_key.h"
#include "view/home_view/focus_mgr.h"
#include "MVVM/viewModel/ui_state_vm.h"
#include "device_view/device_logic.h"
#include "proxy/vehicle_data.h"               /* ON_PC_CACLE 宏定义（固件侧专用 include 依赖它） */
#include "proxy/bluetooth_data.h"
#include "common/navigator.h"
#include "view_manager.h"
#include "logic/hcn_selfcheck.h"
#include "logic/mileage_calc.h"
#if !ON_PC_CACLE
#include "key_module/hcn_key_common.h"
#include "uart_communicate/hcn_uart_send_cmd.h"
#endif

#define OTA_PAGE_INTERVAL 35

/* 旧UI的current_dock/current_level菜单栈已由 focus_mgr 焦点域取代，
 * 删除全部旧引用者后 current_level 及 get/set_current_level 一并移除 */
static bool ready_press = true ;

/* home 是否处于"根域且无覆盖层"（BACK 长按清里程 / 超长按进 DEVICE_PAGE 的门禁）。
 * 只看焦点域不够：触摸打开弹层/设置时焦点可能仍留在原域，故同时查 ui_state 覆盖层 */
static bool_t is_home_root_idle(void)
{
    widget_t* top_win_ = window_manager_get_top_window(window_manager());
    const ui_state_model_t* m = ui_state_vm_get_data();

    if (top_win_ == NULL || !tk_str_eq(top_win_->name, HOME_PAGE))
        return FALSE;

    if (focus_mgr_current_scope() != FOCUS_SCOPE_ROOT)
        return FALSE;

    if (m != NULL && (m->settings_mode || m->radio_search))
        return FALSE;

    return TRUE;
}

#define HCN_KEY_DISPATCH(keyType)      do {                                                           \
            widget_t* top_win_ = window_manager_get_top_window(window_manager());                     \
            widget_t* top_main_ = window_manager_get_top_main_window(window_manager());               \
            const char* top_win_name = (top_win_ != NULL) ? top_win_->name : NULL;                    \
            const char* main_name = (top_main_ != NULL) ? top_main_->name : NULL;                     \
            if (top_win_ == NULL) return;                                                             \
            if (tk_str_eq(top_win_name, HOME_PAGE) ||                                                 \
                (tk_str_eq(top_win_name, "alarm_popup") && main_name && tk_str_eq(main_name, HOME_PAGE))) {   \
                home_page_deal_key_##keyType();                                                       \
            } else if (tk_str_eq(top_win_name, DEVICE_PAGE) ||                                        \
                       (tk_str_eq(top_win_name, "alarm_popup") && main_name && tk_str_eq(main_name, DEVICE_PAGE))) { \
                device_page_deal_key_##keyType();                                                     \
            }                                                                                         \
        } while(0);


static ret_t on_key_event(void* ctx, event_t* e)
{
    key_event_t* evt = (key_event_t*)e;
    uint32_t key     = evt->key;

    if (e->type == EVT_KEY_DOWN){
        switch (key)
        {
            case TK_KEY_w:
                deal_key_up_short_press() ;
                break;
            case TK_KEY_s:
                deal_key_down_short_press();
                break;
            case TK_KEY_a:
                deal_key_back_short_press();
                break;
            case TK_KEY_d:
                deal_key_set_short_press() ;
                break;
            default:
                printf("Unhandled key event: %u", key);
                break;
        }
    }
    else if (e->type == EVT_KEY_LONG_PRESS){
        if (key == TK_KEY_d)
        {
            get_demonstration_state() ? demonstration_stop() : demonstration_start();
        }
        else if(key == TK_KEY_w)
        {
            navigator_switch_to(DEVICE_PAGE , false) ;
        }

    }
    return RET_OK;
}

#if !ON_PC_CACLE
static void hcn_key_handle(uint8_t id)
{

    printf( "set_key_cb key = %d \n", id) ;

    if (!ready_press || checkself_get_state() != CHECK_STATE_FINISHED )
        return ;

    switch (id)
    {
        case  MODE_KEY_LONG_PR   :
                get_demonstration_state() ? demonstration_stop() : demonstration_start();  //取消演示模式
                break;

        case  BACK_KEY_SHORT_PR :
                deal_key_back_short_press() ;
                break;

        case  BACK_KEY_LONG_PR:
                deal_key_back_long_press();
                break;

        case  SET_KEY_SHORT_PR  :
                deal_key_set_short_press()  ;
                break;

        case  UP_KEY_SHORT_PR   :
                deal_key_up_short_press()   ;
                break;

        case  MODE_KEY_SHORT_PR :
                deal_key_down_short_press() ;
                break;

        case  SET_KEY_SUPER_LONG_PR :
                deal_key_super_long_press() ;
                break;
        default:
                break;
    }

    return ;
}

ret_t on_idle_queue(const idle_info_t* idle)
{
    if (NULL == idle)
        return RET_REMOVE;

    uint8_t key = (uint8_t)(uintptr_t)idle->ctx ;

    hcn_key_handle(key) ;

    return RET_REMOVE;
}

static uint32_t g_key_queued_count = 0;

static void hcn_key_cb(uint8_t id)
{
    g_key_queued_count++;
    ret_t ret = idle_queue(on_idle_queue ,(void*)(uintptr_t)id) ;
    if (ret != RET_OK) {
        printf("[DIAG-KEY] idle_queue FAILED! key=%d queued=%lu\n",
               id, (unsigned long)g_key_queued_count);
    }
    return ;
}
#endif

static uint64_t start_time = 0 ;

ret_t view_manager_init(widget_t* parent)
{
    /* 幂等守卫：EVT_KEY_DOWN/LONG_PRESS 挂在 window_manager（生命周期=整机）上，
     * home_page 重建（如主题切换重开窗口）会再次 init——重复挂接会导致一次按键
     * 分发多次。window_manager 级回调只需挂一次，重复调用直接返回 */
    static bool_t s_key_hooked = FALSE;

    if(parent == NULL) return RET_FAIL;
    if (s_key_hooked) return RET_OK;

    widget_on( window_manager(), EVT_KEY_DOWN,       on_key_event, NULL);
    widget_on( window_manager(), EVT_KEY_LONG_PRESS, on_key_event, NULL);

#if !ON_PC_CACLE
    set_key_event_cb(hcn_key_cb);
#endif

    start_time = time_now_s();
    s_key_hooked = TRUE;

    return RET_OK ;
}


void deal_key_set_short_press()
{
    if (vehicle_buluetooth_is_calling())
        vehicle_calling_pick_up();
    else {
        HCN_KEY_DISPATCH(set);
    }

    return ;
}


void deal_key_back_short_press()
{
    widget_t* top_win_ = window_manager_get_top_window(window_manager());

    /* 隐藏功能页：纯触摸页，仅响应 BACK 回主页（up/down/set 不分发） */
    if (top_win_ != NULL && tk_str_eq(top_win_->name, HIDDEN_PAGE)) {
        navigator_switch_to(HOME_PAGE, TREUE);
        return;
    }

    if (vehicle_buluetooth_is_calling())
        vehicle_calling_hung_up();
    else
        HCN_KEY_DISPATCH(back);

    return ;
}


void deal_key_back_long_press()
{
    /* BACK 长按清小计里程：旧条件"信息页+根层级"在新UI下等价于 home 根域且无覆盖层 */
    if (is_home_root_idle())
    {
#if !ON_PC_CACLE
        mileage_clear_trip();
#endif
        printf("mileage_clear_trip \n");
    }
}


void deal_key_up_short_press()
{
    HCN_KEY_DISPATCH(up);
    return ;
}


void deal_key_down_short_press()
{
    HCN_KEY_DISPATCH(down);
    return ;
}

void deal_key_super_long_press()
{
    /* 超长按进 DEVICE_PAGE：开机后 OTA_PAGE_INTERVAL 秒内且 home 处于根域才放行 */
    uint64_t currentTime = time_now_s();
    if ( ((currentTime - start_time ) <= OTA_PAGE_INTERVAL ) && is_home_root_idle() )
    {
        navigator_switch_to(DEVICE_PAGE , false) ;
    }
    else
        printf("Can not open! Timer Interval = [%llu] or Focused Item Not the First One \n" ,currentTime - start_time);

    return  ;
}


void set_ready_press_state(bool state )
{
    ready_press = state ;
    return ;
}

bool get_ready_press_state()
{
    return ready_press ;
}


/* ── 演示模式（自旧 animation_ctrl.c 迁入，Task 16） ──
 * 原实现依赖 home XML 的 "animation_demo" 动画器驱动 UI 轮播；
 * 新 home_page.xml 无该动画器，start 仅置位（animation 调用为安全空操作），
 * 状态位仍有效：演示期间 timer_refresh_50_ms 暂停数据刷新 */
static bool is_demo_state = false ;

ret_t demonstration_start()
{
    widget_start_animator(NULL , "animation_demo");
    is_demo_state = true ;

    return RET_OK ;
}

ret_t demonstration_stop()
{
    widget_stop_animator(NULL , "animation_demo");
    is_demo_state = false ;
    return RET_OK ;
}

bool get_demonstration_state()
{
    return is_demo_state ;
}

