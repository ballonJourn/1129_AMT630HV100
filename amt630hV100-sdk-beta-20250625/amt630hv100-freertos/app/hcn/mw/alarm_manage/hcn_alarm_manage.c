/**
*
* @file hcn_alarm_manage.c
*
* @brief 报警/消息提示规则引擎实现 —— 依据《S10-HMI报警提示及消息处理规则-改(2)》
*
*        设计要点:
*        - 表驱动: g_alarm_rules[] 描述 32 条 S10 事件(转向灯拆 L/R 共 33 条) →
*          {灯, 音, 窗, 等级, 模式}, 子结构按值持有, 表项自包含.
*        - 拉取式: eval_cond 直接 vehicle_get_data(), 每 100ms poll 全表评估, 边沿检测
*          进/出条件; 无需 vehicle_param 钩子, 与 can_module/vehicle_param 完全解耦.
*        - 仲裁(单通道: 蜂鸣 & 弹窗): 按优先级桶 + S10 level 取最高优先级者播放/显示,
*          实现规则1(高打断低, 高结束后低重新计时) / 规则3(操作提示同) / 规则4(完成
*          周期后移出, 自身状态再变化才重入). 指示灯为多通道, 不仲裁, 各自独立 ON/OFF.
*        - 音域拆分(2026-11-17, 客户分类: S10 编号 1-14=报警音 / 15-32=车辆提示音):
*          蜂鸣仲裁拆两域各自选顶 —— 报警音域走抢占通道(静音媒体/提示音), 车辆
*          提示音域由适配层按主源路由混音/回退通道; 报警音活跃时提示音静音即停止,
*          解除后重发当前顶(矩阵"报警×提示音"行). 通话压制两域同冻(混音器一期
*          不混 8k 通话流).
*        - 解耦: 发声/弹窗/点灯经 sink 回调下发; sink 未注册时静默丢弃.
*        - 蜂鸣音=预制 WAV(随 UI 资源打包), 播放经 sink 适配层(mw_init/hcn_alarm_audio)
*          转 audio_manage 提示音接口. 固定次数音的"完成"靠 max_ms 计时(按 S10 on/off×
*          周期估算); 待 WAV 资源落定后 max_ms 应对齐实际 WAV 时长.
*        - 交替音(tone.alt_wav_id 有效): 每次条件 rise 翻转 tone_alt 计数, sink 下发时
*          按计数选用 wav_id / alt_wav_id(转向灯 click/clack 交替).
*
*        S10 信号 → vehicle_param 映射: 32 条信号全部已有对应 VEH_* 枚举, 且
*        can_rx.c 已提取落 vehicle_set_data. 唯一例外: Rule 13 制动液位为硬线 PIN,
*        需 hal GPIO + 新增 VEH_BRAKE_FLUID_LOW(见 TODO).
*
*        自检门控: alarm_manage_poll 在 get_check_self_state() >= CHECK_SELF_STATE_START
*        后才开始评估/蜂鸣/弹窗(自检期不报警, 完成后首拍不产生虚假 rise).
*
*        已知缺口(不阻塞, 见 TODO): 超时无 CAN 信号"灯亮"型规则(R2/R6/R9)需 stale
*        标志, 当前 vehicle_get_data 不暴露 valid; 暂按超时→0→清除 处理(普通规则正确).
*
* @date 2026/09/15
*
*/

#include <string.h>
#include "config/hcn_config.h"
#ifdef HCN_ALARM_MANAGE_ENABLE

#include "alarm_manage/hcn_alarm_manage.h"
#include "log/hcn_log.h"
#include "vehicle_param/vehicle_param.h"
#include "dashboard_state/hcn_dev_state.h"

#define ALARM_POLL_MS   100u   /* common_io_thread 周期(ms) */

/*===========================================================================*/
/*  WAV 资源 ID 已上移至 hcn_alarm_manage.h(供 sink 适配层映射表引用) */
/*  频率/ON-OFF/周期数已固化在 WAV 内, 此处仅注释说明                         */
/*===========================================================================*/

/* 固定次数音的预计总时长(ms); 按 S10 on+off × 周期数估算.
 * 待 WAV 资源落定后对齐实际时长; 超时即视为播放完成(规则4: 移出警示队列). */
#define DUR_600_1    1000u    /* 500+500 ×1 */
#define DUR_600_3    3000u    /* 500+500 ×3 */
#define DUR_600_6    6000u    /* 500+500 ×6 */
#define DUR_744_6    6000u    /* 500+500 ×6 */
#define DUR_195_6    4800u    /* 400+400 ×6 */
#define DUR_TURN      400u    /* 转向 click/clack 单次上限: BCM 实际 400ms 亮/
                                  * 400ms 灭 50% 占空(2026-11-23 客户确认), 500ms
                                  * WAV 截到 400ms 对齐占空; 正常闪烁时信号 fall
                                  * 更早停音, 到时仅覆盖信号卡 1 的异常态 */

/* 文案 ID(占位, 待与 UI 字符串资源对齐) */
#define MSG_CHARGE_LOW        1001u
#define MSG_SYS_FAULT_URGENT  1002u
#define MSG_SYS_FAULT         1003u
#define MSG_BATT_LOW          1004u
#define MSG_SUN_SENSOR        1005u
#define MSG_BRAKE_FLUID       1006u
#define MSG_EPS_FAULT         1007u
#define MSG_CLOSE_LEFT_DOOR   1008u
#define MSG_CLOSE_RIGHT_DOOR  1009u
#define MSG_CLOSE_TRUNK       1010u
#define MSG_KEY_LOW_BATT      1011u
#define MSG_KEY_TO_STORAGE    1012u
#define MSG_NO_KEY_BRAKE      1013u
#define MSG_KEY_IN_CAR        1014u
#define MSG_LOCK_REMINDER     1015u
#define MSG_KEY_NOT_IN_CAR    1016u
#define MSG_LONG_PRESS_PARK   1017u
#define MSG_DRIVING_PARK      1018u

/* 车速门控(>5km/h, ALARM_CMP_GT); 单位已确认 km/h: 0x108 res 0.02443 四舍五入取整 */
#define SPEED_GATE_SIG    VEH_SPEED_CURRENT
#define SPEED_GATE_VAL    5

