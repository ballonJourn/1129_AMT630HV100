/**
*
* @file hcn_bt_parse.c
*
* @brief This message displayed in Doxygen Files index
*
* @ingroup PackageName
* (note: this needs exactly one @defgroup somewhere)
*
* @date	2025/09/26 09:35
* @author och
*
*/

#include <string.h>
#include <FreeRTOS.h>
#include "queue.h"
#include "task.h"
#include "timers.h"
#include "console.h"
#include "bt_module/hcn_bt_parse.h"
#include "utils/hcn_utils.h"
#include "log/hcn_log.h"
#include "config/hcn_config.h"
#include "mw_init/hcn_mw_common.h"
#include "carlink_cb/hcn_carlink_cb.h"
#include "carlink_cb/hcn_carlink_provide.h"
#include "vehicle_param/vehicle_param.h"
#include "bt_module/hcn_bt_song_art_cover.h"
#include "storage_param1/hcn_usr_param.h"
#include "board.h"

typedef struct {
    bool amp_enabled;         ///< 功放使能
    bool start_auto_off_timer; ///< 开启定时器
    uint32_t last_play_time; ///< 上次播放时间
    uint32_t auto_off_delay; ///< 自动延迟关闭时间
} audio_ctrl_t;

//#define BT_STR_DEBUG
#define DOWNLOAD_TIMER_PERIOD_MS   (3000)
#define BT_TASK_QUEUE_LENGTH       (10)

static QueueHandle_t bt_task_queue = NULL;
static bt_phone_book_t *bt_phonebook = NULL;

static bt_data_t g_bt_data = {0};
static bt_call_t g_bt_call = {0};
static char g_bt_own_number[TEXT_PARAM_LEN] = {0};  ///< 本机号码(+HFPNUM), 苹果微信判定用
static bt_music_info_t music_info = {0};

static char g_bt_version[32] = {0};
static int g_pb_count = 0;
static uint32_t last_switch_tick = 0;
static bool is_get_mac_addr = false;

static audio_ctrl_t audio_ctrl = {false, false, 0, 120000};

static int bt_send_cmd(const char *buff) {
    char buffer[UART_BT_SEND_BUF_LEN] = {0};

    uint16_t len = (uint16_t)strlen(buff);
    if (len > (UART_BT_SEND_BUF_LEN - 2)) {
        hcn_log_error("The command send is too long!\r\n");
        return -1;
    }

    memcpy(buffer, buff, len);
    buffer[len] = 0x0D;
    buffer[len + 1] = 0x0A;

    hcn_log_info("bt send cmd buff:%s\r\n", buff);

    return console_send_atcmd(buffer, len + 2);
}

static void hcn_bt_switch(void) {
    if (xTaskGetTickCount() - last_switch_tick > pdMS_TO_TICKS(500)) {
        last_switch_tick = xTaskGetTickCount();
        if (g_bt_data.btSwitchState == 1) {
            ///< 当前是打开状态，就关闭
            bt_send_cmd("AT+PAGE=0");
        } else if (g_bt_data.btSwitchState == 0) {
            ///< 当前是关闭状态，就打开
             bt_send_cmd("AT+PAGE=1");
        }
    } 
}

void hcn_bt_switch_state(bool state) {
    if (g_bt_data.btSwitchState != state) {
        hcn_bt_switch();
    }
}

void hcn_bt_download_book() {
    static uint32_t timer = 0;
    if ((g_bt_data.btConnected == 1) && (xTaskGetTickCount() - timer > 5000)) {
        char buff[64] = {0};
        hcn_log_info("\r\n start download phone book!\r\n");
        snprintf(buff, sizeof(buff), "AT+PBDOWN=1,%d", BT_PHONE_BOOK_MAX_NUM);
        bt_send_cmd(buff);
        timer = xTaskGetTickCount();
    }
}

#ifndef HCN_AUDIO_MANAGE_ENABLE
static void stop_audio(void) {
    vTaskDelay(pdMS_TO_TICKS(20));
    hcn_log_info("Music stop play....\r\n");
    aw_pa_stop();
}

static void open_audio(void) {
    if (audio_ctrl.amp_enabled) {
        audio_ctrl.start_auto_off_timer = false;
        hcn_log_info("Audio dirver already success!\r\n");
        return;
    }

    int ret = -1;
    uint8_t try_times = 2;
    do {
        vTaskDelay(pdMS_TO_TICKS(200));
        aw_pa_stop();
        hcn_log_info("Music start play....\r\n");
        vTaskDelay(pdMS_TO_TICKS(100));
        ret = aw_pa_start();
        if (ret == 0) {
            hcn_log_info("Open audio dirver success!\r\n");
            audio_ctrl.amp_enabled = true;
            audio_ctrl.start_auto_off_timer = false;
        } else {
            hcn_log_error("Open audio driver failed, try times = %d\r\n", try_times);
        }
        try_times--;
    } while ((try_times > 0 ) && (ret != 0));
}
   
