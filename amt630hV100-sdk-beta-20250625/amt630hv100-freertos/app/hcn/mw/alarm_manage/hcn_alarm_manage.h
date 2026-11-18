/**
*
* @file hcn_alarm_manage.h
*
* @brief HMI 报警/消息提示规则引擎 —— 依据《S10-HMI报警提示及消息处理规则》
*        消费 vehicle_param 告警信号,表驱动映射为 {指示灯, 蜂鸣音, 消息弹窗,
*        操作提示, 紧急报警}, 并实现蜂鸣等级仲裁与警示队列:
*          1) 高重要度(含紧急故障)打断低重要度; 高结束后若低仍满足则重新计时播放;
*          2) 工作模式切换时, 条件仍满足则重新开始报警, 已完成播放的不重播;
*          3) 操作提示互斥关系同蜂鸣等级;
*          4) 报警/提示完成播放周期后移出警示队列, 自身状态再次变化时才重入.
*        发声/弹窗/点灯通过注册的 sink 回调下发, 与 audio_manage / msg_manage / UI
*        解耦, 便于 HCN_ALARM_MANAGE_ENABLE 独立开关.
*
* @date 2026/09/15
*
*/
#ifndef __HCN_ALARM_MANAGE_H__
#define __HCN_ALARM_MANAGE_H__

