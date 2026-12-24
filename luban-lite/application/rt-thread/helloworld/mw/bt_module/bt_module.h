/*
 * 蓝牙模块 (GOC BTstack / blueware) —— 经典蓝牙对外接口
 *
 * 预编译库 third/btstack/lib/libgoc_btstack.a 提供协议栈主体, 应用侧的
 * 收发通过 bt_sw_cfg 里的两个 RT-Thread 消息队列完成:
 *
 *   tx_queue : 应用 -> blueware  (AT 指令,       "AT#xx\r\n")
 *   rx_queue : blueware -> 应用  (响应/指示,     "\r\nXX..\r\n")
 *
 * 本头文件只暴露"语义化"的接口, 上层不直接拼 AT 指令。
 * 指示码/指令表以库内实际实现为准(与《指令文档.md》基本一致, 个别描述有出入):
 *   - 多字段指示以 0xFF 分隔, 不是逗号 (MI/MP/PB/PD 等)
 *   - IV = HFP connecting, IO = 麦克风静音状态
 *
 * 数据出口约定(见 mw/vehicle_param):
 *   - 数值/状态类 -> VEH_BT_* 槽位
 *   - 字符串类(电话簿/曲目/号码) -> bt_module_get_xxx() 结构体快照
 *
 * 模组能力宏 MW_BT_MODULE_HAS_CLASSIC (见 dev_config.h):
 *   - 1: AIC8800D40, 经典蓝牙(BR/EDR)+BLE, 经典语义接口可用
 *   - 0: AIC8800D40L, 仅 BLE, 经典语义接口返回 -1; 蓝牙开关不会关断
 *        BLE 控制器, 胎压扫描始终运行
 *   GOC 协议栈不区分这两颗芯片, 差异只按模组能力裁剪应用层逻辑.
 */

#ifndef __BT_MODULE_H__
#define __BT_MODULE_H__