static void start_audio_timer(void) {
    if (!audio_ctrl.start_auto_off_timer) {
        audio_ctrl.start_auto_off_timer = true;
        audio_ctrl.last_play_time = xTaskGetTickCount();
    }   
}

static void stop_audio_timer(void) {
    audio_ctrl.start_auto_off_timer = false;
}

void amp_off_timer_callback(void) {
    if (audio_ctrl.start_auto_off_timer) {
        if ((xTaskGetTickCount() - audio_ctrl.last_play_time >= \
            audio_ctrl.auto_off_delay) && audio_ctrl.amp_enabled) {
            audio_ctrl.start_auto_off_timer = false;
            hcn_log_info("audio timer timeout, will stop audio...\r\n");
            stop_audio();
            audio_ctrl.amp_enabled = false;
        }
    }
}
#endif

void hcn_bt_pick_up() {
    if (g_bt_call.btHfpState == INCOMING_CALL) {
        bt_send_cmd("AT+HFPANSW");
    }
}

void hcn_bt_hung_up() {
    if (g_bt_call.btHfpState >= OUTGOING_CALL) {
        bt_send_cmd("AT+HFPCHUP");
    }   
}

bool hcn_bt_is_Call() {
    return (g_bt_call.btHfpState >= OUTGOING_CALL ? true : false);
}

const bt_call_t* hcn_bt_get_call() {
    return &g_bt_call;
}

const bt_data_t* hcn_bt_get_data() {
    return &g_bt_data;
}

const bt_music_info_t* hcn_bt_get_music_data() {
    return &music_info;
}

void hcn_send_music_cmd(bt_music_cmd_e cmd) {
    if (g_bt_data.btConnected == 0) {
        return;
    }

    switch (cmd) {
        case BT_MUSIC_CMD_PLAYPAUSE:
            bt_send_cmd("AT+PLAYPAUSE");
            break;
        case BT_MUSIC_CMD_PLAY:
            bt_send_cmd("AT+PLAY");
            break;

        case BT_MUSIC_CMD_PAUSE:
            bt_send_cmd("AT+PAUSE");
            break;

        case BT_MUSIC_CMD_STOP:
            bt_send_cmd("AT+STOP");
            break;

        case BT_MUSIC_CMD_FORWARD:
            bt_send_cmd("AT+FORWARD");
            break;

        case BT_MUSIC_CMD_BACKWARD:
            bt_send_cmd("AT+BACKWARD");
            break;

        case BT_MUSIC_CMD_REPEAT:
            bt_send_cmd("AT+REPEAT");
            break;

        default:
            break;
    }
  
}

const char* hcn_bt_get_mac_addr() {
    extern const char *carlink_get_bt_mac();
    return carlink_get_bt_mac();
}

const char* hcn_bt_get_ble_name() {
    static char name[32] = {0};
    extern bool carlink_ble_mac_addr_is_ready();
     if (carlink_ble_mac_addr_is_ready()) {
        return g_bt_data.bleName;
    } else {
        snprintf(name, sizeof(name), "%s-NONE", HCN_CUSTOMER_NAME);
        return name;
    }
}

const char* hcn_bt_get_ble_mac_addr() {
    extern const char *carlink_get_ble_mac();
    return carlink_get_ble_mac();
}

const char* hcn_bt_get_name() {
    static char name[32] = {0};

    extern bool carlink_ble_mac_addr_is_ready();
    if (carlink_ble_mac_addr_is_ready()) {
        return g_bt_data.btDevName;
    } else {
        snprintf(name, sizeof(name), "%s-NONE", HCN_CUSTOMER_NAME);
        return name;
    }
}

#if  0
static void disconnect_all_remote_bt_dev(void) {
    bt_send_cmd("AT+DSCA");
}
#endif

const char *hcn_get_bt_version(void) {
    return g_bt_version;
}

static void clean_bt_phone_book(void) {
    g_pb_count = 0;
    hcn_log_info("\r\nClean phone book!\r\n");
    if (g_bt_data.btBookCount > 0) {
        g_bt_data.btBookCount = 0;
        if (bt_phonebook) {
            vPortFree(bt_phonebook);
            bt_phonebook = NULL;
        }

        if (get_hcn_callback() && get_hcn_callback()->onHcnBtChange) {
            get_hcn_callback()->onHcnBtChange(BT_BOOK_COUNT, 
                                    (uint32_t)g_bt_data.btBookCount);
        }
    }
}

