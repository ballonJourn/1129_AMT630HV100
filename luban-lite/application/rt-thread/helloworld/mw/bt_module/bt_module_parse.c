/*
 * 蓝牙协议栈 rx_queue 指示解析 (经典蓝牙)
 *
 * 协议栈上报格式: 每帧由 fscbt_ext_send_ind() 包装为
 *     "\r\n" + <两字母指示码> + <payload> + "\r\n"
 * 多字段 payload 用 0xFF 分隔 (不是逗号)。指示码与字段布局从
 * libgoc_btstack.a 的实际实现提取, 与《指令文档.md》基本一致。
 *
 * 解析结果:
 *   - 状态/数值 -> VEH_BT_* 槽位 (mw/vehicle_param)
 *   - 字符串    -> 本文件静态快照, 上层通过 bt_module_get_xxx() 取
 *
 * 线程模型: 只在 bt_module 的 rx 线程里运行, 无锁; 上层取快照时
 * 用 rt_enter_critical() 保证一次拷贝期间不被解析线程打断。
 */

#include <rtthread.h>
#include "dev_config.h"
#include "bt_module.h"
#include "bt_module_internal.h"
#include "vehicle_param.h"
#include "mw_log.h"

#if MW_BT_TPMS_ENABLE
#include "bt_tpms.h"
#endif

#if MW_BT_MODULE_ENABLE

/* 连接建立后到自动同步电话簿的延迟 (留给用户点手机端授权弹窗) */
#define BT_PB_SYNC_DELAY_MS   (1500)
/* 单条 rx 消息最多拆出的字段数 (MI 为 5 段, PB 多号码时更多) */
#define BT_URC_MAX_FIELDS     (10)

typedef enum {
    PB_SYNC_IDLE = 0,
    PB_SYNC_DELAY,   ///< 等连接稳定后发 AT#PB
    PB_SYNC_WAIT,    ///< 已发 AT#PB, 等 "PC" 结束标记 (不设超时)
} pb_sync_state_e;

static bt_module_state_t s_state;
static bt_call_info_t s_call;
static bt_music_info_t s_music;

static pb_sync_state_e s_pb_state = PB_SYNC_IDLE;
static rt_tick_t s_pb_tick = 0;
static uint8_t s_pb_retried = 0;
/* 上层手动同步请求: 只置标志, 由解析线程实际执行 (避免跨线程改状态) */
static volatile uint8_t s_pb_sync_req = 0;

/* 通话记录只在收到手动请求时同步, 不需要延迟状态机 */
static uint8_t s_cl_syncing = 0;
static volatile uint8_t s_cl_sync_req = 0;

/* ---------------- 基础工具 ---------------- */

static char *copy_str(char *dst, int size, const char *src)
{
    int len;

    if (size <= 0)
        return dst;

    len = (int)rt_strlen(src);
    if (len > size - 1)
        len = size - 1;

    rt_memcpy(dst, src, len);
    dst[len] = '\0';

    return dst;
}

/* 去掉首尾的 \r\n/空格, 返回消息正文 */
static char *trim_msg(char *msg)
{
    char *end;

    while ((*msg == '\r') || (*msg == '\n') || (*msg == ' '))
        msg++;

    end = msg + rt_strlen(msg);
    while ((end > msg) &&
           ((end[-1] == '\r') || (end[-1] == '\n') || (end[-1] == ' ')))
        end--;
    *end = '\0';

    return msg;
}

/* 串转十进制; 非法字符返回 0 */
static int str_to_int(const char *s)
{
    int value = 0;

    while ((*s >= '0') && (*s <= '9')) {
        value = value * 10 + (*s - '0');
        s++;
    }

    return value;
}

static int hex_val(char c)
{
    if ((c >= '0') && (c <= '9'))
        return c - '0';
    if ((c >= 'a') && (c <= 'f'))
        return c - 'a' + 10;
    if ((c >= 'A') && (c <= 'F'))
        return c - 'A' + 10;

    return 0;
}