/*===========================================================================*/
/*  S10 规则表(33 条: R16 转向灯拆 L/R)                                       */
/*===========================================================================*/
static const alarm_rule_t g_alarm_rules[] = {
    /* R1 Ready 状态 */
    { .id=1, .mode_mask=ALARM_MODE_2_4,
      .cond={ .sig=VEH_LIGHT_READY, .cmp=ALARM_CMP_EQ, .trigger_val=1 },
      .lamp={ .lamp_id=VEH_LIGHT_READY, .action=ALARM_LAMP_ON },
      .tone={ .wav_id=0 }, .level=0, .prompt={ .type=ALARM_PROMPT_NONE } },

    /* R2 蓄电池故障 (TODO: 超时灯亮 需 stale 标志) */
    { .id=2, .mode_mask=ALARM_MODE_2_4,
      .cond={ .sig=VEH_BATT_12V_LOW, .cmp=ALARM_CMP_EQ, .trigger_val=1 },
      .lamp={ .lamp_id=VEH_BATT_12V_LOW, .action=ALARM_LAMP_ON },
      .tone={ .wav_id=0 }, .level=0,
      .prompt={ .type=ALARM_PROMPT_MSG, .msg_id=MSG_BATT_LOW, .duration_s=3 } },

    /* R3 充电连接 */
    { .id=3, .mode_mask=ALARM_MODE_2_4,
      .cond={ .sig=VEH_CC_CONNECT_STATUS, .cmp=ALARM_CMP_EQ, .trigger_val=1 },
      .lamp={ .lamp_id=VEH_CC_CONNECT_STATUS, .action=ALARM_LAMP_ON },
      .tone={ .wav_id=0 }, .level=0, .prompt={ .type=ALARM_PROMPT_NONE } },

    /* R4 充电提醒 (SOC==20% 触发(2026-10-23 需求:精确等于 20 才报,
     * 非 <=20); SOC 离开 20(19/21)条件即假,报警自动清除; 无效标记
     * VEH_SOC_INVALID 与合法 0 均不触发, 屏蔽开机/0x31C 断链误报;
     * 注意: 若 SOC 上报步距 >1(如 21 直跳 19)会跳过 20 漏报;
     * TODO: 拆 20 黄 / <=10 红+闪 两档) */
    { .id=4, .mode_mask=ALARM_MODE_2_4,
      .cond={ .sig=VEH_TRAM_REMAIN_BATTARY, .cmp=ALARM_CMP_EQ,
              .trigger_val=20 },
      .lamp={ .lamp_id=VEH_TRAM_REMAIN_BATTARY, .action=ALARM_LAMP_FLASH,
              .on_ms=500, .off_ms=500, .color=ALARM_COLOR_RED },
      .tone={ .wav_id=ALARM_WAV_600_1, .loops=1, .max_ms=DUR_600_1 }, .level=5,
      .prompt={ .type=ALARM_PROMPT_MSG, .msg_id=MSG_CHARGE_LOW, .duration_s=3 } },

    /* R5 高压系统断开 */
    { .id=5, .mode_mask=ALARM_MODE_2_4,
      .cond={ .sig=VEH_HV_CIRCUIT_OPEN_WARN, .cmp=ALARM_CMP_EQ, .trigger_val=1 },
      .lamp={ .lamp_id=VEH_HV_CIRCUIT_OPEN_WARN, .action=ALARM_LAMP_ON },
      .tone={ .wav_id=0 }, .level=0, .prompt={ .type=ALARM_PROMPT_NONE } },

    /* R6 电机过热 (TODO: 超时灯亮 需 stale 标志) */
    { .id=6, .mode_mask=ALARM_MODE_2_4,
      .cond={ .sig=VEH_MCU_HIGH_TEMP, .cmp=ALARM_CMP_EQ, .trigger_val=1 },
      .lamp={ .lamp_id=VEH_MCU_HIGH_TEMP, .action=ALARM_LAMP_ON },
      .tone={ .wav_id=0 }, .level=0, .prompt={ .type=ALARM_PROMPT_NONE } },

    /* R7 系统故障 (rank1: 2.25Hz 长鸣+紧急报警)。S10 蜂鸣等级 1/2/3 分别
     *  对应 FailureRank 1/2/3(等级值越小优先级越高), rank1/2 必须分档——
     *  否则 rank=2 时压不住 level>=2 的低重要度蜂鸣(如车门 8/转向 13)。
     *  spec: rank=1/2 期间其他消息蜂鸣不再响应, 仅播系统故障 */
    { .id=7, .mode_mask=ALARM_MODE_2_4,
      .cond={ .sig=VEH_MCU_FAILURE_RANK, .cmp=ALARM_CMP_EQ, .trigger_val=1 },
      .lamp={ .lamp_id=VEH_LIGHT_ENGINE_FAULT, .action=ALARM_LAMP_ON },
      .tone={ .wav_id=ALARM_WAV_LONG, .loops=0, .max_ms=0 }, .level=1,
      .prompt={ .type=ALARM_PROMPT_URGENT, .msg_id=MSG_SYS_FAULT_URGENT, .duration_s=0 } },

    /* R7 系统故障 (rank2: 音/窗/提示同 rank1, 蜂鸣等级 2) */
    { .id=7, .mode_mask=ALARM_MODE_2_4,
      .cond={ .sig=VEH_MCU_FAILURE_RANK, .cmp=ALARM_CMP_EQ, .trigger_val=2 },
      .lamp={ .lamp_id=VEH_LIGHT_ENGINE_FAULT, .action=ALARM_LAMP_ON },
      .tone={ .wav_id=ALARM_WAV_LONG, .loops=0, .max_ms=0 }, .level=2,
      .prompt={ .type=ALARM_PROMPT_URGENT, .msg_id=MSG_SYS_FAULT_URGENT, .duration_s=0 } },

    /* R7 系统故障 (rank3: 744Hz 500on/500off x6 周期 + 消息;
     *  2026-10-26 拆分实现, 原 TODO; 原 R8 RANGE2..4 误覆盖 rank3 致 600Hz 误响) */
    { .id=7, .mode_mask=ALARM_MODE_2_4,
      .cond={ .sig=VEH_MCU_FAILURE_RANK, .cmp=ALARM_CMP_EQ, .trigger_val=3 },
      .lamp={ .lamp_id=VEH_LIGHT_ENGINE_FAULT, .action=ALARM_LAMP_ON },
      .tone={ .wav_id=ALARM_WAV_744_6, .loops=6, .max_ms=DUR_744_6 }, .level=3,
      .prompt={ .type=ALARM_PROMPT_MSG, .msg_id=MSG_SYS_FAULT, .duration_s=3 } },

    /* R8 降功率运行 (rank2/3/4 仅灯亮; S10 蜂鸣仅 rank=4, 已拆分) */
    { .id=8, .mode_mask=ALARM_MODE_2_4,
      .cond={ .sig=VEH_MCU_FAILURE_RANK, .cmp=ALARM_CMP_RANGE,
              .trigger_val=2, .cancel_val=4 },
      .lamp={ .lamp_id=VEH_LIGHT_ENGINE_FAULT, .action=ALARM_LAMP_ON },
      .tone={ .wav_id=0 }, .level=0, .prompt={ .type=ALARM_PROMPT_NONE } },

    /* R8 降功率运行 (rank4: 600Hz x1 周期; S10 蜂鸣等级栏空白,
     *  按 R4 同款 600Hz 提醒音暂记 5, 待产品确认) */
    { .id=8, .mode_mask=ALARM_MODE_2_4,
      .cond={ .sig=VEH_MCU_FAILURE_RANK, .cmp=ALARM_CMP_EQ, .trigger_val=4 },
      .tone={ .wav_id=ALARM_WAV_600_1, .loops=1, .max_ms=DUR_600_1 }, .level=5,
      .prompt={ .type=ALARM_PROMPT_NONE } },

    /* R9 EPB 系统故障 (WarningLampState 0/1/2; TODO: state2=闪, 超时灯亮 需 stale) */
    { .id=9, .mode_mask=ALARM_MODE_2_4,
      .cond={ .sig=VEH_EPB_WARNING_LAMP, .cmp=ALARM_CMP_GE, .trigger_val=1 },
      .lamp={ .lamp_id=VEH_EPB_WARNING_LAMP, .action=ALARM_LAMP_ON },
      .tone={ .wav_id=0 }, .level=0, .prompt={ .type=ALARM_PROMPT_NONE } },

    /* R10 EPS 系统故障 (1黄2红; TODO: 按 state 分色) */
    { .id=10, .mode_mask=ALARM_MODE_2_4,
      .cond={ .sig=VEH_EPS_FAULT, .cmp=ALARM_CMP_GE, .trigger_val=1 },
      .lamp={ .lamp_id=VEH_EPS_FAULT, .action=ALARM_LAMP_ON, .color=ALARM_COLOR_DEF },
      .tone={ .wav_id=0 }, .level=0,
      .prompt={ .type=ALARM_PROMPT_MSG, .msg_id=MSG_EPS_FAULT, .duration_s=3 } },

    /* R11 电源继电器故障 (2.25Hz 长鸣至解除) */
    { .id=11, .mode_mask=ALARM_MODE_2_4,
      .cond={ .sig=VEH_RELAY_WARNING, .cmp=ALARM_CMP_EQ, .trigger_val=1 },
      .lamp={ .lamp_id=0, .action=ALARM_LAMP_NONE },
      .tone={ .wav_id=ALARM_WAV_LONG, .loops=0, .max_ms=0 }, .level=4,
      .prompt={ .type=ALARM_PROMPT_NONE } },

    /* R12 阳光传感器故障 (SunSensorStatus==3) */
    { .id=12, .mode_mask=ALARM_MODE_4,
      .cond={ .sig=VEH_SUN_SENSOR, .cmp=ALARM_CMP_EQ, .trigger_val=3 },
      .lamp={ .lamp_id=0, .action=ALARM_LAMP_NONE },
      .tone={ .wav_id=0 }, .level=0,
      .prompt={ .type=ALARM_PROMPT_MSG, .msg_id=MSG_SUN_SENSOR, .duration_s=3 } },

    /* R13 制动液位低 (硬线 PIN; TODO: 加 hal GPIO + 新增 VEH_BRAKE_FLUID_LOW) */
    { .id=13, .mode_mask=ALARM_MODE_4,
      .cond={ .sig=0, .cmp=ALARM_CMP_EQ, .trigger_val=1 },
      .lamp={ .lamp_id=VEH_LIGHT_BRAKE, .action=ALARM_LAMP_ON },
      .tone={ .wav_id=0 }, .level=0,
      .prompt={ .type=ALARM_PROMPT_MSG, .msg_id=MSG_BRAKE_FLUID, .duration_s=3 } },

    /* R14 充电 (CurrentChargeState 1充电中/2完成; TODO: 充电动画/SOC分色) */
    { .id=14, .mode_mask=ALARM_MODE_2_4,
      .cond={ .sig=VEH_CHARGE_STATE, .cmp=ALARM_CMP_EQ, .trigger_val=1 },
      .lamp={ .lamp_id=VEH_CHARGE_STATE, .action=ALARM_LAMP_ON },
      .tone={ .wav_id=0 }, .level=0, .prompt={ .type=ALARM_PROMPT_NONE } },

    /* R15 安全带未系 (车速>5km/h 才鸣, 30s 上限; R 档中断蜂鸣,
     *  R->D 后按 belt+车速重新评估决定是否重播 30s 循环: R 档期 cond 假=fall
     *  (重置 played_done), 回 D 后 rise=重新入队, 由门控 fall/rise 天然实现) */
    { .id=15, .mode_mask=ALARM_MODE_2_4,
      .cond={ .sig=VEH_SEATBELT, .cmp=ALARM_CMP_EQ, .trigger_val=1,
              .gate_sig=SPEED_GATE_SIG, .gate_cmp=ALARM_CMP_GT, .gate_val=SPEED_GATE_VAL,
              .gate2_sig=VEH_GEAR_POSITION, .gate2_cmp=ALARM_CMP_NE, .gate2_val=0x01 },
      .lamp={ .lamp_id=VEH_SEATBELT, .action=ALARM_LAMP_FLASH, .on_ms=500, .off_ms=500 },
      .tone={ .wav_id=ALARM_WAV_SEATBELT, .loops=0, .max_ms=30000 }, .level=6,
      .prompt={ .type=ALARM_PROMPT_NONE } },

    /* R16a 转向灯-左 (BCM 实际 400ms 亮/400ms 灭 50% 占空, CAN 同步发闪烁态:
     *  每次亮 rise 播一次 click/clack 交替, 单次音长 DUR_TURN=400ms 对齐占空;
     *  灭灯期间自然静音, 信号归 0 停止) */
    { .id=16, .mode_mask=ALARM_MODE_2_4,
      .cond={ .sig=VEH_INDICATOR_TURN_LEFT, .cmp=ALARM_CMP_EQ, .trigger_val=1 },
      .lamp={ .lamp_id=VEH_INDICATOR_TURN_LEFT, .action=ALARM_LAMP_ON },
      .tone={ .wav_id=ALARM_WAV_TURN, .alt_wav_id=ALARM_WAV_TURN_CLACK,
              .loops=1, .max_ms=DUR_TURN }, .level=13,
      .prompt={ .type=ALARM_PROMPT_NONE } },

    /* R16b 转向灯-右 (行为同 R16a; 门控 L!=1: 左右同时为 1(双闪/同亮)时本
     *  规则静音, 依旧只出左转向灯提示音——2026-11-23 客户要求; 右转单独闪
     *  (左为 0)时门控通过, 行为不变。灯不受门控影响: UI 图标直接跟随 CAN
     *  信号电平闪烁, 不经本引擎) */
    { .id=16, .mode_mask=ALARM_MODE_2_4,
      .cond={ .sig=VEH_INDICATOR_TURN_RIGHT, .cmp=ALARM_CMP_EQ, .trigger_val=1,
              .gate_sig=VEH_INDICATOR_TURN_LEFT, .gate_cmp=ALARM_CMP_NE,
              .gate_val=1 },
      .lamp={ .lamp_id=VEH_INDICATOR_TURN_RIGHT, .action=ALARM_LAMP_ON },
      .tone={ .wav_id=ALARM_WAV_TURN, .alt_wav_id=ALARM_WAV_TURN_CLACK,
              .loops=1, .max_ms=DUR_TURN }, .level=13,
      .prompt={ .type=ALARM_PROMPT_NONE } },

    /* R17 位置灯 */
    { .id=17, .mode_mask=ALARM_MODE_2_4,
      .cond={ .sig=VEH_LIGHT_LOCATION, .cmp=ALARM_CMP_EQ, .trigger_val=1 },
      .lamp={ .lamp_id=VEH_LIGHT_LOCATION, .action=ALARM_LAMP_ON },
      .tone={ .wav_id=0 }, .level=0, .prompt={ .type=ALARM_PROMPT_NONE } },

    /* R18 远光灯 */
    { .id=18, .mode_mask=ALARM_MODE_2_4,
      .cond={ .sig=VEH_LIGHT_HIGH_BEAM, .cmp=ALARM_CMP_EQ, .trigger_val=1 },
      .lamp={ .lamp_id=VEH_LIGHT_HIGH_BEAM, .action=ALARM_LAMP_ON },
      .tone={ .wav_id=0 }, .level=0, .prompt={ .type=ALARM_PROMPT_NONE } },

    /* R19 驻车制动 (ParkLampState; TODO: 增加闪烁) */
    { .id=19, .mode_mask=ALARM_MODE_2_4,
      .cond={ .sig=VEH_EPB_PARK_LAMP, .cmp=ALARM_CMP_EQ, .trigger_val=1 },
      .lamp={ .lamp_id=VEH_EPB_PARK_LAMP, .action=ALARM_LAMP_ON },
      .tone={ .wav_id=0 }, .level=0, .prompt={ .type=ALARM_PROMPT_NONE } },

    /* R20/21/22 车门开启: S10 蜂鸣等级 8.1/8.2/8.3 -> 同记 8(level 为整数;
     * 同级仲裁按 id 递增 20<21<22, 恰好等价 8.1>8.2>8.3 的优先序)。
     * R20 车门-左 (车速>5km/h 鸣+提示; 持续至门关/车速<=5) */
    { .id=20, .mode_mask=ALARM_MODE_2_4,
      .cond={ .sig=VEH_LEFT_DOOR_AJAR, .cmp=ALARM_CMP_EQ, .trigger_val=1,
              .gate_sig=SPEED_GATE_SIG, .gate_cmp=ALARM_CMP_GT, .gate_val=SPEED_GATE_VAL },
      .lamp={ .lamp_id=VEH_LEFT_DOOR_AJAR, .action=ALARM_LAMP_ON },
      .tone={ .wav_id=ALARM_WAV_600_1, .loops=0, .max_ms=0 }, .level=8,
      .prompt={ .type=ALARM_PROMPT_OP, .msg_id=MSG_CLOSE_LEFT_DOOR, .duration_s=30 } },

    /* R21 车门-右 */
    { .id=21, .mode_mask=ALARM_MODE_2_4,
      .cond={ .sig=VEH_RIGHT_DOOR_AJAR, .cmp=ALARM_CMP_EQ, .trigger_val=1,
              .gate_sig=SPEED_GATE_SIG, .gate_cmp=ALARM_CMP_GT, .gate_val=SPEED_GATE_VAL },
      .lamp={ .lamp_id=VEH_RIGHT_DOOR_AJAR, .action=ALARM_LAMP_ON },
      .tone={ .wav_id=ALARM_WAV_600_1, .loops=0, .max_ms=0 }, .level=8,
      .prompt={ .type=ALARM_PROMPT_OP, .msg_id=MSG_CLOSE_RIGHT_DOOR, .duration_s=30 } },

    /* R22 后背门 */
    { .id=22, .mode_mask=ALARM_MODE_2_4,
      .cond={ .sig=VEH_REAR_TRUNK_AJAR, .cmp=ALARM_CMP_EQ, .trigger_val=1,
              .gate_sig=SPEED_GATE_SIG, .gate_cmp=ALARM_CMP_GT, .gate_val=SPEED_GATE_VAL },
      .lamp={ .lamp_id=VEH_REAR_TRUNK_AJAR, .action=ALARM_LAMP_ON },
      .tone={ .wav_id=ALARM_WAV_600_1, .loops=0, .max_ms=0 }, .level=8,
      .prompt={ .type=ALARM_PROMPT_OP, .msg_id=MSG_CLOSE_TRUNK, .duration_s=30 } },

    /* R23 钥匙低电量 */
    { .id=23, .mode_mask=ALARM_MODE_4,
      .cond={ .sig=VEH_RKE_LOW_BATT_WARN, .cmp=ALARM_CMP_EQ, .trigger_val=1 },
      .lamp={ .lamp_id=0, .action=ALARM_LAMP_NONE },
      .tone={ .wav_id=0 }, .level=0,
      .prompt={ .type=ALARM_PROMPT_OP, .msg_id=MSG_KEY_LOW_BATT, .duration_s=3 } },

    /* R24 启用 IMMO 备用通讯 (长显至解除) */
    { .id=24, .mode_mask=ALARM_MODE_4,
      .cond={ .sig=VEH_UID_CLOSER_TO_STORAGE, .cmp=ALARM_CMP_EQ, .trigger_val=1 },
      .lamp={ .lamp_id=0, .action=ALARM_LAMP_NONE },
      .tone={ .wav_id=0 }, .level=16,
      .prompt={ .type=ALARM_PROMPT_OP, .msg_id=MSG_KEY_TO_STORAGE, .duration_s=0 } },

    /* R25 踦制动未找到钥匙 (长显至解除) */
    { .id=25, .mode_mask=ALARM_MODE_4,
      .cond={ .sig=VEH_BRAKE_NO_KEY, .cmp=ALARM_CMP_EQ, .trigger_val=1 },
      .lamp={ .lamp_id=0, .action=ALARM_LAMP_NONE },
      .tone={ .wav_id=0 }, .level=17,
      .prompt={ .type=ALARM_PROMPT_MSG, .msg_id=MSG_NO_KEY_BRAKE, .duration_s=0 } },

    /* R26 锁车时车内有钥匙 (1.95Hz 6循环) */
    { .id=26, .mode_mask=ALARM_MODE_2_4,
      .cond={ .sig=VEH_KEY_IN_REMINDER, .cmp=ALARM_CMP_EQ, .trigger_val=1 },
      .lamp={ .lamp_id=0, .action=ALARM_LAMP_NONE },
      .tone={ .wav_id=ALARM_WAV_195_6, .loops=6, .max_ms=DUR_195_6 }, .level=14,
      .prompt={ .type=ALARM_PROMPT_OP, .msg_id=MSG_KEY_IN_CAR, .duration_s=0 } },

    /* R27 及时落锁提示 (长显至解除) */
    { .id=27, .mode_mask=ALARM_MODE_2_4,
      .cond={ .sig=VEH_DOOR_OPEN_LOCK, .cmp=ALARM_CMP_EQ, .trigger_val=1 },
      .lamp={ .lamp_id=0, .action=ALARM_LAMP_NONE },
      .tone={ .wav_id=0 }, .level=0,
      .prompt={ .type=ALARM_PROMPT_OP, .msg_id=MSG_LOCK_REMINDER, .duration_s=0 } },

    /* R28 钥匙已不在车内 (600Hz 6循环; TODO: S28 蜂鸣引用 keyInReminder 信号, 待澄清) */
    { .id=28, .mode_mask=ALARM_MODE_2_4,
      .cond={ .sig=VEH_DOOR_CLOSED_NO_KEY, .cmp=ALARM_CMP_EQ, .trigger_val=1 },
      .lamp={ .lamp_id=0, .action=ALARM_LAMP_NONE },
      .tone={ .wav_id=ALARM_WAV_600_6, .loops=6, .max_ms=DUR_600_6 }, .level=15,
      .prompt={ .type=ALARM_PROMPT_OP, .msg_id=MSG_KEY_NOT_IN_CAR, .duration_s=30 } },

    /* R29 档位误操作 (600Hz 3循环) */
    { .id=29, .mode_mask=ALARM_MODE_2_4,
      .cond={ .sig=VEH_SHIFT_GEAR_WARNING, .cmp=ALARM_CMP_EQ, .trigger_val=1 },
      .lamp={ .lamp_id=0, .action=ALARM_LAMP_NONE },
      .tone={ .wav_id=ALARM_WAV_600_3, .loops=3, .max_ms=DUR_600_3 }, .level=11,
      .prompt={ .type=ALARM_PROMPT_NONE } },

    /* R30 P 档误操作 */
    { .id=30, .mode_mask=ALARM_MODE_2_4,
      .cond={ .sig=VEH_EPB_SHIFT_GEAR_WARN, .cmp=ALARM_CMP_EQ, .trigger_val=1 },
      .lamp={ .lamp_id=0, .action=ALARM_LAMP_NONE },
      .tone={ .wav_id=ALARM_WAV_600_3, .loops=3, .max_ms=DUR_600_3 }, .level=12,
      .prompt={ .type=ALARM_PROMPT_NONE } },

    /* R31 驻车请长按 P 档 (长显至解除) */
    { .id=31, .mode_mask=ALARM_MODE_2_4,
      .cond={ .sig=VEH_EPB_LONG_PRESS_PARK, .cmp=ALARM_CMP_EQ, .trigger_val=1 },
      .lamp={ .lamp_id=0, .action=ALARM_LAMP_NONE },
      .tone={ .wav_id=ALARM_WAV_600_3, .loops=3, .max_ms=DUR_600_3 }, .level=10,
      .prompt={ .type=ALARM_PROMPT_OP, .msg_id=MSG_LONG_PRESS_PARK, .duration_s=0 } },

    /* R32 驻车制动已启动 (30s) */
    { .id=32, .mode_mask=ALARM_MODE_2_4,
      .cond={ .sig=VEH_EPB_DRIVING_PARK, .cmp=ALARM_CMP_EQ, .trigger_val=1 },
      .lamp={ .lamp_id=0, .action=ALARM_LAMP_NONE },
      .tone={ .wav_id=ALARM_WAV_600_3, .loops=3, .max_ms=DUR_600_3 }, .level=9,
      .prompt={ .type=ALARM_PROMPT_OP, .msg_id=MSG_DRIVING_PARK, .duration_s=30 } },
};
#define ALARM_RULE_COUNT  (sizeof(g_alarm_rules) / sizeof(g_alarm_rules[0]))
#define ALARM_TOP_NONE    0xFFu