static void clean_bt_data_info(void) {
    if (strlen(g_bt_data.btDevPin) > 0) {
        memset(g_bt_data.btDevPin, 0, sizeof(g_bt_data.btDevPin));
    }

    if (strlen(g_bt_data.btHfpAddr) > 0) {
        memset(g_bt_data.btHfpAddr, 0, sizeof(g_bt_data.btHfpAddr));
    }

    if (strlen(g_bt_data.btConnectDevName) > 0) {
        memset(g_bt_data.btConnectDevName, 0, sizeof(g_bt_data.btConnectDevName));
    }

    g_bt_data.btBatteryLevel = 0;
    g_bt_data.btSignal = 0;
    memset(g_bt_own_number, 0, sizeof(g_bt_own_number));  /* 断连清缓存, 重连重查 */

    memset(music_info.lyrics, 0, sizeof(music_info.lyrics));
    memset(music_info.artist, 0, sizeof(music_info.artist));
    memset(music_info.album, 0, sizeof(music_info.album));  
}

static void find_name_contact(char *call1, char *call2) {
    if (call1 && (strcmp(g_bt_call.btCallNumber1, call1) != 0)) {
        ///< 如果号码有变化，遍历电话本，查看是否有匹配的号码，查找到联系人
        if (bt_phonebook && (g_bt_data.btPbState != PB_STATE_DOWNDING)) {
            for (int i = 0; i < g_bt_data.btBookCount; i++) {
                if (strcmp(bt_phonebook[i].number, call1) == 0) {
                    memset(g_bt_call.btCallPerson1, 0, \
                            sizeof(g_bt_call.btCallPerson1));
                    strcpy(g_bt_call.btCallPerson1, bt_phonebook[i].name);
                    break;
                }
            }
        }

        memset(g_bt_call.btCallNumber1, 0, \
                            sizeof(g_bt_call.btCallNumber1));
        strncpy(g_bt_call.btCallNumber1, call1, 
                strlen(call1) < TEXT_PARAM_LEN ? \
                strlen(call1) : TEXT_PARAM_LEN - 1);
    }

    if (call2 && (strcmp(g_bt_call.btCallNumber1, call2) != 0)) {
        ///< 如果号码有变化，遍历电话本，查看是否有匹配的号码，查找到联系人
        if (bt_phonebook && (g_bt_data.btPbState != PB_STATE_DOWNDING)) {
            for (int i = 0; i < g_bt_data.btBookCount; i++) {
                if (strcmp(bt_phonebook[i].number, call2) == 0) {
                    memset(g_bt_call.btCallPerson2, 0, \
                            sizeof(g_bt_call.btCallPerson2));
                    strcpy(g_bt_call.btCallPerson2, bt_phonebook[i].name);
                    break;
                }
            }
        }

        memset(g_bt_call.btCallNumber2, 0, \
                sizeof(g_bt_call.btCallNumber2));
        strncpy(g_bt_call.btCallNumber2, call2, 
                strlen(call2) < TEXT_PARAM_LEN ? \
                strlen(call2) : TEXT_PARAM_LEN - 1);
    }
}

static void on_bt_dev_state_change(const char *state_str) {
    if (state_str == NULL) {
        hcn_log_error("\r\nbt state_str is NULL!\r\n");
        return;
    }

    int dev_state = atoi(state_str);
    g_bt_data.btDevState = dev_state;

    if (get_hcn_callback() && get_hcn_callback()->onHcnBtChange) {
            get_hcn_callback()->onHcnBtChange(BT_DEVICE_STATE, 
                                    g_bt_data.btDevState);
    }

    hcn_log_info("bt device state change:%d\r\n", dev_state);
}

static void on_phone_book_num(int count) {
    ///< +PBCNT 解析电话本条目数，count是条目数，一个条目下面可能有多个子条目，加上50
    int pb_count = count + 50;
    if (pb_count > BT_PHONE_BOOK_MAX_NUM) {
        pb_count = BT_PHONE_BOOK_MAX_NUM;
    }

    g_bt_data.btBookCount = 0;

    hcn_log_info("\r\npbcnt:%d, pb_count:%d\r\n", count, pb_count);
    if (pb_count != g_pb_count) {
        if (bt_phonebook) {
            vPortFree(bt_phonebook); 
            bt_phonebook = NULL;
        }

        g_pb_count = pb_count;
        bt_phonebook = pvPortMalloc(sizeof(bt_phone_book_t)*g_pb_count);
        if (bt_phonebook == NULL) {
            hcn_log_error("\r\npvPortMalloc phone book num failed!\r\n");
            return;
        }
    }

    if (bt_phonebook) {
        memset(bt_phonebook, 0, sizeof(bt_phone_book_t) * g_pb_count);
    }
}

