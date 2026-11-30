#ifndef VEHICLE_BT_H
#define VEHICLE_BT_H

#include <stdint.h>
#include <stdbool.h>
#include <stddef.h>

/* =====================================================================
 * 蓝牙（连接 / 音乐 / 通话）数据接口 —— 只定义接口，不含界面。
 *
 * 对应设计稿：
 *   1.1  仪表盘 "蓝牙未连接"、来电号码 / 归属地、主页的歌曲信息
 *   2.3  设置-蓝牙：已配对设备列表（名称 + 已连接/未连接）
 *   3.1  蓝牙音乐：歌名、歌手·专辑、当前歌词
 *   3.2  来电提示：号码、"来电中…"，同时保留歌曲信息
 *   3.3  挂断提示：号码、通话时长（"00:02"）
 *
 * 分层
 *   界面 --> 本文件(proxy) --> 后端(vehicle_bt_backend_t，由中间层的蓝牙解析模块注册)
 *   D211 目前的 bt_module 只解析 "IS"/"LP"，通话/音乐/连接指示都还没有解析，
 *   总线里的 VEH_BT_* 槽位也没有写入者 —— 即板上暂时没有后端，所有查询返回"无效"。
 *   中间层补上解析后，调用 vehicle_bt_register_backend() 注册即可，界面和本文件都不用改。
 *
 * 约定
 *  - 查询函数不阻塞，可在界面刷新定时器里直接调用；返回的字符串都以 '\0' 结尾，UTF-8。
 *  - 无有效数据时返回 false（或 IDLE），并把输出清零；界面据此显示 "--" / "蓝牙未连接"。
 *  - 控制函数返回 0 表示已受理，-1 表示不支持 / 参数非法 / 没有后端。
 *  - 后端的回调在 LVGL 线程里被调用；后端自己负责与蓝牙线程之间的数据同步。
 * ===================================================================== */

#define VEHICLE_BT_TEXT_LEN   (64)   ///< 文本字段最大字节数（含结尾 '\0'）
#define VEHICLE_BT_DEV_MAX    (8)    ///< 已配对设备列表最多个数

/* ---------------- 连接与设备列表 ---------------- */
typedef struct {
    bool connected;                          ///< 是否已连接手机
    char name[VEHICLE_BT_TEXT_LEN];          ///< 已连接手机的名称（未连接时为空）
} vehicle_bt_state_t;

typedef struct {
    char name[VEHICLE_BT_TEXT_LEN];          ///< 设备名称，如 "iphone15"
    bool connected;                          ///< 当前是否已连接
} vehicle_bt_device_t;

/* ---------------- 音乐 ---------------- */
typedef enum {
    VEHICLE_MUSIC_STOPPED = 0,
    VEHICLE_MUSIC_PLAYING,
    VEHICLE_MUSIC_PAUSED,
} vehicle_music_state_e;

typedef struct {
    vehicle_music_state_e state;
    char     title[VEHICLE_BT_TEXT_LEN];     ///< 歌名，如 "Die For You"
    char     artist[VEHICLE_BT_TEXT_LEN];    ///< 歌手，如 "Justin Bieber"
    char     album[VEHICLE_BT_TEXT_LEN];     ///< 专辑，如 "Justice"（设计稿显示 "歌手 · 专辑"）
    char     lyric[VEHICLE_BT_TEXT_LEN * 2]; ///< 当前这一句歌词，没有则为空
    uint16_t position_s;                     ///< 已播放秒数
    uint16_t duration_s;                     ///< 总秒数，0 表示未知
} vehicle_music_t;

typedef enum {
    VEHICLE_MUSIC_CMD_PLAYPAUSE = 0,
    VEHICLE_MUSIC_CMD_PLAY,
    VEHICLE_MUSIC_CMD_PAUSE,
    VEHICLE_MUSIC_CMD_NEXT,
    VEHICLE_MUSIC_CMD_PREV,
} vehicle_music_cmd_e;

/* ---------------- 通话 ---------------- */
typedef enum {
    VEHICLE_CALL_IDLE = 0,    ///< 没有通话
    VEHICLE_CALL_INCOMING,    ///< 来电响铃中（设计稿 3.2 "来电中…"）
    VEHICLE_CALL_OUTGOING,    ///< 去电呼叫中
    VEHICLE_CALL_ACTIVE,      ///< 通话中（duration_s 在走）
} vehicle_call_state_e;

typedef struct {
    vehicle_call_state_e state;
    char     number[VEHICLE_BT_TEXT_LEN];    ///< 号码，纯数字 "13796112548"；显示时的分组 "137 9611 2548" 由界面做
    char     name[VEHICLE_BT_TEXT_LEN];      ///< 通讯录里的联系人名，没有则为空
    char     location[VEHICLE_BT_TEXT_LEN];  ///< 号码归属地，如 "中国 北京"；没有则为空
    uint32_t duration_s;                     ///< 本次通话已进行的秒数（ACTIVE 时有意义）
    uint32_t last_duration_s;                ///< 最近一次已结束通话的总秒数（设计稿 3.3 挂断提示显示它）
} vehicle_call_t;

typedef enum {
    VEHICLE_CALL_CMD_ANSWER = 0,   ///< 接听
    VEHICLE_CALL_CMD_HANGUP,       ///< 挂断 / 拒接
} vehicle_call_cmd_e;

/* =====================================================================
 * 后端：由中间层实现并注册。所有成员都可以为 NULL（表示不提供该能力）。
 * 查询回调返回 true 表示 out 里是有效数据；out 已被清零，后端只需填有效字段。
 * ops 指向的内存必须一直有效（通常是 static const）。
 * ===================================================================== */
typedef struct {
    bool    (*get_state)(vehicle_bt_state_t *out);
    uint8_t (*get_paired_count)(void);
    bool    (*get_paired)(uint8_t idx, vehicle_bt_device_t *out);
    int     (*connect)(uint8_t idx);                 ///< 连接第 idx 个已配对设备
    int     (*disconnect)(void);
    bool    (*get_music)(vehicle_music_t *out);
    int     (*music_cmd)(vehicle_music_cmd_e cmd);
    bool    (*get_call)(vehicle_call_t *out);
    int     (*call_cmd)(vehicle_call_cmd_e cmd);
} vehicle_bt_backend_t;

/** 注册后端；传 NULL 注销。 */
void vehicle_bt_register_backend(const vehicle_bt_backend_t *ops);

/* ---------------- 界面使用的接口 ---------------- */

/** 取连接状态；没有后端/不可用时返回 false，且 out->connected=false */
bool vehicle_bt_get_state(vehicle_bt_state_t *out);
bool vehicle_bt_is_connected(void);

/** 已配对设备个数（不超过 VEHICLE_BT_DEV_MAX）与第 idx 个设备 */
uint8_t vehicle_bt_paired_count(void);
bool    vehicle_bt_get_paired(uint8_t idx, vehicle_bt_device_t *out);
int     vehicle_bt_connect(uint8_t idx);     ///< 0:已受理 -1:不支持/idx 越界
int     vehicle_bt_disconnect(void);

/** 取音乐信息；没有手机/没有曲目时返回 false */
bool vehicle_music_get(vehicle_music_t *out);
int  vehicle_music_cmd(vehicle_music_cmd_e cmd);

/** 取通话信息；总是填好 out，没有通话时 state=VEHICLE_CALL_IDLE（返回 false） */
bool vehicle_call_get(vehicle_call_t *out);
int  vehicle_call_cmd(vehicle_call_cmd_e cmd);

#endif