/*===========================================================================*/
/*  运行时状态                                                                */
/*===========================================================================*/

static alarm_sinks_t s_sinks;
static uint8_t s_work_mode = 0;        /* 0 = 未设置(按全模式处理, 见 mode_allows) */
static bool s_inited = false;
static uint8_t s_top_tone = ALARM_TOP_NONE;    /* 报警音域当前蜂鸣规则索引(编号 1-14) */
static uint8_t s_top_ptone = ALARM_TOP_NONE;   /* 车辆提示音域当前蜂鸣规则索引(编号 15-32) */
static uint8_t s_top_prompt = ALARM_TOP_NONE;  /* 当前显示的弹窗规则索引 */

typedef struct {
    bool     cond_now;       /* 本拍条件评估结果 */
    bool     prev_cond;      /* 上拍条件评估结果(边沿检测) */
    bool     played_done;    /* 蜂鸣周期已完成(规则4: 移出, 自身再变化才重入) */
    bool     prompt_done;    /* 弹窗已显示并到时收起(本进次不再重显, 退出后重置) */
    uint32_t tone_elapsed;   /* 蜂鸣累计计时(ms) */
    uint32_t prompt_elapsed; /* 弹窗累计计时(ms) */
    uint8_t  tone_alt;       /* 交替音计数(tone.alt_wav_id 有效时): 每次 rise 翻转,
                              * 1 = 播 wav_id, 0 = 播 alt_wav_id */
} alarm_rule_state_t;