static void on_phone_book_proc(char (*data)[TEXT_PARAM_LEN], int param_count) {
    if (param_count > 1 && g_bt_data.btConnected) {
        if (strcmp(data[0], "E") == 0) {
            if (get_hcn_callback() && get_hcn_callback()->onHcnBtChange) {
                get_hcn_callback()->onHcnBtChange(BT_BOOK_COUNT, 
                                        (uint32_t)g_bt_data.btBookCount);
            }
            hcn_log_info("\r\n bt phone book num:%d\r\n", g_bt_data.btBookCount);
            return;
        }

        ///< 保存电话本
        if (g_bt_data.btBookCount < g_pb_count) {
            if (bt_phonebook) {
                strncpy(bt_phonebook[g_bt_data.btBookCount].name, data[1], 
                        strlen(data[1]) < TEXT_PARAM_LEN ? \
                        strlen(data[1]) : TEXT_PARAM_LEN - 1);
                strncpy(bt_phonebook[g_bt_data.btBookCount].number, data[2], 
                        strlen(data[2]) < TEXT_PARAM_LEN ? \
                        strlen(data[2]) : TEXT_PARAM_LEN - 1);
            }
            g_bt_data.btBookCount++;
        }
    }
}

static void on_bt_hfp_state_proc(char (*state)[TEXT_PARAM_LEN], 
                                uint16_t param_count) {
    ///< +HFPSTAT= 设备地址,4,10086
    hfp_state_e hfp_state =  param_count > 1 ? atoi(state[1]) : atoi(state[0]);

    hcn_log_info("\r\nhfp state is = %d\r\n", hfp_state);

    uint8_t bt_connect = hfp_state >= CONNECTED ? 1 : 0;
    if (bt_connect != g_bt_data.btConnected) {
        g_bt_data.btConnected = bt_connect;

        if (get_hcn_callback() && get_hcn_callback()->onHcnBtChange) {
            get_hcn_callback()->onHcnBtChange(BT_CONNECTED_CHANGE, 
                                    (uint32_t)g_bt_data.btConnected);
        }

        if (bt_connect) {
            ///< 蓝牙连接成功以后，开始下载电话本
            hcn_bt_download_book();
        } else {
            if (g_bt_data.btBookCount > 0) {
                clean_bt_phone_book();
            }
            
            clean_bt_data_info();

            if (audio_ctrl.amp_enabled) {
                audio_ctrl.amp_enabled = false;
#ifndef HCN_AUDIO_MANAGE_ENABLE
                stop_audio_timer();
                hcn_log_info("BT disconnect, will stop audio..\r\n");
                stop_audio();
#endif
            }
        }
    }
    
    if (g_bt_call.btHfpState != hfp_state) {
        if ((hfp_state <= CONNECTED) && (g_bt_call.btHfpState > CONNECTED)) {
            g_bt_call.btHfpState = hfp_state;
            memset(g_bt_call.btCallNumber1, 0, sizeof(g_bt_call.btCallNumber1));
            memset(g_bt_call.btCallPerson1, 0, sizeof(g_bt_call.btCallPerson1));
        }

        ///< 微信电话判定(2026-11-23): 安卓=微信合成号含 000000; 苹果=号码字段为
        ///< 本机号码(+HFPNUM 缓存, iOS CallKit 将 VoIP 通话映射为本机号, 来电/
        ///< 去电均显示本机号码). 微信电话: 状态照常推进, 联系人名称显示"未知",
        ///< 不显示号码; 非微信电话走原逻辑(查电话本, 显示号码+联系人).
        ///< 注意: 挂断帧(params=1, 无号码字段)两判据都不命中, 走原逻辑更新状态
        {
            int is_wechat = 0;
            if (strstr(state[2], "000000")) {
                is_wechat = 1;
            } else if (param_count > 2 && g_bt_own_number[0] != 0 &&
                       strstr(state[2], g_bt_own_number)) {
                /* 通话号码带 '+' 前缀(+86xxx)而本机号无, 用包含匹配 */
                is_wechat = 1;
            }

            if (is_wechat) {
                g_bt_call.btHfpState = hfp_state;
                memset(g_bt_call.btCallNumber1, 0,
                        sizeof(g_bt_call.btCallNumber1));
                memset(g_bt_call.btCallPerson1, 0,
                        sizeof(g_bt_call.btCallPerson1));
                /* 联系人留空: phone_view 按 phone_unknown 词条显示"未知/Unknown" */
            } else {
                g_bt_call.btHfpState = hfp_state;
                if (param_count > 3) {
                    ///< 三方通话，解析电话号码
                    find_name_contact(state[1], state[2]);
                } else if (param_count > 2) {
                    ///< 通话，解析号码
                    find_name_contact(state[2], NULL);
                }
            }
        }

        if (get_hcn_callback() && get_hcn_callback()->onHcnBtChange) {
            get_hcn_callback()->onHcnBtChange(BT_CALL_STATE, 
                                    g_bt_call.btHfpState);
        }
    }
} 

