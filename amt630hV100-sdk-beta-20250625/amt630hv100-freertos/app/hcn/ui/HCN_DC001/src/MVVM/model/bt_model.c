// src/MVVM/model/bt_model.c
#include "bt_model.h"
#include "awtk.h"
#include "proxy/bluetooth_data.h"
#include "proxy/vehicle_argument.h"
#include "audio_manage/hcn_audio_manage.h"
#include "MVVM/viewModel/ui_state_vm.h"
#include <string.h>


extern int audio_priority_multimedia_switch(audio_src_e src, audio_format_t *fmt);

#define BT_MODEL_POLL_MS 200

static bool_t         g_t_init = FALSE;
static bt_model_t     g_state;
static mvvm_emitter_t g_em;
static uint32_t       g_timer_id = 0;
static bool_t         s_call_switched = FALSE;   /* 本次来电/去电已自动切电话页*/   

/* 名字同步：源串与快照不同才拷贝（NULL/空 → 空串兜底；比较仍需读源串，
 * 省的是未变化时的写入，稳态零写） */
static void sync_name(char* dst, const char* src, bool_t* changed) {
    if (src == NULL) src = "";
    if (strcmp(src, dst) != 0) {
        printf("\r\n[ui music]sync_name changed: %s\r\n", src);
        tk_strncpy(dst, src, BT_NAME_LEN - 1);
        dst[BT_NAME_LEN - 1] = '\0';
        *changed = TRUE;
    }
}

/* 总开关真值：直取持久化参数 HCN_PARAM_BT_SWITCH（每次 BT_SWTICH_CHANGE 底层都会
 * 回写并持久化，参数即真值，无需判模块就绪） */
static bool_t poll_switch_on(void) {
    return vehicle_get_param_bluetooth() ? TRUE : FALSE;
}

static ret_t on_bt_poll(const timer_info_t* info) {
    (void)info;
    bool_t changed = FALSE;
    bool_t connected = FALSE;
    bool_t switch_on = FALSE;
    bool_t incoming = FALSE;
    bool_t in_call = FALSE;
    bool_t playing = FALSE;
    uint16_t elapsed = 0;
    uint16_t total = 0;
    const bt_call_t* call = NULL;
    const bt_music_info_t* music = NULL;

    if (!g_t_init) return RET_REPEAT;

    connected = vehicle_buluetooth_is_connected();
    if (connected != g_state.connected) {
        g_state.connected = connected;
        changed = TRUE;
    }
    /* 开关同样参与 diff：只有它变化时也要 emit（否则图标不刷） */
    switch_on = poll_switch_on();
    if (switch_on != g_state.switch_on) {
        g_state.switch_on = switch_on;
        changed = TRUE;
    }

    /* 通话态采集：HFP 状态机（bt_call_t.btHfpState）——INCOMING_CALL 为来电，
     * OUTGOING_CALL 及以上（去电/通话中/三方）为非来电通话态 */
    call = vehicle_get_calling_data();
    incoming = (call != NULL && call->btHfpState == INCOMING_CALL) ? TRUE : FALSE;
    in_call = (call != NULL && call->btHfpState >= OUTGOING_CALL && !incoming) ? TRUE : FALSE;
    if (incoming != g_state.incoming) {
        g_state.incoming = incoming;
        changed = TRUE;
    }
    if (in_call != g_state.in_call) {
        g_state.in_call = in_call;
        changed = TRUE;
    }
    /* 来电/去电沿：home 自动切到电话视图—— */
    if (incoming || in_call) {
        if (!s_call_switched) {
            s_call_switched = TRUE;
            ui_state_vm_set_dock_tab(UI_DOCK_PHONE);
        }
    } else {
        s_call_switched = FALSE;
    }
    sync_name(g_state.caller_name, (call != NULL) ? call->btCallPerson1 : NULL, &changed);
    sync_name(g_state.caller_number, (call != NULL) ? call->btCallNumber1 : NULL, &changed);

    sync_name(g_state.local_name, vehicle_get_bluetooth_name(), &changed);
    sync_name(g_state.phone_name, vehicle_get_phone_name(), &changed);

    /* 蓝牙音乐信息采集：
     * playing = 连接 && play_state == PLAYING；歌名/副行取 artist/lyrics 字段，
     * 进度取 music.cur_time_music_play/music_total_time（秒，未连接清零）
    */
    music = vehicle_get_music_data();
    playing = connected && music != NULL && music->play_state == BT_MUSIC_PLAY_STATE_PLAYING;
    if (playing != g_state.music_playing) {
        g_state.music_playing = playing;
        changed = TRUE;
    }
    sync_name(g_state.song_title, (music != NULL) ? music->artist : NULL, &changed);
    sync_name(g_state.song_lyrics, (music != NULL) ? music->lyrics : NULL, &changed);

    elapsed = (connected && music != NULL) ? music->music.cur_time_music_play : 0;
    total = (connected && music != NULL) ? music->music.music_total_time : 0;
    if (elapsed != g_state.song_elapsed_s) {
        g_state.song_elapsed_s = elapsed;
        changed = TRUE;
    }
    if (total != g_state.song_total_s) {
        g_state.song_total_s = total;
        changed = TRUE;
    }

    if (changed) {
        mvvm_emitter_emit(&g_em, &g_state);
    }
    return RET_REPEAT;
}

ret_t bt_model_init(void) {
    if (g_t_init) return RET_OK;

    mvvm_emitter_init(&g_em, "bt.model");
    memset(&g_state, 0x00, sizeof(g_state));
    s_call_switched = FALSE;

    g_timer_id = timer_add(on_bt_poll, NULL, BT_MODEL_POLL_MS);
    if (g_timer_id == 0) {                  
        log_warn("bt_model: timer_add failed\n");
    }

    g_t_init = TRUE;
    // on_bt_poll(NULL);
    return RET_OK;
}

void bt_model_deinit(void) {
    if (!g_t_init) return;
    if (g_timer_id) {
        timer_remove(g_timer_id);
        g_timer_id = 0;
    }
    mvvm_emitter_deinit(&g_em);
    g_t_init = FALSE;
}

mvvm_emitter_t* bt_model_get_emitter(void) {
    return &g_em;
}

ret_t bt_model_music_play_toggle(void) {
    audio_format_t fmt = {44100, 2, 16}; /* 蓝牙音乐下行(A2DP, 44100/48000, 2ch, I2S1) */
    if (g_state.music_playing) {
        /* 播放中 -> 暂停 */
        hcn_send_music_cmd(BT_MUSIC_CMD_PAUSE);
        return RET_OK;
    }
    /* 未播放 -> 先抢/切下行源到蓝牙音乐，再让手机起播 */
    (void)audio_priority_multimedia_switch(AUDIO_SRC_BT_MUSIC, &fmt);
    hcn_send_music_cmd(BT_MUSIC_CMD_PLAY);
    return RET_OK;
}

const bt_model_t* bt_model_get_data(void) {
    return &g_state;
}