static alarm_rule_state_t s_state[ALARM_RULE_COUNT];

/* 蜂鸣压制态(上拍 tone_deferred 查询结果): 压制期冻结蜂鸣仲裁,
 * 解除后的第一拍重发当前顶(见 alarm_manage_poll 第 2 段) */
static bool s_tone_deferred;

/*===========================================================================*/
/*  内部函数                                                                  */
/*===========================================================================*/

/* S10 level → 优先级桶(等级数值越小越优先) */
static alarm_prio_e level_to_prio(uint8_t level)
{
    if (level == 0)            return ALARM_PRIO_LOW;     /* 无声规则不参与蜂鸣仲裁 */
    if (level <= 2)            return ALARM_PRIO_URGENT;   /* 紧急故障(FailureRank 1/2) */
    if (level <= 9)            return ALARM_PRIO_HIGH;
    if (level <= 15)           return ALARM_PRIO_MID;
    return ALARM_PRIO_LOW;
}

/* 比较运算 */
static bool cmp_eval(int32_t v, alarm_cmp_e cmp, int32_t a, int32_t b)
{
    switch (cmp) {
        case ALARM_CMP_EQ:     return v == a;
        case ALARM_CMP_NE:     return v != a;
        case ALARM_CMP_GE:     return v >= a;
        case ALARM_CMP_GT:     return v > a;
        case ALARM_CMP_LE:     return v <= a;
        case ALARM_CMP_RANGE:  return (v >= a) && (v <= b);
        case ALARM_CMP_BIT:    return (v & a) != 0;
        default:               return false;
    }
}