static void on_cur_music_play_state(char *param_str) {
    if (param_str) {
        char* token;
        int numbers[3] = {0};
        int count = 0;
        
        ///< 使用strtok分割字符串
        token = strtok(param_str, ",");
        while (token != NULL && count < 3) {
            numbers[count++] = atoi(token);
            token = strtok(NULL, ",");
        }

        music_info.music.cur_track_state = numbers[0];
        music_info.music.cur_time_music_play = (uint16_t)numbers[1];
        music_info.music.music_total_time = (uint16_t)numbers[2];
        hcn_log_info("cur music info, state:%d, cur times = %d, total time = %d\r\n", music_info.music.cur_track_state,
        music_info.music.cur_time_music_play, music_info.music.music_total_time);
    }
}

static void on_music_play_mode(char *param_str) {
    if (param_str) {
        char* token;
        int numbers[2] = {0};
        int count = 0;
        
        ///< 使用strtok分割字符串
        token = strtok(param_str, ",");
        while (token != NULL && count < 2) {
            numbers[count++] = atoi(token);
            token = strtok(NULL, ",");
        }

        hcn_log_info("repeat_mode:%d; single_repeat_mode:%d\r\n", numbers[0], numbers[1]);
    }
}

static void on_music_tracks_info(char (*state)[TEXT_PARAM_LEN], 
                                uint16_t param_count) {
     if (state && param_count > 1) {
        memset(music_info.lyrics, 0, sizeof(music_info.lyrics));
        memset(music_info.artist, 0, sizeof(music_info.artist));
        memset(music_info.album, 0, sizeof(music_info.album));

        snprintf(music_info.lyrics, 
                sizeof(music_info.lyrics), "%s", state[0]);
        snprintf(music_info.artist, 
                sizeof(music_info.artist), "%s", state[1]); 
        if (param_count > 2) {
            snprintf(music_info.album, 
                sizeof(music_info.album), "%s", state[2]); 
        }
#if 1
        hcn_log_info("music_info.lyrics:%s\r\n", music_info.lyrics);
        hcn_log_info("music_info.artist:%s\r\n", music_info.artist);
        hcn_log_info("music_info.album:%s\r\n", music_info.album);    
#endif
     }                               
}

static void on_update_uuid(char *uuid_str) {
    char uuid_temp[20] = {0};
    bool is_save = true;

    if (get_hcn_usr_param(HCN_PARAM_EC_UUID, uuid_temp)) {
        uint8_t uuid_len = strlen(uuid_temp);
        uint8_t uuid_size = sizeof(uuid_temp);
        if (uuid_len < uuid_size) { 
            ///< 原先UUID是0,0xFF等无效值，需要保存新的UUID
            for (int i = uuid_len; i < uuid_size; i++) {
                if (uuid_temp[i] == 0xFF || ((uuid_temp[i] == 0x00) && (i == 0))) {
                    is_save = false;
                    break;
                }
            }

            for (int j = 0; j < uuid_len; j++) {
                if (!((uuid_temp[j] >= '0' && uuid_temp[j] <= '9') || 
                    (uuid_temp[j] >= 'A' && uuid_temp[j] <= 'Z'))) {
                    is_save = false;
                    break;    
                }    
            }
        } else {
            is_save = false;
        }

        if (!is_save || (strncmp(uuid_temp, UUID_HEAD, strlen(UUID_HEAD)) != 0)
            || strlen(uuid_temp) != (strlen(uuid_str) + strlen(UUID_HEAD))) {
            memset(uuid_temp, 0, sizeof(uuid_temp));
            snprintf(uuid_temp, sizeof(uuid_temp), "%s%s", UUID_HEAD, uuid_str);
            if (set_hcn_usr_param(HCN_PARAM_EC_UUID, uuid_temp)) {
                hcn_log_info("Set new uuid:%s\r\n", uuid_temp);
            } else {
                hcn_log_error("Set uuid param failed!\r\n");
            }
        }
    } else {
        hcn_log_error("Get uuid param failed!\r\n");
    }
}

static void on_bt_update_addr(char *addr_str) {
    if (addr_str) {
        uint8_t len = strlen(addr_str) < 12 ? strlen(addr_str) : 12;
        memcpy(g_bt_data.btMacAddr, addr_str, len);
        if (strlen(g_bt_data.btMacAddr) > 0 && !is_get_mac_addr) {
            is_get_mac_addr = true;
            on_update_uuid(g_bt_data.btMacAddr);
        }
    }
}

/* 取字符串中下一个十进制整数并推进指针; 无数字返回 -1 (蓝牙时间解析用) */
static int bt_parse_next_int(const char **pp) {
    const char *p = *pp;

    while (*p != '\0' && (*p < '0' || *p > '9')) {
        p++;
    }
    if (*p == '\0') {
        return -1;
    }
    int val = atoi(p);
    while (*p >= '0' && *p <= '9') {
        p++;
    }
    *pp = p;
    return val;
}

