// ：车图页是状态页，门开即显示，带车速>5km/h 条件；
// 提示的报警语义（alarm_model）承担。
#include "car_view.h"
#include "awtk.h"
#include "MVVM/viewModel/dashboard_vm.h"
#include "MVVM/model/dashboard_model.h"
#include "MVVM/core/binding.h"
#include "proxy/vehicle_data.h"

typedef struct {
    const char*  name;
    veh_signal_e sig;
} car_door_map_t;

static const car_door_map_t s_doors[] = {
    { "leftDoorAjar",  SIG_DCM_LeftDoorAjar   },   /* left_door_open */
    { "rightDoorAjar", SIG_DCM_RightDoorAjar  },   /* right_door_open */
    { "rearTrunkAjar", SIG_BCM_RearTrunkAjar  },   /* trunk_open */
};
#define CAR_DOOR_NUM (sizeof(s_doors) / sizeof(s_doors[0]))

static widget_t* s_door_widgets[CAR_DOOR_NUM];
static bool_t s_inited = FALSE;

static void car_refresh(const dashboard_model_t* m) {
    for (uint32_t i = 0; i < CAR_DOOR_NUM; i++) {
        if (s_door_widgets[i] != NULL) {
            widget_set_visible(s_door_widgets[i],
                               (m->signals[s_doors[i].sig] == 1 ) && (m->speed > 5), FALSE);
        }
    }
}

static void on_dash_changed(void* ctx, const void* value) {
    dashboard_vm_change_t* ch = (dashboard_vm_change_t*)value;
    (void)ctx;
    if (ch == NULL || ch->value == NULL) return;
    // if (ch->field != DASHBOARD_FIELD_SIGNALS) return;
    car_refresh(dashboard_model_get_data());
}

ret_t car_view_init(widget_t* win) {
    return_value_if_fail(win != NULL, RET_BAD_PARAMS);
    if (s_inited) return RET_OK;
    memset(s_door_widgets, 0x00, sizeof(s_door_widgets));
    for (uint32_t i = 0; i < CAR_DOOR_NUM; i++) {
        s_door_widgets[i] = widget_lookup(win, s_doors[i].name, TRUE);
    }
    car_refresh(dashboard_model_get_data());   
    MVVM_BIND(win, dashboard_vm_emitter(), on_dash_changed);
    s_inited = TRUE;
    return RET_OK;
}

ret_t car_view_deinit(void) {
    memset(s_door_widgets, 0x00, sizeof(s_door_widgets));
    s_inited = FALSE;
    return RET_OK;
}