/* 评估单条条件是否满足(含门控).
 * TODO(超时灯亮型规则): 当前 vehicle_get_data 不暴露 valid/stale 标志,
 *   can_rx 对 invalid 信号写 0 → 超时→0→条件假→报警清除(普通规则正确).
 *   R2/R6/R9 等"超时灯亮"规则需补 stale 标志(见模块 TODO). */
static bool eval_cond(const alarm_cond_t *c)
{
    if (c->sig == 0) return false;   /* 占位(硬线 R13 待 hal GPIO 接入) */
    int32_t v = vehicle_get_data(c->sig);
    bool hit = cmp_eval(v, c->cmp, c->trigger_val, c->cancel_val);
    if (hit && c->gate_sig != 0) {
        int32_t g = vehicle_get_data(c->gate_sig);
        hit = cmp_eval(g, c->gate_cmp, c->gate_val, 0);
    }
    if (hit && c->gate2_sig != 0) {
        int32_t g2 = vehicle_get_data(c->gate2_sig);
        hit = cmp_eval(g2, c->gate2_cmp, c->gate2_val, 0);
    }
    return hit;
}

/* 工作模式门控: 0=未设置(全模式, 便于联调; 待 set_work_mode 接入后严格门控) */
static bool mode_allows(uint8_t mode_mask)
{
    if (mode_mask == 0)    return true;
    if (s_work_mode == 0)  return true;
    return (mode_mask & (1u << s_work_mode)) != 0;
}

