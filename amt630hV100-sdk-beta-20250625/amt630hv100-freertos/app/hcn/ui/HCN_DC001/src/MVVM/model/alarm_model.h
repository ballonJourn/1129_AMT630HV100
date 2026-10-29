// src/MVVM/model/alarm_model.h — 报警优先级队列模型
// 规则来源：xlsx 第35行注释 + 行9 注（紧急压制普通消息）。设计文档第 8 节。
#ifndef ALARM_MODEL_H
#define ALARM_MODEL_H

#include "MVVM/core/emitter.h"
#include "proxy/vehicle_data.h"
#include "MVVM/model/dashboard_model.h"

BEGIN_C_DECLS

typedef enum {
    ALA_MESSAGE = 0,    /*消息提示：默认 3s 自动收起（duration_ms 可覆盖） */
    ALA_OPERATION,      /*操作提示：30s 或长显（duration_ms=0 = 长显直到解除） */
    ALA_EMERGENCY,      /*紧急报警：长显，显示期间压制普通消息 */
} alarm_kind_e;

/* 报警描述：静态常量表 */
typedef struct {
    veh_signal_e sig;        
    uint8_t      priority;     /* 小=高；无等级者指派值见设计文档 8.1 */
    alarm_kind_e kind;
    uint32_t     duration_ms;  /* MESSAGE=3000 / OPERATION=30000 或 0(长显) / EMERGENCY=0 */
    bool_t       (*active_fn)(const dashboard_model_t* m);  
    const char*  tr_key;      
} alarm_desc_t;

ret_t alarm_model_init(void);     /* 必须在 dashboard_vm_init() 之后（依赖 model emitter） */
void  alarm_model_deinit(void);
mvvm_emitter_t* alarm_model_get_emitter(void);   /* emit 载荷类型：const alarm_desc_t*（显示中的报警描述，NULL=无报警显示） */
const alarm_desc_t* alarm_model_get_display(void);   /* NULL = 无报警显示 */

/* 展示计时暂停（alarm_view 调用）：弹窗不在 home 前台展示期间冻结 duration
 * 倒计时（MESSAGE/OPERATION 的 remain_ms），回 home 实际展示后才继续走表。
 * 激活/解除/仲裁不受影响，仅冻结计时。 */
void alarm_model_set_paused(bool_t paused);

END_C_DECLS
#endif
