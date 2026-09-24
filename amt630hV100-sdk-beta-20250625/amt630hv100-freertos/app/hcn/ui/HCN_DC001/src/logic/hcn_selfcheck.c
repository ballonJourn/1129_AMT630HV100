#include "hcn_selfcheck.h"
#include "awtk.h"
#include "hcn_logic.h"
#include "proxy/vehicle_data.h"
#include "MVVM/model/dashboard_model.h"
/* 自检扫动用 RPM_MAX/SPEED_MAX；原先经 hcn_logic.h→home_view_interface.h 间接获得
 * common.h，Task 15 重写 home_view_interface.h 后显式补齐 */
#include "view/home_view/common.h"
#include "dashboard_state/hcn_dev_state.h"
#include "mileage_calc.h"

#define SELF_CHECK_DURATION 1200 
#define SELF_CHECK_INTERVAL 50

typedef struct {
    uint32_t timer_id;
    uint32_t start_tick ;
    uint16_t check_count;
    check_state_e state;

}checkself_manager_t ;

static checkself_manager_t manager = { 0 };

static int max_check_count = 30;
static double half_check_count;
static double rpm_div;
static double speed_div;

static void handle_state_idle() {
  // TODO: Implement idle state logic if needed
}

static void handle_state_waiting() {
    uint32_t elapsed = time_now_ms() - manager.start_tick;

#if ON_PC_CACLE == 0
    if (get_boot_animation_status() == ANIMATION_STATE_RUNNING)
        set_check_self_state(CHECK_SELF_STATE_START) ;
#else 
    if (elapsed > 1000) ;
#endif
    else
    {   //动画播放完毕
        manager.state      = CHECK_STATE_CHECKING;
        manager.start_tick = time_now_ms();
        printf("selfcheck start\n");
    }

    return ; 
}

static void handle_state_checking() {
    manager.check_count++;

    if (manager.check_count > max_check_count) {
        manager.state = CHECK_STATE_FINISHED;
        printf("selfcheck end elapsed time = %llu ms\n" , time_now_ms() - manager.start_tick);
        return ;
    }

    int count = (manager.check_count > half_check_count)
                    ? (max_check_count - manager.check_count)
                    : manager.check_count;

    int rpm_value   = (int)(count * rpm_div);
    int speed_value = (int)(count * speed_div);

    // printf(" handle_state_checking rpm_value = %d speed_value = %d\n", rpm_value, speed_value);
    /* 自检指针扫动直接写 dashboard_model（不经 proxy 轮询），经 dashboard_vm →
     * dash_view 订阅链路上屏；旧 home_refresh_rpm/speed 直推旧视图已废弃 */
    dashboard_model_set(DASHBOARD_FIELD_RPM, &rpm_value);
    dashboard_model_set(DASHBOARD_FIELD_SPEED, &speed_value);

    return ;
}

static void handle_state_finished() {
    if (manager.timer_id) {
        timer_remove(manager.timer_id);
        manager.timer_id = 0;
    }

    set_check_self_state(CHECK_SELF_STATE_SUCCESS) ;

    manager.state       = CHECK_STATE_FINISHED ;
#if ON_PC_CACLE == 0
    mileage_calc_init();
#endif
    return ;
}

static ret_t on_handle_timer(const timer_info_t *info) {
    (void)info ;
    switch (manager.state) 
    {
        case CHECK_STATE_IDLE:
            handle_state_idle();
            break;
        case CHECK_STATE_WAITING:
            handle_state_waiting();
            break;
        case CHECK_STATE_CHECKING:
            handle_state_checking();
            break;
        case CHECK_STATE_FINISHED:
            handle_state_finished();
            break;
        default:
            printf("Unknown state in checkself manager");
            break;
    }

    return RET_REPEAT ;
}


void selfcheck_init() {
    manager.state       = CHECK_STATE_WAITING;
    manager.start_tick  = time_now_ms() ;
    manager.check_count = 0 ;
    max_check_count     = SELF_CHECK_DURATION / SELF_CHECK_INTERVAL ;
    half_check_count    = max_check_count / 2.0 ;

    rpm_div             = (double)(RPM_MAX )   / half_check_count;
    speed_div           = (double)(SPEED_MAX) / half_check_count;

    /* 旧 home_refresh_signal_visible(TRUE)（signal_view）已随 Task 16 删除：
     * 新 UI 自检扫动由 dashboard 模型驱动，无需开关信号视图可见性 */

    manager.timer_id    = timer_add(on_handle_timer, NULL, SELF_CHECK_INTERVAL);
    if (manager.timer_id == 0) {
        printf("Failed to add timer for checkself manager \n");
        return;
    }
}

int checkself_get_state() {
    return manager.state ;
}

void checkself_set_state(check_state_e _state) {
    manager.state = _state ;
}