static bool rule_applies(const alarm_rule_t *r)
{
    return mode_allows(r->mode_mask) && eval_cond(&r->cond);
}

/* 蜂鸣/弹窗选顶的域过滤: -1=全表(弹窗用, 不拆域) 0=报警音域(编号 1-14)
 * 1=车辆提示音域(编号 15-32) —— 两蜂鸣域各自独立仲裁, 报警音域恒压提示音域 */
#define PICK_DOM_ALL    (-1)
#define PICK_DOM_ALARM  0
#define PICK_DOM_PROMPT 1

/* 在 cond_now && !played_done 的规则中选最高优先级(蜂鸣或弹窗通道) */
static uint8_t pick_top(bool want_tone, int dom)
{
    uint8_t best = ALARM_TOP_NONE;
    alarm_prio_e best_prio = ALARM_PRIO_LOW;
    uint8_t best_level = 0xFF;

    for (uint8_t i = 0; i < (uint8_t)ALARM_RULE_COUNT; i++) {
        const alarm_rule_t *r = &g_alarm_rules[i];
        if (!s_state[i].cond_now || s_state[i].played_done)
            continue;
        /* 域过滤: 客户分类 1-14=报警音 / 15-32=车辆提示音(弹窗不拆域) */
        if (dom == PICK_DOM_ALARM && r->id >= ALARM_ID_PROMPT_BASE)
            continue;
        if (dom == PICK_DOM_PROMPT && r->id < ALARM_ID_PROMPT_BASE)
            continue;
        if (want_tone) {
            if (r->tone.wav_id == 0) continue;
        } else {
            if (r->prompt.type == ALARM_PROMPT_NONE) continue;
        }
        alarm_prio_e p = level_to_prio(r->level);
        if (best == ALARM_TOP_NONE
            || (int)p < (int)best_prio
            || (p == best_prio && r->level < best_level)) {
            best = i; best_prio = p; best_level = r->level;
        }
    }
    return best;
}