#ifdef __cplusplus
extern "C" {
#endif

#include <rtthread.h>
#include <stdint.h>
#include <stdbool.h>
#include "dev_config.h"

#if MW_BT_MODULE_ENABLE

/* 对外快照/电话簿字符串长度 */
#define BT_MODULE_NAME_LEN            (32)
#define BT_MODULE_ADDR_LEN            (16)
#define BT_MODULE_NUMBER_LEN          (32)
#define BT_MODULE_PHONEBOOK_NAME_LEN  (64)
#define BT_MODULE_PHONEBOOK_MAX_NUM   (500)   ///< 电话簿最大条目(超出丢弃)
#define BT_MODULE_DATETIME_LEN        (24)    ///< 通话记录时间戳字符串长度
#define BT_MODULE_CALLLOG_MAX_NUM     (20)    ///< 通话记录最大条目(超出丢弃)

/* HFP 状态, 数值与协议栈 at_cmd_hfp_status_t 对齐 */
typedef enum {
    BT_HFP_STATE_INIT       = 0,
    BT_HFP_STATE_IDLE       = 1,
    BT_HFP_STATE_CONNECTING = 2,
    BT_HFP_STATE_CONNECTED  = 3,
    BT_HFP_STATE_OUTGOING   = 4,
    BT_HFP_STATE_INCOMING   = 5,
    BT_HFP_STATE_ACTIVE     = 6,
    BT_HFP_STATE_MAX,
} bt_hfp_state_e;

/* A2DP 状态, 数值与协议栈 at_cmd_a2dp_status_t 对齐 */
typedef enum {
    BT_A2DP_STATE_NONE = 0,
    BT_A2DP_STATE_IDLE,
    BT_A2DP_STATE_CONNECTED,
    BT_A2DP_STATE_STREAMING,
    BT_A2DP_STATE_MAX,
} bt_a2dp_state_e;

/* 音乐播放状态 (由 MA/MB/MY 指示推导) */
typedef enum {
    BT_MUSIC_STATE_STOP = 0,
    BT_MUSIC_STATE_PLAY,
    BT_MUSIC_STATE_PAUSE,
} bt_music_state_e;

/* 电话簿同步状态, 与 VEH_BT_PHONEBOOK_STATE 语义对齐 */
typedef enum {
    BT_PHONEBOOK_STATE_NONE = 0,
    BT_PHONEBOOK_STATE_DOWNLOADING = 1,
    BT_PHONEBOOK_STATE_DONE = 2,
} bt_phonebook_sync_state_e;

/* 通话记录同步状态, 与 VEH_BT_CALLLOG_STATE 语义对齐 */
typedef enum {
    BT_CALLLOG_STATE_NONE = 0,
    BT_CALLLOG_STATE_DOWNLOADING = 1,
    BT_CALLLOG_STATE_DONE = 2,
} bt_calllog_sync_state_e;

/* 通话记录类型, 数值与 AT#PK 的 "PD" 指示类型位对齐 */
typedef enum {
    BT_CALLLOG_TYPE_DIALED   = 3,   ///< 已拨
    BT_CALLLOG_TYPE_MISSED   = 4,   ///< 未接
    BT_CALLLOG_TYPE_RECEIVED = 5,   ///< 已接
} bt_calllog_type_e;

/* 经典蓝牙整体状态快照 */
typedef struct {
    uint8_t stack_up;      ///< 1: 收到 "IS", 协议栈就绪
    uint8_t powered;       ///< 1: 逻辑开关打开 (AT#P1), 0: 关闭 (AT#P0)
    uint8_t pairing;       ///< 1: 配对模式中
    uint8_t connected;     ///< 1: HFP 已连接
    uint8_t hfp_state;     ///< bt_hfp_state_e
    uint8_t a2dp_state;    ///< bt_a2dp_state_e
    uint8_t avrcp_state;   ///< AVRCP 状态码
    uint8_t streaming;     ///< 1: A2DP 正在推流
    uint8_t mic_muted;     ///< 1: 麦克风静音
    uint8_t signal;        ///< 手机信号 0-5
    uint8_t battery;       ///< 手机电量 0-100
    char local_name[BT_MODULE_NAME_LEN];
    char local_addr[BT_MODULE_ADDR_LEN];
    char local_ble_addr[BT_MODULE_ADDR_LEN];
    char version[BT_MODULE_NAME_LEN];
    char pin[8];
    char remote_addr[BT_MODULE_ADDR_LEN];
    char remote_name[BT_MODULE_NAME_LEN];
} bt_module_state_t;

/* 通话信息快照 */
typedef struct {
    uint8_t state;                              ///< bt_hfp_state_e
    char number[BT_MODULE_NUMBER_LEN];          ///< 当前通话号码
    char name[BT_MODULE_PHONEBOOK_NAME_LEN];    ///< 电话簿匹配到的联系人(无则空)
} bt_call_info_t;

/* 音乐信息快照 */
typedef struct {
    uint8_t play_state;                         ///< bt_music_state_e
    uint8_t a2dp_state;                         ///< bt_a2dp_state_e
    uint8_t avrcp_state;                        ///< AVRCP 状态码
    uint8_t volume;                             ///< AVRCP 音量 0-127
    uint16_t cur_sec;                           ///< 当前播放位置(秒)
    uint16_t total_sec;                         ///< 总时长(秒)
    uint16_t track_index;                       ///< 当前曲目序号
    uint16_t track_total;                       ///< 总曲目数
    char title[BT_MODULE_PHONEBOOK_NAME_LEN];
    char artist[BT_MODULE_PHONEBOOK_NAME_LEN];
} bt_music_info_t;

/* 电话簿条目 */
typedef struct {
    char name[BT_MODULE_PHONEBOOK_NAME_LEN];
    char number[BT_MODULE_NUMBER_LEN];
} bt_phonebook_item_t;

/* 通话记录条目 */
typedef struct {
    uint8_t type;                               ///< bt_calllog_type_e
    char name[BT_MODULE_PHONEBOOK_NAME_LEN];    ///< 联系人(手机未匹配到则为空)
    char number[BT_MODULE_NUMBER_LEN];
    char datetime[BT_MODULE_DATETIME_LEN];      ///< 手机给出的通话时间戳
} bt_call_log_item_t;

int bt_module_init(void);

/**
 * @brief 下电低功耗: 删除蓝牙栈/队列线程, 关 UART2, 断开 BT/WiFi 模块供电
 * @note  硬件侧: PD.2(BT_WIFI_PWR)拉低断电 + PD.3(使能)拉低 + SDMC0 保持复位;
 *        仅在下电休眠路径调用, 唤醒走复位重启, 由 boot 重新拉起 WiFi/BT
 */
void bt_module_sleep(void);

/**
 * @brief 向协议栈下发一条原始 AT 指令, 形如 "AT#CA\r\n"
 * @note  一般业务层不需要直接调用, 优先使用下面的语义接口
 */
rt_err_t bt_module_send_at_cmd(const char *atcmd);

/* ---------------- 整体状态 ---------------- */

/** 取整体状态快照 (含本地名称/地址/版本/连接设备等) */
void bt_module_get_state(bt_module_state_t *state);

/** 取当前通话信息快照 */
void bt_module_get_call(bt_call_info_t *call);

/** 取当前音乐信息快照 */
void bt_module_get_music(bt_music_info_t *music);

/* ---------------- 开关 / 配对 ---------------- */

/**
 * @brief 打开/关闭蓝牙功能
 * @param on true: AT#P1, false: AT#P0
 * @note  只改变本模块逻辑状态并下发指令; 不修改持久化参数
 *        (持久化开关由 mw/set_param 的 USR_PARAM_BT_SWITCH 负责)
 */
int bt_module_set_switch(bool on);

/**
 * @brief 当前逻辑开关状态: 1 打开, 0 关闭
 * @note  MW_BT_MODULE_HAS_CLASSIC=0 (仅 BLE 模组) 时恒为 1: 为保持胎压
 *        BLE 扫描, 控制器不会被 AT#P0 关断
 */
int bt_module_get_switch(void);

/** 进入配对模式 (AT#CA), 允许手机搜索并配对 */
int bt_module_enter_pairing(void);

/**
 * @brief 查询本机经典蓝牙地址 (AT#DB)
 * @note  模块以 "DB<addr>" 指示返回, 解析结果见 bt_module_get_state().local_addr;
 *        用于生成每台设备唯一的 WiFi 热点 SSID
 */
int bt_module_query_local_addr(void);

/** 退出配对模式 (AT#CB) */
int bt_module_exit_pairing(void);

/**
 * @brief 清除配对记录 (AT#CV)
 * @param index 0: 清除全部; 1-N: 清除配对列表中指定索引
 */
int bt_module_clear_pairlist(int index);

/* ---------------- HFP 通话 ---------------- */

/**
 * @brief 连接 HFP (AT#CC)
 * @param target NULL/"" : 连接最后配对设备;
 *               "1".."N" : 配对列表索引;
 *               "001A7D123456" : 12 位十六进制地址
 */
int bt_module_hfp_connect(const char *target);

/** 断开当前 HFP/A2DP 连接 (AT#CD) */
int bt_module_hfp_disconnect(void);

/** 接听来电 (AT#CE) */
int bt_module_call_answer(void);

/** 拒接来电 (AT#CF) */
int bt_module_call_reject(void);

/** 挂断通话 (AT#CG) */
int bt_module_call_hangup(void);

/** 重拨最后号码 (AT#CH) */
int bt_module_call_redial(void);

/** 拨号 (AT#CW<number>) */
int bt_module_call_dial(const char *number);

/** 通话中发送 DTMF 码 (AT#CX<key>), 支持 0-9 * # A-D */
int bt_module_call_dtmf(char key);

/** 麦克风静音/取消静音切换 (AT#CM) */
int bt_module_call_mute_toggle(void);

/** 设置 HFP 扬声器音量 (AT#CK<vol>), 0-15 */
int bt_module_call_set_volume(uint8_t vol);

/** 设置 HFP 麦克风增益 (AT#CL<gain>), 0-15 */
int bt_module_call_set_mic_gain(uint8_t gain);

/* ---------------- A2DP / AVRCP 音乐 ---------------- */

/** 播放/暂停切换 (AT#MA) */
int bt_module_music_toggle(void);
/** 播放 (AT#MS) */
int bt_module_music_play(void);
/** 暂停 (AT#MB) */
int bt_module_music_pause(void);
/** 停止 (AT#MC) */
int bt_module_music_stop(void);
/** 上一首 (AT#ME) */
int bt_module_music_prev(void);
/** 下一首 (AT#MD) */
int bt_module_music_next(void);

/** 连接最近使用的 A2DP/AVRCP 设备 (AT#MI) */
int bt_module_a2dp_connect_last(void);

/** 断开当前 A2DP/AVRCP 连接 (AT#DA) */
int bt_module_a2dp_disconnect(void);

/** 设置音乐音量 (AT#VF<000-100>) */
int bt_module_music_set_volume(uint8_t vol);

/** 音量加一步 (AT#VP) */
int bt_module_music_volume_up(void);

/** 音量减一步 (AT#VD) */
int bt_module_music_volume_down(void);

/* ---------------- PBAP 电话簿 ---------------- */

/**
 * @brief 主动同步手机电话簿 (AT#PB)
 * @note  连接建立后模块会自动同步一次; 此接口用于手动重试
 * @return 0: 已下发 -1: 发送失败
 */
int bt_module_phonebook_sync(void);

/** 停止同步 (AT#PS) */
int bt_module_phonebook_sync_stop(void);

/** 已同步到的电话号码条目数量 (一个联系人多个号码会展开为多条) */
int bt_module_phonebook_count(void);

/**
 * @brief 按索引取电话簿条目副本
 * @return true: 成功 false: 索引越界/未同步
 */
bool bt_module_phonebook_get(int index, bt_phonebook_item_t *out);

/**
 * @brief 按号码查联系人名称 (精确匹配)
 * @return true: 命中 false: 未命中
 */
bool bt_module_phonebook_find_name(const char *number, char *name, int name_len);

/* ---------------- PBAP 通话记录 ---------------- */

/**
 * @brief 同步手机通话记录 (AT#PK, PBAP 合并历史 telecom/cch)
 * @note  不会自动同步, 需要在 HFP 已连接时由上层调用; 结果经 "PD"/"PE"
 *        指示异步返回, 可用 bt_module_calllog_count()/get() 读取
 * @return 0: 已受理 -1: 协议栈未就绪/未连接
 */
int bt_module_calllog_sync(void);

/** 当前已同步到的通话记录条目数 */
int bt_module_calllog_count(void);

/**
 * @brief 按索引取通话记录条目副本
 * @return true: 成功 false: 索引越界/未同步
 */
bool bt_module_calllog_get(int index, bt_call_log_item_t *out);

#endif /* MW_BT_MODULE_ENABLE */

#ifdef __cplusplus
}
#endif //__cplusplus

#endif // __BT_MODULE_H__
