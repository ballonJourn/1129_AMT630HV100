// src/MVVM/dashboard_vm.c
#include "dashboard_vm.h"
#include "awtk.h"
#include <string.h>

static bool_t             g_t_init = FALSE;
static mvvm_emitter_t     g_emitter;
static dashboard_vm_change_t g_pending;

// diff 缓存：上一次见过的 model 状态
static dashboard_model_t  g_last_seen;

static void emit_field(dashboard_field_e field, const void* value) {
    g_pending.field = field;
    g_pending.value = value;
    mvvm_emitter_emit(&g_emitter, &g_pending);
}

static void on_model_changed(void* ctx, const void* value) {
    (void)ctx;
    if (value == NULL) return;
    const dashboard_model_t* cur = (const dashboard_model_t*)value;

    if (cur->speed != g_last_seen.speed) {
        g_last_seen.speed = cur->speed;
        emit_field(DASHBOARD_FIELD_SPEED, &cur->speed);
    }
    if (cur->rpm != g_last_seen.rpm) {
        g_last_seen.rpm = cur->rpm;
        emit_field(DASHBOARD_FIELD_RPM, &cur->rpm);
    }
    if (cur->gear != g_last_seen.gear) {
        g_last_seen.gear = cur->gear;
        emit_field(DASHBOARD_FIELD_GEAR, &cur->gear);
    }
    if (cur->power != g_last_seen.power) {
        g_last_seen.power = cur->power;
        emit_field(DASHBOARD_FIELD_POWER, &cur->power);
    }
    if (cur->battery != g_last_seen.battery) {
        g_last_seen.battery = cur->battery;
        emit_field(DASHBOARD_FIELD_BATTERY, &cur->battery);
    }
    if (cur->range != g_last_seen.range) {
        g_last_seen.range = cur->range;
        emit_field(DASHBOARD_FIELD_RANGE, &cur->range);
    }
    if (memcmp(cur->signals, g_last_seen.signals,
               sizeof(cur->signals)) != 0) {
        memcpy(g_last_seen.signals, cur->signals,
               sizeof(cur->signals));
        emit_field(DASHBOARD_FIELD_SIGNALS, cur->signals);
    }
}

ret_t dashboard_vm_init(void) {
    if (g_t_init) return RET_OK;

    mvvm_emitter_init(&g_emitter, "dashboard.vm");

    memset(&g_last_seen, 0, sizeof(g_last_seen));
    g_last_seen.gear = DASHBOARD_GEAR_INVALID;

    dashboard_model_init();
    mvvm_emitter_on(dashboard_model_get_emitter(),
                    on_model_changed, NULL);

    g_t_init = TRUE;
    return RET_OK;
}

mvvm_emitter_t* dashboard_vm_emitter(void) {
    return &g_emitter;
}