static void sink_tone(uint8_t idx, bool start, bool is_prompt)
{
    if (s_sinks.emit_tone == NULL || idx == ALARM_TOP_NONE) return;
    const alarm_rule_t *r = &g_alarm_rules[idx];
    alarm_tone_spec_t spec = r->tone;
    if (start && spec.alt_wav_id != 0) {
        /* 交替音: 按 rise 计数选用本次文件(1=wav_id/0=alt_wav_id) */
        spec.wav_id = s_state[idx].tone_alt ? spec.wav_id : spec.alt_wav_id;
    }
    s_sinks.emit_tone(&spec, level_to_prio(r->level), r->id, start, is_prompt);
}

static void sink_prompt(uint8_t idx, bool show)
{
    if (s_sinks.emit_prompt == NULL || idx == ALARM_TOP_NONE) return;
    const alarm_rule_t *r = &g_alarm_rules[idx];
    s_sinks.emit_prompt(&r->prompt, level_to_prio(r->level), r->id, show);
}

static void sink_lamp(uint8_t idx, alarm_lamp_action_e act)
{
    if (s_sinks.emit_lamp == NULL) return;
    const alarm_rule_t *r = &g_alarm_rules[idx];
    if (r->lamp.lamp_id == 0) return;
    alarm_lamp_t lamp = r->lamp;
    lamp.action = act;
    s_sinks.emit_lamp(&lamp, r->id);
}

/*===========================================================================*/
/*  公共 API                                                                  */
/*===========================================================================*/

int alarm_manage_init(void)
{
    memset(s_state, 0, sizeof(s_state));
    memset(&s_sinks, 0, sizeof(s_sinks));
    s_work_mode = 0;
    s_top_tone = ALARM_TOP_NONE;
    s_top_ptone = ALARM_TOP_NONE;
    s_top_prompt = ALARM_TOP_NONE;
    s_tone_deferred = false;
    s_inited = true;
    hcn_log_info("alarm_manage init: %u rules", (unsigned)ALARM_RULE_COUNT);
    return 0;
}

void alarm_manage_register_sinks(const alarm_sinks_t *sinks)
{
    if (sinks) s_sinks = *sinks;
}

/* 拉取式: 可不调用, poll 自行评估; 保留为可选快速路径 */
void alarm_manage_on_param_change(veh_data_e id, int32_t val)
{
    (void)id; (void)val;
}