#ifdef __cplusplus
extern "C" {
#endif

#include <stdint.h>
#include <stdbool.h>
#include "vehicle_param/vehicle_param.h"

/* ---- 工作模式掩码 (S10 "工作模式 2-4" / "4") ---- */
#define ALARM_MODE_2        (1u << 2)
#define ALARM_MODE_3        (1u << 3)
#define ALARM_MODE_4        (1u << 4)
#define ALARM_MODE_2_4      (ALARM_MODE_2 | ALARM_MODE_3 | ALARM_MODE_4)

/**
 * @brief 蜂鸣音规格 —— 提示音为预制 WAV 文件, 随 UI 资源目录打包(rom.bin),
 *        由 audio_manage 经 I2S1+功放播放/混音. S10 的频率/ON-OFF/周期数已固化
 *        在 WAV 内, 本结构只指明资源 ID 与重复策略, 不再描述波形参数.
 */
typedef struct {
    uint16_t wav_id;        /*!< 提示音 WAV 资源 ID (见 ALARM_WAV_* 宏) */
    uint16_t alt_wav_id;    /*!< 交替 WAV 资源 ID; 0 = 无交替.
                                 有效时每次条件 rise 交替选用: 首次亮播 wav_id,
                                 第二次亮播 alt_wav_id, 依次交替(转向 click/clack 用) */
    uint8_t  loops;         /*!< 重复: 0 = 循环直到条件取消或 max_ms 到;
                                 1 = 播放一次; N = 播放 N 次 */
    uint32_t max_ms;        /*!< 最长播放时长上限(ms); 0 = 不限.
                                 到达上限或 loops 完成 → 视为播放完成, 移出警示队列(规则4) */
} alarm_tone_spec_t;

/* ---- 提示音 WAV 资源 ID(与 rom.bin 内 audio/ 目录文件对齐; [未打包]资源待落盘) ---- */
#define ALARM_WAV_600_1     1u   /*!< 600Hz 500on/500off 1周期   (R4 充电/R8 降功率/R20 车门) */
#define ALARM_WAV_744_6     2u   /*!< 744Hz 500on/500off 6周期   (R7 系统故障 rank3) [未打包] */
#define ALARM_WAV_LONG      3u   /*!< 长鸣(连续)                 (R7 rank1/2, R11 继电器) [未打包] */
#define ALARM_WAV_SEATBELT  4u   /*!< 2Hz 短段循环(30s上限)      (R15 安全带) [未打包] */
#define ALARM_WAV_TURN      5u   /*!< 转向 click  500ms 容器     (R16 第一次亮, 与 9 交替) */
#define ALARM_WAV_195_6     6u   /*!< 1.95Hz 400on/400off 6循环  (R26 锁车有钥匙) [未打包] */
#define ALARM_WAV_600_6     7u   /*!< 600Hz 500on/500off 6循环   (R28 钥匙不在车内) [未打包] */
#define ALARM_WAV_600_3     8u   /*!< 600Hz 500on/500off 3循环   (R29/R30/R31/R32) [未打包] */
#define ALARM_WAV_TURN_CLACK 9u  /*!< 转向 clack 500ms 容器      (R16 第二次亮, 与 5 交替) */
#define ALARM_WAV_BTN_CHIME 10u  /*!< 按键操作音 car_button_chime (按键音, tone 通道) */

/* ---- 指示灯动作 ---- */
typedef enum {
    ALARM_LAMP_NONE = 0,
    ALARM_LAMP_OFF,
    ALARM_LAMP_ON,
    ALARM_LAMP_FLASH,
} alarm_lamp_action_e;

typedef enum {
    ALARM_COLOR_DEF = 0,
    ALARM_COLOR_YELLOW,
    ALARM_COLOR_RED,
    ALARM_COLOR_GREEN,
} alarm_color_e;

typedef struct {
    veh_data_e           lamp_id;   /*!< vehicle_param 指示灯枚举; 0 = 不点灯 */
    alarm_lamp_action_e  action;
    uint16_t             on_ms;     /*!< 闪烁 ON(ms); 0 = 不闪 */
    uint16_t             off_ms;
    alarm_color_e        color;     /*!< 红/黄/绿 (充电/SOC/EPS 分级用) */
} alarm_lamp_t;

/* ---- 消息/操作/紧急提示 ---- */
typedef enum {
    ALARM_PROMPT_NONE = 0,
    ALARM_PROMPT_MSG,               /*!< 消息提示 (3 秒自动收起 / 长显) */
    ALARM_PROMPT_OP,                /*!< 操作提示 (30s / 长显) */
    ALARM_PROMPT_URGENT,            /*!< 紧急报警 (FailureRank 1/2) */
} alarm_prompt_type_e;

typedef struct {
    alarm_prompt_type_e type;
    uint16_t            msg_id;     /*!< 文案 ID (i18n); 0 = 无文案 */
    uint16_t            duration_s; /*!< 0 = 长显; 3 = 3 秒; 30 = 30 秒 */
} alarm_prompt_t;

/**
 * @brief 蜂鸣/提示优先级桶 —— 由 S10 "蜂鸣器提示等级"(1..17)映射而来, 用于仲裁排序.
 *        等级数值越小越优先; 同桶内按 S10 level 数值细排序.
 */
typedef enum {
    ALARM_PRIO_URGENT = 0,          /*!< 紧急故障 (覆盖一切, 普通消息不再提示) */
    ALARM_PRIO_HIGH,                /*!< S10 level 1..9 段 */
    ALARM_PRIO_MID,                 /*!< S10 level 10..15 段 */
    ALARM_PRIO_LOW,                 /*!< S10 level 16..17 / 普通操作提示 */
} alarm_prio_e;

/* ---- 触发条件 ---- */
typedef enum {
    ALARM_CMP_EQ = 0,               /*!< sig == trigger_val 触发; 否则取消 */
    ALARM_CMP_NE,                   /*!< sig != trigger_val 触发 */
    ALARM_CMP_GE,                   /*!< sig >= trigger_val 触发 */
    ALARM_CMP_GT,                   /*!< sig >  trigger_val 触发 */
    ALARM_CMP_LE,                   /*!< sig <= trigger_val 触发 */
    ALARM_CMP_RANGE,                /*!< trigger_val <= sig <= cancel_val 触发 */
    ALARM_CMP_BIT,                  /*!< (sig & trigger_val) != 0 触发 */
} alarm_cmp_e;

typedef struct {
    veh_data_e    sig;              /*!< 监听的 vehicle_param 信号 */
    alarm_cmp_e   cmp;
    int32_t       trigger_val;
    int32_t       cancel_val;       /*!< RANGE 上界; 其余比较可省略 */
    /* 可选门控 (如车门/安全带条目要求车速 > 5km/h) */
    veh_data_e    gate_sig;         /*!< 0 = 无门控 */
    alarm_cmp_e   gate_cmp;
    int32_t       gate_val;
    /* 可选第二门控 (与 gate 同时成立条件才真; 如 R15 安全带在 R 档抑制) */
    veh_data_e    gate2_sig;        /*!< 0 = 无第二门控 */
    alarm_cmp_e   gate2_cmp;
    int32_t       gate2_val;
} alarm_cond_t;

/* ---- 规则表条目(按值持有, 表项自包含, 无需外部 static 实例) ---- */
typedef struct {
    uint8_t            id;        /*!< S10 编号 (1..32) */
    uint8_t            mode_mask; /*!< ALARM_MODE_* 掩码; 0 = 全模式 */
    alarm_cond_t       cond;      /*!< 触发条件 */
    alarm_lamp_t       lamp;      /*!< 指示灯动作; lamp.lamp_id==0 => 无灯 */
    alarm_tone_spec_t  tone;      /*!< 蜂鸣音; tone.wav_id==0 => 无声 */
    uint8_t            level;     /*!< S10 蜂鸣器提示等级 (仲裁用, 0 = 无声) */
    alarm_prompt_t     prompt;    /*!< 消息/操作/紧急提示;
                                        prompt.type==ALARM_PROMPT_NONE => 无弹窗 */
} alarm_rule_t;

/* ---- S10 编号分类(客户 2026-11-17 确认): 1-14=报警音(抢占通道, 静音
 *      多媒体/提示音), 15-32=车辆提示音(混音通道, 与媒体/通话叠加) ---- */
#define ALARM_ID_PROMPT_BASE    15u

/* ---- 输出 sink: 由 audio_manage / msg_manage / UI 注册 ---- */
typedef struct {
    /** 蜂鸣音: start=true 开始播放规格, false 停止该 rule 的发声.
     *  is_prompt=true 为车辆提示音(S10 编号>=15, 走混音通道/回退通道),
     *  false 为报警音(编号 1-14, 走抢占通道静音媒体). */
    void (*emit_tone)(const alarm_tone_spec_t *spec, alarm_prio_e prio,
                      uint8_t rule_id, bool start, bool is_prompt);
    /** 弹窗: show=true 显示, false 收起 */
    void (*emit_prompt)(const alarm_prompt_t *p, alarm_prio_e prio,
                        uint8_t rule_id, bool show);
    /** 指示灯: 直接生效(灯状态由 vehicle_param 同步, UI 订阅即可, 此回调可选) */
    void (*emit_lamp)(const alarm_lamp_t *l, uint8_t rule_id);
    /** 蜂鸣压制查询: true=蜂鸣被外部高优先级源(蓝牙电话)压制, poll 冻结
     *  蜂鸣仲裁(不下发 sink/不计时/不置 played_done), 解除后下一拍重发
     *  当前顶(矩阵: 电话保持, 通话结束后条件仍在则播)。可为 NULL */
    bool (*tone_deferred)(void);
    /** 车辆提示音可闻查询(可选): true=该规则的提示音当前实际在发声.
     *  报警音域仲裁用于检测"已下发 start 但播放链丢失"(回退通道被媒体
     *  起播抢占/主源消失混音停喂), 为假时重发当前顶并重选路由.
     *  NULL = 视为恒可闻(沿用下发即认为在播). */
    bool (*prompt_active)(uint8_t rule_id);
} alarm_sinks_t;

/**
 * @brief  初始化报警规则引擎(建表/建队列). 由 hcn_mw_init() 在
 *         can_module_init 之后调用(依赖 vehicle_param 已有数据流).
 * @return 0 成功; 非 0 失败
 */
int alarm_manage_init(void);

/**
 * @brief  注册输出 sink(音/窗/灯). 未注册的通道静默丢弃.
 */
void alarm_manage_register_sinks(const alarm_sinks_t *sinks);

/**
 * @brief  vehicle_param 变更钩子 —— vehicle_set_data 路径调用, 驱动条件评估.
 *         推荐在 vehicle_param 内对告警类枚举调用本钩子(避免 100ms 轮询全表).
 * @param  id   变更的 vehicle_param 枚举
 * @param  val  新值
 */
void alarm_manage_on_param_change(veh_data_e id, int32_t val);

/**
 * @brief  周期调度 —— 警示队列推进 / 蜂鸣播放计时 / 超时无信号视为解除.
 *         由 common_io_thread(~100ms)调用.
 */
void alarm_manage_poll(void);

/**
 * @brief  设置当前工作模式(来自 VEH_VEHICLE_OPRATING_MODE 解析).
 *         模式切换时按规则 2 重新评估.
 */
void alarm_manage_set_work_mode(uint8_t mode);

#ifdef __cplusplus
}
#endif

#endif /* __HCN_ALARM_MANAGE_H__ */