/* 按 0xFF 拆字段, 就地写 '\0'; 返回字段数 (首段总存在) */
static int split_fields(char *body, char *fields[], int max)
{
    int n = 0;
    char *p;

    if ((body == RT_NULL) || (max <= 0))
        return 0;

    fields[n++] = body;
    for (p = body; *p != '\0'; p++) {
        if ((unsigned char)*p == 0xFF) {
            *p = '\0';
            if (n < max)
                fields[n++] = p + 1;
        }
    }

    return n;
}

/* ---------------- 槽位发布 ---------------- */

static void publish_call(void)
{
    vehicle_set_data(VEH_BT_CALL_STATE, s_call.state);
}

static void set_call_number(const char *number)
{
    copy_str(s_call.number, sizeof(s_call.number), number);
    s_call.name[0] = '\0';

    if ((number != RT_NULL) && (number[0] != '\0'))
        bt_module_phonebook_find_name(number, s_call.name, sizeof(s_call.name));
}

static void clear_call_info(void)
{
    s_call.number[0] = '\0';
    s_call.name[0] = '\0';
}

static void clear_music_info(void)
{
    s_music.play_state = BT_MUSIC_STATE_STOP;
    s_music.cur_sec = 0;
    s_music.total_sec = 0;
    s_music.track_index = 0;
    s_music.track_total = 0;
    s_music.title[0] = '\0';
    s_music.artist[0] = '\0';
}

/* ---------------- 电话簿自动同步状态机 ---------------- */

static void pb_sync_begin(uint8_t reset_retry)
{
    if (reset_retry)
        s_pb_retried = 0;

    bt_module_phonebook_reset();
    s_pb_state = PB_SYNC_DELAY;
    s_pb_tick = rt_tick_get();

    vehicle_set_data(VEH_BT_PHONEBOOK_STATE, BT_PHONEBOOK_STATE_DOWNLOADING);
    vehicle_set_data(VEH_BT_PHONEBOOK_COUNT, 0);
}

static void pb_sync_finish(void)
{
    int count = bt_module_phonebook_count();

    vehicle_set_data(VEH_BT_PHONEBOOK_STATE, BT_PHONEBOOK_STATE_DONE);
    vehicle_set_data(VEH_BT_PHONEBOOK_COUNT, count);

    mw_logi("phonebook sync done, %d entries\n", count);

    /* 条目数为 0 时自动重试一次 (手机端可能没给权限/超时) */
    if (!s_pb_retried && (count == 0)) {
        s_pb_retried = 1;
        pb_sync_begin(0);
    } else {
        s_pb_state = PB_SYNC_IDLE;
    }
}

/* ---------------- 通话记录手动同步 ---------------- */

static void cl_sync_begin(void)
{
    bt_module_calllog_reset();
    vehicle_set_data(VEH_BT_CALLLOG_STATE, BT_CALLLOG_STATE_DOWNLOADING);
    vehicle_set_data(VEH_BT_CALLLOG_COUNT, 0);

    mw_logi("start sync call log\n");
    s_cl_syncing = 1;
    if (bt_module_send_at_cmd("AT#PK\r\n") != RT_EOK) {
        s_cl_syncing = 0;
        mw_loge("send AT#PK failed\n");
    }
}

static void cl_sync_finish(void)
{
    int count = bt_module_calllog_count();

    s_cl_syncing = 0;
    vehicle_set_data(VEH_BT_CALLLOG_STATE, BT_CALLLOG_STATE_DONE);
    vehicle_set_data(VEH_BT_CALLLOG_COUNT, count);

    mw_logi("call log sync done, %d entries\n", count);
}

void bt_module_parse_poll(void)
{
    if (s_pb_sync_req) {
        s_pb_sync_req = 0;
        if (s_state.stack_up)
            pb_sync_begin(1);
    }

    if (s_cl_sync_req) {
        s_cl_sync_req = 0;
        if (s_state.stack_up && s_state.connected)
            cl_sync_begin();
    }

    if (!s_state.connected) {
        s_pb_state = PB_SYNC_IDLE;
        s_cl_syncing = 0;
        return;
    }

    if ((s_pb_state == PB_SYNC_DELAY) &&
        ((rt_tick_get() - s_pb_tick) >= rt_tick_from_millisecond(BT_PB_SYNC_DELAY_MS))) {
        mw_logi("start sync phonebook\n");
        bt_module_send_at_cmd("AT#PB\r\n");
        s_pb_state = PB_SYNC_WAIT;
    }
}