static void on_bt_str_parse(char *at_str) {
    if (at_str == NULL) {
        hcn_log_error("\r\nbt at_str is NULL!\r\n");
        return;
    }

    ///< 无对应回复格式的AT指令直接丢弃
    if (strchr(at_str, '=') == NULL) {
        hcn_log_error("\r\nbt at_str format error!\r\n");
        return;
    }

#ifdef BT_STR_DEBUG
    hcn_log_info("bt str:%s", at_str);
#endif

    char prama_data[UART_BT_MSG_MAX_LEN] = {0};
    char cmd_str[20] = {0};

    strcpy(prama_data, strchr(at_str, '=') + 1);
    int pos = strchr(at_str, '=') - (strchr(at_str, '+'));

    char *temp_data = strchr(at_str, '+');
    if (substring(cmd_str, temp_data, 0, pos) == NULL) {
        hcn_log_error("\r\nbt substring cmd_str failed!\r\n");
        return;
    }

#if 0
    printf("\r\npos:%d, cmd_str:%s, prama_data:%s\r\n", pos, cmd_str, prama_data);
#endif    
    if (strstr(cmd_str, "+PAGE")) {
        g_bt_data.btSwitchState = (uint8_t)atoi(prama_data);
        hcn_log_info("\r\nbt switch state:%d\r\n", g_bt_data.btSwitchState);

        if (get_hcn_callback() && get_hcn_callback()->onHcnBtChange) {
            get_hcn_callback()->onHcnBtChange(BT_SWTICH_CHANGE, 
                                    (uint32_t) g_bt_data.btSwitchState);
        }

        if (g_bt_data.btSwitchState == 0) {
            if (g_bt_data.btConnected == 1) {
                //disconnect_all_remote_bt_dev();
                hcn_log_info("disconnect remote bt dev!\r\n");
                ///< 断开所以蓝牙连接
                memset(music_info.lyrics, 0, sizeof(music_info.lyrics));
                memset(music_info.artist, 0, sizeof(music_info.artist));
                memset(music_info.album, 0, sizeof(music_info.album));
                if (strlen(g_bt_data.btConnectDevName) > 0) {
                    memset(g_bt_data.btConnectDevName, 0, sizeof(g_bt_data.btConnectDevName));
                }

                if (get_hcn_callback() && get_hcn_callback()->onHcnBtChange) {
                    get_hcn_callback()->onHcnBtChange(BT_CONNECTED_REMOTE_DEV, 0);
                }
            }
        }
    }  else if (strstr(cmd_str, "+ADDR")){
        on_bt_update_addr(prama_data);
    } else if (strstr(cmd_str, "+DEVSTAT")) {
        on_bt_dev_state_change(prama_data);
    } else if (strstr(cmd_str, "+PBCNT")) {
        on_phone_book_num(atoi(prama_data));
    } else if (strstr(cmd_str, "+PWRSTAT")) {
        g_bt_data.btPowerState = (uint8_t)atoi(prama_data);
    } else if (strstr(cmd_str, "+PIN")) {
        memcpy(g_bt_data.btDevPin, prama_data, strlen(prama_data)\
         < TEXT_PARAM_LEN ? strlen(prama_data) : TEXT_PARAM_LEN);
    } else if (strstr(cmd_str, "+HFPSIG")) {
        int signal =  atoi(prama_data);
        if (signal >= 0 && signal <= 5 && g_bt_data.btSignal != signal) {
            g_bt_data.btSignal = signal;
            if (get_hcn_callback() && get_hcn_callback()->onHcnBtChange) {
                get_hcn_callback()->onHcnBtChange(BT_SIGNAL_CHANGE, 
                                        (uint8_t)g_bt_data.btSignal);
            }       
        }
    } else if (strstr(cmd_str, "+HFPBATT")) {
        int battery = atoi(prama_data);
        if (battery >= 0 && battery <= 5 && 
            g_bt_data.btBatteryLevel != battery) {
            g_bt_data.btBatteryLevel = battery; 

            if (get_hcn_callback() && get_hcn_callback()->onHcnBtChange) {
                get_hcn_callback()->onHcnBtChange(BT_BATTERY_CHANGE, 
                                        (uint8_t)g_bt_data.btBatteryLevel);
            }          
        }
    } else if (strstr(cmd_str, "+HFPIBR")) {
        g_bt_data.btHfpIBR = (uint8_t)atoi(prama_data);
    } else if (strstr(cmd_str, "+HFPAUDIO")) {
        uint8_t audio_state = atoi(prama_data);
    } else if (strstr(cmd_str, "+A2DPSTAT")) {
        g_bt_data.btA2dpState = (uint8_t)atoi(prama_data);
    } else if (strstr(cmd_str, "+PBSTAT")) {
        g_bt_data.btPbState = (uint8_t)atoi(prama_data);
        if (get_hcn_callback() && get_hcn_callback()->onHcnBtChange) {
            get_hcn_callback()->onHcnBtChange(BT_BOOK_STATE, 
                                    (uint8_t) g_bt_data.btPbState);
        }  
    } else if (strstr(cmd_str, "+PLAYSTAT")) {
        music_info.play_state = atoi(prama_data);
        hcn_log_info("\r\naudio paly state:%d\r\n", music_info.play_state);
        if (music_info.play_state == BT_MUSIC_PLAY_STATE_PLAYING) {
#ifndef HCN_AUDIO_MANAGE_ENABLE
            open_audio();

#endif
        } else if (music_info.play_state == \
                    BT_MUSIC_PLAY_STATE_PAUSED) {

#ifndef HCN_AUDIO_MANAGE_ENABLE
            start_audio_timer();         
#endif
        }
    }  else if (strstr(cmd_str, "+COVERART")) {
        int cover_state = atoi(prama_data);
        hcn_log_info("+COVERART state:%d\r\n", cover_state);
        hcn_parse_avrcp_abulm_cover(&music_info.song_art_cover, cover_state);
    } else if (strstr(cmd_str, "+TRACKSTAT")) {
        on_cur_music_play_state(prama_data);
    } else if (strstr(cmd_str, "+PLAYMODE")) {
        on_music_play_mode(prama_data);
    } else if (strstr(cmd_str, "+PHONETIME")) {
        /* 蓝牙时间同步: +PHONETIME="YY/MM/DD, HH:MM:SS"
         * 解析后走 set_os_date_time: HCN_UART_COMM_ENABLE 下即发 MCU(0x8001 BCD),
         * 否则写 SoC 本地 RTC(与 carlink EC_queryTime 同路) */
        const char *pt = prama_data;
        int year2 = bt_parse_next_int(&pt);
        int mon = bt_parse_next_int(&pt);
        int day = bt_parse_next_int(&pt);
        int hour = bt_parse_next_int(&pt);
        int min = bt_parse_next_int(&pt);
        int sec = bt_parse_next_int(&pt);
        if (year2 < 0 || year2 > 99 || mon < 1 || mon > 12 ||
            day < 1 || day > 31 || hour < 0 || hour > 23 ||
            min < 0 || min > 59 || sec < 0 || sec > 59) {
            hcn_log_error("+PHONETIME invalid: %s\r\n", prama_data);
        } else {
            SystemTime_t sys_time;
            memset(&sys_time, 0, sizeof(sys_time));
            sys_time.tm_year = 2000 + year2;  /* 模组下发两位年; 口径同 carlink: 全年 */
            sys_time.tm_mon = mon;            /* 1-based, 与 send_mcu_set_time BCD 直转一致 */
            sys_time.tm_mday = day;
            sys_time.tm_hour = hour;
            sys_time.tm_min = min;
            sys_time.tm_sec = sec;
            hcn_log_info("phone time set: %04d/%02d/%02d %02d:%02d:%02d\r\n",
                         sys_time.tm_year, sys_time.tm_mon, sys_time.tm_mday,
                         sys_time.tm_hour, sys_time.tm_min, sys_time.tm_sec);
            set_os_date_time(sys_time);
        }
    } else {
        char param_array[UART_BT_PARAM_NUMBER][TEXT_PARAM_LEN] = {0};
        char delimit[2] = {0xFF, '\0'};

        uint16_t param_count = string_split(prama_data, delimit, param_array,
                                sizeof(param_array) / sizeof(param_array[0]));
        if (strstr(cmd_str, "+HFPSTAT")) {
            on_bt_hfp_state_proc(param_array, param_count);
        } else if (strstr(cmd_str, "+HFPNUM")) {
            ///< +HFPNUM=Param: HFP 手机本机号码(蓝牙连接成功后模组自动下发),
            ///< 苹果微信判定基准: 号码字段==本机号码 → 微信电话
            memset(g_bt_own_number, 0, sizeof(g_bt_own_number));
            if (param_count >= 1) {
                strncpy(g_bt_own_number, param_array[0],
                        strlen(param_array[0]) < TEXT_PARAM_LEN ? \
                        strlen(param_array[0]) : TEXT_PARAM_LEN - 1);
            }
            hcn_log_info("bt own number:%s\r\n", g_bt_own_number);
        } else if (strstr(cmd_str, "+VER")) {
            if (param_count == 1) {
                memset(g_bt_version, 0, sizeof(g_bt_version));
                snprintf(g_bt_version, sizeof(g_bt_version), "%s", param_array[0]);
            }
            bt_send_cmd("AT+ADDR");
        } else if (strstr(cmd_str, "+NAME")) {
            static bool is_firsend = true;
            hcn_log_info("\r\n bt name;%s\r\n ", param_array[0]);
            if (strstr(param_array[0], HCN_CUSTOMER_NAME)) {
                memset(g_bt_data.btDevName, 0, sizeof(g_bt_data.btDevName));
                memcpy(g_bt_data.btDevName, param_array[0], \
                strlen(param_array[0]) < TEXT_PARAM_LEN ? \
                strlen(param_array[0]) : TEXT_PARAM_LEN);
                vehicle_set_data(VEH_BT_NAME_READY, 1);
            }

            if (is_firsend) {
                is_firsend = false;
                bt_send_cmd("AT+LEADDR");
            }
        } else if (strstr(cmd_str, "+LENAME")) {
            if (strstr(param_array[0], HCN_CUSTOMER_NAME)) {
                memset(g_bt_data.bleName, 0, sizeof(g_bt_data.bleName));
                memcpy(g_bt_data.bleName, param_array[0], \
                strlen(param_array[0]) < TEXT_PARAM_LEN ? \
                strlen(param_array[0]) : TEXT_PARAM_LEN);
                hcn_log_info("\r\n bt ble name;%s\r\n ", g_bt_data.bleName);
            }
        } else if (strstr(cmd_str, "+PBDATA")) {
            on_phone_book_proc(param_array, param_count);
        } else if (strstr(cmd_str, "+HFPDEV")) {
            memset(g_bt_data.btHfpAddr, 0, sizeof(g_bt_data.btHfpAddr));
            memset(g_bt_data.btConnectDevName, 0, \
                    sizeof(g_bt_data.btConnectDevName));

            memcpy(g_bt_data.btHfpAddr, param_array[0], \
                strlen(param_array[0]) < TEXT_PARAM_LEN ? \
                strlen(param_array[0]) : TEXT_PARAM_LEN);
            memcpy(g_bt_data.btConnectDevName, param_array[1], \
                strlen(param_array[1]) < BT_CONNECT_DEV_NAME_LEN ? \
                strlen(param_array[1]) : BT_CONNECT_DEV_NAME_LEN);
            hcn_log_info("connect dev name:%s\r\n", g_bt_data.btConnectDevName); 
            if (strlen(g_bt_data.btConnectDevName) > 0) {
                if (get_hcn_callback() && get_hcn_callback()->onHcnBtChange) {
                    get_hcn_callback()->onHcnBtChange(BT_CONNECTED_REMOTE_DEV, 1);
                }
            } 
        } else if (strstr(cmd_str, "+TRACKINFO")) {
            if (param_count >= 1) {
                if (strstr(param_array[0], "Not Provided")) {
                    hcn_log_info("Exit music App or not open APP!\r\n");
                }
                on_music_tracks_info(param_array, param_count);
            }
        } 
     }
}

