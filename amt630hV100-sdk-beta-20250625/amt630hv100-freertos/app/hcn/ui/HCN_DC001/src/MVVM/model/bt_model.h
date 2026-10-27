// src/MVVM/model/bt_model.h — 蓝牙数据模型（本机名/对方设备名/连接态/总开关/通话态）

// 与 dashboard_model 同一套 MVVM 模式。
#ifndef BT_MODEL_H
#define BT_MODEL_H

#include "MVVM/core/emitter.h"
#include <stdbool.h>
#include <stdint.h>

BEGIN_C_DECLS

#define BT_NAME_LEN 48   /* 蓝牙名缓冲（本机/对方/通话联系人，含 NUL） */

/* 蓝牙快照：设置页蓝牙卡 + 左面板电话页展示用 */
typedef struct {
    bool_t connected;         /* 有对方设备连接 */
    bool_t switch_on;         /* 蓝牙总开关：直取持久化参数 HCN_PARAM_BT_SWITCH（底层每次回报会回写） */
    bool_t incoming;          /* 来电中（HFP == INCOMING_CALL，来电视图） */
    bool_t in_call;           /* 通话中（HFP >= OUTGOING_CALL 且非来电：去电/通话中/三方） */
    char   local_name[BT_NAME_LEN];   /* 本机蓝牙名称（vehicle_get_bluetooth_name） */
    char   phone_name[BT_NAME_LEN];  /* 对方设备名称（vehicle_get_phone_name，未连接为空） */
    char   caller_name[BT_NAME_LEN];    /* 当前通话联系人名称（btCallPerson1，空为未提供） */
    char   caller_number[BT_NAME_LEN];  /* 当前通话号码（btCallNumber1） */
    bool_t music_playing;      /* 蓝牙音乐播放中：connected && play_state == PLAYING */
    char   song_title[BT_NAME_LEN];  /* 歌名行（bt_music_info_t.artist 字段*/
    char   song_lyrics[BT_NAME_LEN];    /* 歌词（bt_music_info_t.lyrics 字段 */
    uint16_t song_elapsed_s;   /* 音乐已播秒数（bt_music_info_t.music.cur_time_music_play） */
    uint16_t song_total_s;     /* 音乐总时长秒（bt_music_info_t.music.music_total_time） */
} bt_model_t;

ret_t bt_model_init(void);     

ret_t bt_model_music_play_toggle(void);
void  bt_model_deinit(void);
mvvm_emitter_t* bt_model_get_emitter(void);   
const bt_model_t* bt_model_get_data(void);

END_C_DECLS
#endif