int bt_module_parse_phonebook_sync_start(void)
{
    if (!s_state.stack_up)
        return -1;

    s_pb_sync_req = 1;

    return 0;
}

int bt_module_parse_calllog_sync_start(void)
{
    if (!s_state.stack_up || !s_state.connected)
        return -1;

    s_cl_sync_req = 1;

    return 0;
}

/* ---------------- 连接状态 ---------------- */

static void set_connected(int connected)
{
    if ((connected != 0) == (s_state.connected != 0))
        return;

    s_state.connected = connected ? 1 : 0;
    vehicle_set_data(VEH_BT_CONNECTED_STATUS, s_state.connected);
    vehicle_set_data(VEH_BT_CONECTED_REMOTE_DEV, s_state.connected);

    if (s_state.connected) {
        pb_sync_begin(1);
    } else {
        s_pb_state = PB_SYNC_IDLE;
        s_pb_retried = 0;
        bt_module_phonebook_reset();
        vehicle_set_data(VEH_BT_PHONEBOOK_STATE, BT_PHONEBOOK_STATE_NONE);
        vehicle_set_data(VEH_BT_PHONEBOOK_COUNT, 0);
        s_cl_syncing = 0;
        s_cl_sync_req = 0;
        bt_module_calllog_reset();
        vehicle_set_data(VEH_BT_CALLLOG_STATE, BT_CALLLOG_STATE_NONE);
        vehicle_set_data(VEH_BT_CALLLOG_COUNT, 0);
        clear_call_info();
        clear_music_info();
        s_state.remote_addr[0] = '\0';
        s_state.remote_name[0] = '\0';
        s_state.a2dp_state = BT_A2DP_STATE_NONE;
        s_state.streaming = 0;
        s_music.a2dp_state = BT_A2DP_STATE_NONE;
    }
}

/* HFP 状态变化 (MG) 同时用于推导连接状态 */
static void set_hfp_state(int hfp_state)
{
    if ((hfp_state < 0) || (hfp_state >= BT_HFP_STATE_MAX))
        return;

    s_call.state = (uint8_t)hfp_state;
    s_state.hfp_state = (uint8_t)hfp_state;

    if (hfp_state >= BT_HFP_STATE_CONNECTED)
        set_connected(1);
    else
        set_connected(0);

    /* 回到无通话状态时清掉号码 */
    if (hfp_state <= BT_HFP_STATE_CONNECTED)
        clear_call_info();

    publish_call();
}

/* ---------------- 各指示处理 ---------------- */

static void handle_pb_item(char *body)
{
    char *fields[BT_URC_MAX_FIELDS];
    char type;
    int num_cnt;
    int n, i;

    /* PB<type><两位号码个数><姓名>0xFF<号码1>0xFF<号码2>... */
    if (rt_strlen(body) < 3)
        return;

    type = body[0];
    num_cnt = (body[1] - '0') * 10 + (body[2] - '0');

    n = split_fields(body + 3, fields, BT_URC_MAX_FIELDS);
    if (n <= 1)
        return;

    (void)type;
    for (i = 1; i < n; i++) {
        if (fields[i][0] == '\0')
            continue;
        bt_module_phonebook_add(fields[0], fields[i]);
        if (--num_cnt <= 0)
            break;
    }

    vehicle_set_data(VEH_BT_PHONEBOOK_COUNT, bt_module_phonebook_count());
}

static void handle_calllog_item(char *body)
{
    char *fields[BT_URC_MAX_FIELDS];
    char name[BT_MODULE_PHONEBOOK_NAME_LEN];
    const char *item_name;
    int n;

    /* PD<类型数字><姓名>0xFF<号码>0xFF<时间戳> */
    if ((rt_strlen(body) < 2) || (body[0] < '0') || (body[0] > '9'))
        return;

    n = split_fields(body + 1, fields, BT_URC_MAX_FIELDS);
    if (n < 2)
        return;

    /* 多数手机的通话记录 vCard 不带姓名, 号码能命中本地电话簿时补上 */
    item_name = fields[0];
    if ((item_name[0] == '\0') &&
        bt_module_phonebook_find_name(fields[1], name, sizeof(name)))
        item_name = name;

    bt_module_calllog_add((uint8_t)(body[0] - '0'), item_name, fields[1],
                          (n >= 3) ? fields[2] : "");

    vehicle_set_data(VEH_BT_CALLLOG_COUNT, bt_module_calllog_count());
}