static void bt_msg_parse_task(void *param) {
    char *bt_msg;

    for (;;) {
        if (xQueueReceive(bt_task_queue, &bt_msg, portMAX_DELAY) != pdPASS) {
            hcn_log_error("\r\nbt_msg_parse_task xQueueReceive failed!\r\n");
            continue;
        }

        on_bt_str_parse(bt_msg);
        vPortFree(bt_msg);
        vTaskDelay(pdMS_TO_TICKS(1));
    }
}

int bt_msg_task_add(char *bt_msg, uint16_t len) {
    if (bt_task_queue == NULL) {
        hcn_log_error("bt task queue is NULL!\n");
        return -1;
    }

    char *msg = pvPortMalloc(len + 1);
    if (msg == NULL) {
        hcn_log_error("pvPortMalloc bt msg failed!\n");
        return -1;
    }

    memset(msg, 0, len + 1);
    memcpy(msg, bt_msg, len);
    msg[len] = '\0';

    if (xQueueSend(bt_task_queue, &msg, pdMS_TO_TICKS(100)) != pdPASS) {
        hcn_log_error("bt_msg_task_add xQueueSend failed!\n");
        vPortFree(msg);
        return -1;
    }

    return 0;
}

int bt_module_init(void) {
    if (bt_task_queue) {
        hcn_log_info("bt module has initialized");
        return 0;
    }

    if (bt_task_queue == NULL) {
        bt_task_queue = xQueueCreate(BT_TASK_QUEUE_LENGTH, sizeof(char*));
        if (bt_task_queue == NULL) {
            hcn_log_error("Failed to create BT task queue");
            return -1;
        }
    }

    if (xTaskCreate(bt_msg_parse_task, "bt_msg_parse_task", 
                    configMINIMAL_STACK_SIZE * 6, NULL, 
                    configMAX_PRIORITIES / 2, NULL) != pdPASS) {
        vQueueDelete(bt_task_queue);
        bt_task_queue = NULL;

        hcn_log_error("Failed to create BT message task\n");
        return -1;
    }
    
    hcn_log_info("\r\nbt module init ok!\r\n");

    return 0;
}