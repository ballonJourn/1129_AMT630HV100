// src/MVVM/model/ac_model.h — 空调状态域（usr_param 掉电记忆的轮询镜像）
// 状态源 = usr_param（CAN 0x348 请求的持久化副本，can_tx_set_xxx 写入时由 mw
// 同步落盘）；model 500ms 轮询镜像 + diff emit。UI 不直写 model：点击经 ac_vm
// 只发 CAN 意图，状态实际变化（设置不成功则参数不变、UI 不变色）经轮询反映。
#ifndef AC_MODEL_H
#define AC_MODEL_H

#include "MVVM/core/emitter.h"

BEGIN_C_DECLS

// 风量档位：1..AC_FAN_LEVELS（0=Off 亦为合法状态值，来自参数直读）
#define AC_FAN_LEVELS 3

// 变更字段标识，由 VM 层 diff 后转发给视图。
typedef enum {
    AC_FIELD_MODE = 0,
    AC_FIELD_FAN,        // 风量 0:Off 1..AC_FAN_LEVELS
    AC_FIELD_AIR_CYCLE,  // TRUE=内循环
    AC_FIELD_MAX,
} ac_field_e;

typedef struct {
    uint8_t mode;         /* HCN_PARAM_AC_MODE：0:关 1:制冷 2:制热 3:除霜 4:除雾 5:通风 */
    uint8_t fan_level;    /* HCN_PARAM_BLOWER_LEVEL_STATE：0:Off 1..AC_FAN_LEVELS */
    bool_t  air_internal; /* HCN_PARAM_INTAKE_AIR_STATE==1（内循环） */
} ac_model_t;

ret_t              ac_model_init(void);   /* 幂等；启动 500ms 轮询 */
void               ac_model_deinit(void);
mvvm_emitter_t*    ac_model_get_emitter(void);   /* emit 载荷 = const ac_model_t* 快照指针 */
const ac_model_t*  ac_model_get_data(void);

END_C_DECLS
#endif