static void handle_id3(char *body)
{
    char *fields[BT_URC_MAX_FIELDS];
    int n;

    /* MI<title>0xFF<artist>0xFF<time>0xFF<index>0xFF<total> */
    n = split_fields(body, fields, BT_URC_MAX_FIELDS);

    if (n >= 1)
        copy_str(s_music.title, sizeof(s_music.title), fields[0]);
    if (n >= 2)
        copy_str(s_music.artist, sizeof(s_music.artist), fields[1]);
    if (n >= 3)
        s_music.cur_sec = (uint16_t)str_to_int(fields[2]);
    if (n >= 4)
        s_music.track_index = (uint16_t)str_to_int(fields[3]);
    if (n >= 5)
        s_music.track_total = (uint16_t)str_to_int(fields[4]);

    mw_logi("music: %s - %s (%d/%d)\n", s_music.title, s_music.artist,
            s_music.track_index, s_music.track_total);
}

static void handle_playing_pos(char *body)
{
    char *fields[BT_URC_MAX_FIELDS];
    int n;

    /* MP<cur>0xFF<total> */
    n = split_fields(body, fields, BT_URC_MAX_FIELDS);

    if (n >= 1)
        s_music.cur_sec = (uint16_t)str_to_int(fields[0]);
    if (n >= 2)
        s_music.total_sec = (uint16_t)str_to_int(fields[1]);
}

static void handle_signal_battery(char *body, int two_field)
{
    int signal = 0;
    int battery = 0;

    if (two_field) {
        /* PS%02d%02d: 信号固定 2 位, 电量 100 时是 3 位, 余下按十进制解析 */
        if (rt_strlen(body) >= 4) {
            signal = (body[0] - '0') * 10 + (body[1] - '0');
            battery = str_to_int(body + 2);
        }
    } else {
        /* 兼容 0xFF 分隔的变体 */
        char *fields[BT_URC_MAX_FIELDS];
        int n = split_fields(body, fields, BT_URC_MAX_FIELDS);

        if (n >= 1)
            signal = str_to_int(fields[0]);
        if (n >= 2)
            battery = str_to_int(fields[1]);
    }

    if ((signal < 0) || (signal > 5))
        signal = 0;
    if ((battery < 0) || (battery > 100))
        battery = 0;

    s_state.signal = (uint8_t)signal;
    s_state.battery = (uint8_t)battery;

    vehicle_set_data(VEH_BT_PHONE_SIGNAL, signal);
    vehicle_set_data(VEH_BT_PHONE_BATTERY, battery);
}

static void handle_spk_mic_vol(char *body)
{
    /* KI%x%x: 扬声器音量、麦克风增益各 1 位十六进制 */
    int spk = hex_val(body[0]);
    int mic = hex_val(body[1]);

    mw_logd("hfp vol %d mic gain %d\n", spk, mic);
}