void alarm_manage_poll(void)
{
    if (!s_inited) return;

    /* 自检完成后才开始报警处理: 自检期不评估/不蜂鸣/不弹窗,
     * prev_cond 保持 false, 完成后首拍不产生虚假 rise */
    if (get_check_self_state() < CHECK_SELF_STATE_START) {
        return;
    }

    /* ---- 1. 边沿检测 + 指示灯(多通道, 独立 ON/OFF, 不仲裁) ---- */
    for (uint8_t i = 0; i < (uint8_t)ALARM_RULE_COUNT; i++) {
        s_state[i].cond_now = rule_applies(&g_alarm_rules[i]);
        bool rise = s_state[i].cond_now && !s_state[i].prev_cond;
        bool fall = !s_state[i].cond_now && s_state[i].prev_cond;

        if (rise) {
            /* 进入条件: 重置完成标志, 灯 ON; 交替音先翻转计数 */
            s_state[i].played_done = false;
            s_state[i].prompt_done = false;
            s_state[i].tone_elapsed = 0;
            s_state[i].prompt_elapsed = 0;
            if (g_alarm_rules[i].tone.alt_wav_id != 0) {
                s_state[i].tone_alt ^= 1;   /* 首次亮=1(播 wav_id), 二次亮=0(播 alt) */
            }
            sink_lamp(i, ALARM_LAMP_ON);   /* FLASH 时 on/off 由 UI 按 lamp.on/off_ms 执行 */
        } else if (fall) {
            /* 退出条件: 重置完成标志(规则4: 自身再变化才重入), 灯 OFF, 计时清零 */
            s_state[i].played_done = false;
            s_state[i].prompt_done = false;
            s_state[i].tone_elapsed = 0;
            s_state[i].prompt_elapsed = 0;
            sink_lamp(i, ALARM_LAMP_OFF);
            /* 若该规则正播放/显示, 由下方仲裁段因 cond_now=false 自然换顶并 stop */
        }
    }

    /* ---- 2a. 报警音域仲裁(S10 编号 1-14, 单通道抢占: 走 audio_manage
     *     AUDIO_SRC_ALARM 通道, 静音多媒体/提示音 —— 矩阵"报警提示音"行) ----
     * 通话压制(矩阵"电话保持, 通话结束后条件仍在则播"): 压制期顶随条件
     * 照常更新, 但不下发 sink、不推进计时、不置 played_done——否则通话中
     * 蜂鸣被 audio 层拒绝却照常消费(max_ms 到即 played_done), 通话结束后
     * 条件仍在也不再重播。解除后的第一拍重发当前顶(从头计播)。 */
    bool tone_defer = (s_sinks.tone_deferred != NULL && s_sinks.tone_deferred());
    uint8_t top = pick_top(true, PICK_DOM_ALARM);
    if (tone_defer) {
        s_tone_deferred = true;
        if (top != s_top_tone) {
            s_top_tone = top;
            if (top != ALARM_TOP_NONE)
                s_state[top].tone_elapsed = 0;   /* 压制期换顶: 从头计播 */
        }
    } else if (s_tone_deferred) {
        /* 压制刚解除: 重发当前顶(通话前在播/通话中升顶的报警) */
        s_tone_deferred = false;
        if (top != s_top_tone)      /* 解除同拍又换顶: 直接跟新顶 */
            s_top_tone = top;
        if (s_top_tone != ALARM_TOP_NONE) {
            s_state[s_top_tone].tone_elapsed = 0;
            sink_tone(s_top_tone, true, false);
        }
    } else {
        if (top != s_top_tone) {
            /* 顶变更: 停旧(若有), 启新(重新计时, 规则1) */
            sink_tone(s_top_tone, false, false);
            s_top_tone = top;
            if (top != ALARM_TOP_NONE) {
                s_state[top].tone_elapsed = 0;   /* 重新计时 */
                sink_tone(top, true, false);
            }
        }
        if (s_top_tone != ALARM_TOP_NONE) {
            const alarm_rule_t *r = &g_alarm_rules[s_top_tone];
            s_state[s_top_tone].tone_elapsed += ALARM_POLL_MS;
            if (r->tone.max_ms > 0
                && s_state[s_top_tone].tone_elapsed >= r->tone.max_ms) {
                /* 播放完成(规则4): 移出警示队列, 不再播直到自身状态再变化 */
                s_state[s_top_tone].played_done = true;
                sink_tone(s_top_tone, false, false);
                s_top_tone = ALARM_TOP_NONE;   /* 下拍 pick_top 重选(低优先级接力, 重新计时) */
            }
        }
    }

    /* ---- 2b. 车辆提示音域仲裁(S10 编号 15-32, 混音: 矩阵"车辆提示音"行) ----
     * 路由由适配层决定: 主源(媒体/通话)在播 → audio_mixer 混音叠加(不打断
     * 主源; 混音器内置 44100->主源率 Q16 重采样, 8k/16k 单声道通话流可混);
     * 无主源 → 回退抢占通道(preemptible, 媒体起播可抢占)。
     * 压制条件: 仅报警音域在播(矩阵"报警静音提示音, 报警结束后恢复")。
     * 通话期不压制(矩阵"电话×提示音=混音"): 2026-11-18 起混音器支持通话
     * 流重采样, 通话中提示音经混音通道与通话叠加。
     * 压制期静音即停止(停 sink/清顶), 解除后下拍按 pick_top 重发当前顶
     * (重新计时)。
     * 可闻查询: prompt_active 为假 = 已下发但播放链丢失(回退通道被媒体
     * 起播抢占/主源消失混音停喂) → 重发当前顶, 适配层按当前主源重选路由,
     * 实现"提示音活跃 + 目的媒体起播 = 迁入混音通道继续播"(矩阵混音行)。 */
    uint8_t ptop = pick_top(true, PICK_DOM_PROMPT);
    bool ptone_muted = (top != ALARM_TOP_NONE);
    if (ptone_muted) {
        if (s_top_ptone != ALARM_TOP_NONE) {
            sink_tone(s_top_ptone, false, true);   /* 静音即停止 */
            s_top_ptone = ALARM_TOP_NONE;
        }
    } else if (ptop != s_top_ptone) {
        sink_tone(s_top_ptone, false, true);       /* 顶变更: 停旧 */
        s_top_ptone = ptop;
        if (ptop != ALARM_TOP_NONE) {
            s_state[ptop].tone_elapsed = 0;        /* 重新计时(规则1) */
            sink_tone(ptop, true, true);
        }
    } else if (s_top_ptone != ALARM_TOP_NONE) {
        const alarm_rule_t *rp = &g_alarm_rules[s_top_ptone];
        alarm_rule_state_t *st = &s_state[s_top_ptone];
        bool audible = (s_sinks.prompt_active == NULL)
                       || s_sinks.prompt_active(rp->id);
        /* 播放链丢失且尚未临近完成 → 重发(路由迁移/恢复); 临近完成不重发,
         * 防固定次数音在完成边界被 restart 延长 */
        bool near_done = (rp->tone.max_ms > 0)
                         && (st->tone_elapsed + ALARM_POLL_MS >= rp->tone.max_ms);
        if (!audible && !near_done) {
            st->tone_elapsed = 0;
            sink_tone(s_top_ptone, true, true);
        }
        st->tone_elapsed += ALARM_POLL_MS;
        if (rp->tone.max_ms > 0 && st->tone_elapsed >= rp->tone.max_ms) {
            /* 播放完成(规则4): 移出警示队列 */
            st->played_done = true;
            sink_tone(s_top_ptone, false, true);
            s_top_ptone = ALARM_TOP_NONE;
        }
    }

    /* ---- 3. 弹窗仲裁(单通道: 仅最高优先级者显示; 操作提示同蜂鸣等级, 规则3) ---- */
    uint8_t topp = pick_top(false, PICK_DOM_ALL);
    if (topp != s_top_prompt) {
        sink_prompt(s_top_prompt, false);   /* 旧顶被覆盖(规则3: 高覆盖低) */
        s_top_prompt = topp;
        if (topp != ALARM_TOP_NONE && !s_state[topp].prompt_done) {
            s_state[topp].prompt_elapsed = 0;
            sink_prompt(topp, true);
        } else {
            /* 新顶已 prompt_done(本轮到时收起过)或无顶: 不重显 */
        }
    }
    if (s_top_prompt != ALARM_TOP_NONE) {
        const alarm_rule_t *r = &g_alarm_rules[s_top_prompt];
        if (r->prompt.duration_s > 0) {
            s_state[s_top_prompt].prompt_elapsed += ALARM_POLL_MS;
            if (s_state[s_top_prompt].prompt_elapsed
                >= (uint32_t)r->prompt.duration_s * 1000u) {
                /* 到时收起(长显 duration_s==0 不收); 标记本进次不再重显 */
                s_state[s_top_prompt].prompt_done = true;
                sink_prompt(s_top_prompt, false);
                s_top_prompt = ALARM_TOP_NONE;
            }
        }
    }

    /* ---- 4. 更新 prev_cond ---- */
    for (uint8_t i = 0; i < (uint8_t)ALARM_RULE_COUNT; i++) {
        s_state[i].prev_cond = s_state[i].cond_now;
    }
}

/* 期望 S10 工作模式数值(2/3/4); 调用方负责 VEH_VEHICLE_OPRATING_MODE → S10 模式映射.
 * 未接入前 s_work_mode=0, mode_allows 按全模式处理(联调默认). */
void alarm_manage_set_work_mode(uint8_t mode)
{
    if (s_work_mode == mode) return;
    s_work_mode = mode;
    /* 规则2: 模式切换 → 下拍 poll 由 mode_allows 重新评估, 条件不再满足者 fall(灯灭),
     *        新满足者 rise(重新报警); played_done 跨模式保持(已完成的不重播). */
}

#endif /* HCN_ALARM_MANAGE_ENABLE */