static void handle_code(const char *code, char *body)
{
    if (rt_strncmp(code, "IS", 2) == 0) {
        /*
         * "IS" = 蓝牙打开完成 (AT#P1 的处理函数 ON_OPEN_BT 发出来的),
         * 不是开机自报。这里只更新状态, 不能再回发 AT#P1, 否则
         * AT#P1 -> ON_OPEN_BT -> IS -> AT#P1 无限循环。
         * 开关/扫描命令由 bt_module.c 在协议栈 init 后一次性下发。
         */
        if (!s_state.stack_up)
            mw_logi("bt opened\n");

        s_state.stack_up = 1;
        vehicle_set_data(VEH_BT_DEV_STATE, 1);
    } else if (rt_strncmp(code, "OK", 2) == 0 ||
               rt_strncmp(code, "ER", 2) == 0) {
        /* 指令应答, 无需处理 */
    } else if (rt_strncmp(code, "MM", 2) == 0) {
        copy_str(s_state.local_name, sizeof(s_state.local_name), body);
    } else if (rt_strncmp(code, "DB", 2) == 0) {
        copy_str(s_state.local_addr, sizeof(s_state.local_addr), body);
    } else if (rt_strncmp(code, "DL", 2) == 0) {
        copy_str(s_state.local_ble_addr, sizeof(s_state.local_ble_addr), body);
    } else if (rt_strncmp(code, "MW", 2) == 0) {
        copy_str(s_state.version, sizeof(s_state.version), body);
    } else if (rt_strncmp(code, "MN", 2) == 0) {
        copy_str(s_state.pin, sizeof(s_state.pin), body);
    } else if (rt_strncmp(code, "JH", 2) == 0) {
        copy_str(s_state.remote_addr, sizeof(s_state.remote_addr), body);
    } else if (rt_strncmp(code, "SA", 2) == 0) {
        copy_str(s_state.remote_name, sizeof(s_state.remote_name), body);

    } else if (rt_strncmp(code, "II", 2) == 0) {
        s_state.pairing = 1;
    } else if (rt_strncmp(code, "IJ", 2) == 0) {
        s_state.pairing = 0;
    } else if ((code[0] == 'P') && ((code[1] < 'A') || (code[1] > 'Z'))) {
        /* 单字母指示 "P<status>": 配对结果 */
        s_state.pairing = 0;

    /* ---- HFP ---- */
    } else if (rt_strncmp(code, "IA", 2) == 0) {
        s_call.state = BT_HFP_STATE_IDLE;
        s_state.hfp_state = BT_HFP_STATE_IDLE;
        set_connected(0);
        publish_call();
    } else if (rt_strncmp(code, "IB", 2) == 0) {
        set_connected(1);
    } else if (rt_strncmp(code, "IV", 2) == 0) {
        s_call.state = BT_HFP_STATE_CONNECTING;
        s_state.hfp_state = BT_HFP_STATE_CONNECTING;
        publish_call();
    } else if (rt_strncmp(code, "MG", 2) == 0) {
        set_hfp_state(str_to_int(body));
    } else if (rt_strncmp(code, "IC", 2) == 0) {
        clear_call_info();
        s_call.state = BT_HFP_STATE_OUTGOING;
        publish_call();
    } else if (rt_strncmp(code, "ID", 2) == 0) {
        set_call_number(body);
        s_call.state = BT_HFP_STATE_INCOMING;
        publish_call();
    } else if (rt_strncmp(code, "IE", 2) == 0) {
        set_call_number(body);
        s_call.state = BT_HFP_STATE_INCOMING;
        publish_call();
    } else if (rt_strncmp(code, "IR", 2) == 0) {
        set_call_number(body);
        publish_call();
    } else if (rt_strncmp(code, "IF", 2) == 0) {
        clear_call_info();
        s_call.state = s_state.connected ? BT_HFP_STATE_CONNECTED : BT_HFP_STATE_IDLE;
        publish_call();
    } else if (rt_strncmp(code, "IG", 2) == 0) {
        s_call.state = BT_HFP_STATE_ACTIVE;
        publish_call();
    } else if (rt_strncmp(code, "IL", 2) == 0 ||
               rt_strncmp(code, "IM", 2) == 0 ||
               rt_strncmp(code, "IN", 2) == 0) {
        s_call.state = BT_HFP_STATE_ACTIVE;
        publish_call();
    } else if (rt_strncmp(code, "IO", 2) == 0) {
        /* 0: 静音 1: 取消静音 */
        s_state.mic_muted = (str_to_int(body) == 0) ? 1 : 0;
    } else if (rt_strncmp(code, "KI", 2) == 0) {
        handle_spk_mic_vol(body);
    } else if (rt_strncmp(code, "PS", 2) == 0) {
        handle_signal_battery(body, 1);

    /* ---- A2DP / AVRCP ---- */
    } else if (rt_strncmp(code, "MA", 2) == 0) {
        s_state.a2dp_state = BT_A2DP_STATE_CONNECTED;
        s_state.streaming = 0;
        s_music.a2dp_state = BT_A2DP_STATE_CONNECTED;
        s_music.play_state = BT_MUSIC_STATE_PAUSE;
    } else if (rt_strncmp(code, "MB", 2) == 0) {
        s_state.a2dp_state = BT_A2DP_STATE_STREAMING;
        s_state.streaming = 1;
        s_music.a2dp_state = BT_A2DP_STATE_STREAMING;
        s_music.play_state = BT_MUSIC_STATE_PLAY;
    } else if (rt_strncmp(code, "MY", 2) == 0) {
        s_state.a2dp_state = BT_A2DP_STATE_NONE;
        s_state.streaming = 0;
        s_music.a2dp_state = BT_A2DP_STATE_NONE;
        clear_music_info();
    } else if (rt_strncmp(code, "MU", 2) == 0) {
        int a2dp_state = str_to_int(body);

        if (a2dp_state < BT_A2DP_STATE_MAX) {
            s_state.a2dp_state = (uint8_t)a2dp_state;
            s_music.a2dp_state = (uint8_t)a2dp_state;
        }
    } else if (rt_strncmp(code, "ML", 2) == 0) {
        s_state.avrcp_state = (uint8_t)str_to_int(body);
        s_music.avrcp_state = s_state.avrcp_state;
    } else if (rt_strncmp(code, "MI", 2) == 0) {
        handle_id3(body);
    } else if (rt_strncmp(code, "MP", 2) == 0) {
        handle_playing_pos(body);
    } else if (rt_strncmp(code, "ME", 2) == 0) {
        s_music.volume = (uint8_t)str_to_int(body);

    /* ---- PBAP 电话簿 / 通话记录 ---- */
    } else if (rt_strncmp(code, "PA", 2) == 0) {
        /* 通用同步状态提示, 按当前正在跑的是哪路 PBAP 同步归属 */
        if (str_to_int(body) == 1) {
            if (s_cl_syncing)
                vehicle_set_data(VEH_BT_CALLLOG_STATE, BT_CALLLOG_STATE_DOWNLOADING);
            else
                vehicle_set_data(VEH_BT_PHONEBOOK_STATE, BT_PHONEBOOK_STATE_DOWNLOADING);
        }
    } else if (rt_strncmp(code, "PB", 2) == 0) {
        handle_pb_item(body);
    } else if (rt_strncmp(code, "PC", 2) == 0) {
        pb_sync_finish();
    } else if (rt_strncmp(code, "PD", 2) == 0) {
        handle_calllog_item(body);
    } else if (rt_strncmp(code, "PE", 2) == 0) {
        if (s_cl_syncing)
            cl_sync_finish();

    /* ---- BLE 胎压 ---- */
#if MW_BT_TPMS_ENABLE
    } else if (rt_strncmp(code, "LP", 2) == 0) {
        rt_size_t len = rt_strlen(code);    /* 从 "LP" 起算, 含前缀 */

        if (len > 255)
            len = 255;

        bt_tpms_task_add((uint8_t *)code, (uint8_t)len, BT_TPMS_ANALYSIS_DATA_CMD);
#endif
    }
}

void bt_module_parse_urc(char *msg)
{
    char *body;

    body = trim_msg(msg);
    if (rt_strlen(body) < 2)
        return;

    handle_code(body, body + 2);
}

void bt_module_parse_set_powered(int on)
{
    rt_enter_critical();
    s_state.powered = on ? 1 : 0;
    rt_exit_critical();

    vehicle_set_data(VEH_BT_SWITCH_STATUS, on ? 1 : 0);
}

/* ---------------- 对外快照 ---------------- */

void bt_module_get_state(bt_module_state_t *state)
{
    if (state == RT_NULL)
        return;

    rt_enter_critical();
    rt_memcpy(state, &s_state, sizeof(*state));
    rt_exit_critical();
}

void bt_module_get_call(bt_call_info_t *call)
{
    if (call == RT_NULL)
        return;

    rt_enter_critical();
    rt_memcpy(call, &s_call, sizeof(*call));
    rt_exit_critical();
}

void bt_module_get_music(bt_music_info_t *music)
{
    if (music == RT_NULL)
        return;

    rt_enter_critical();
    rt_memcpy(music, &s_music, sizeof(*music));
    rt_exit_critical();
}

#endif /* MW_BT_MODULE_ENABLE */
