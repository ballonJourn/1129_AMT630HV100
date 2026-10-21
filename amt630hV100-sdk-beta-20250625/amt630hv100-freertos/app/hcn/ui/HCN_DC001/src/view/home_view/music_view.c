// src/view/home_view/music_view.c — 左面板音乐页
// 数据源 proxy/bluetooth_data.h 的 vehicle_get_music_data()（bt_music_info_t 实际字段：
// play_state/song_art_cover/lyrics/artist/album/music），BT 数据为拉模型，
// 沿用旧蓝牙轮询策略用 500ms 定时器轮询（win 为宿主，随窗口销毁自动移除）。
// 字段映射沿用旧蓝牙逻辑：artist 字段实为"艺术家/歌曲名"，当歌曲名行显示。
#include "music_view.h"
#include "awtk.h"
#include "proxy/bluetooth_data.h"
#include "MVVM/core/binding.h"

static widget_t* s_title = NULL;    // lp_music_title  歌名行(实际取 artist 字段)
static widget_t* s_artist = NULL;   // lp_music_artist 歌手行(实际取 album 字段)
static widget_t* s_cover = NULL;    // lp_music_cover  封面图(可见性跟连接态)
static widget_t* s_play = NULL;     // lp_music_play   播放/暂停图标

static ret_t on_prev(void* ctx, event_t* e) {
    (void)ctx;
    (void)e;
    vehicle_music_backward();
    return RET_OK;
}

static ret_t on_next(void* ctx, event_t* e) {
    (void)ctx;
    (void)e;
    vehicle_music_forward();
    return RET_OK;
}

static ret_t on_play(void* ctx, event_t* e) {
    (void)ctx;
    (void)e;
    vehicle_music_playpause();
    return RET_OK;
}

/* 播放/暂停图标：normal+pressed+focused 三态一起切（本 SDK pressed 不继承 normal 的内联 icon*/
static void refresh_play_icon(bool_t playing) {
    if (s_play == NULL) return;
    widget_set_style_str(s_play, "normal:icon", playing ? "icon_pause_n" : "icon_play_n");
    widget_set_style_str(s_play, "pressed:icon", playing ? "icon_pause_p" : "icon_play_p");
    widget_set_style_str(s_play, "focused:icon", playing ? "icon_pause_p" : "icon_play_p");
}

// 500ms 定时刷新（拉模型）
static ret_t on_timer(const timer_info_t* timer) {
    const bt_music_info_t* info = vehicle_get_music_data();
    bool_t connected = vehicle_buluetooth_is_connected();
    bool_t playing = FALSE;
    const char* txt = NULL;

    (void)timer;

    playing = connected && info != NULL && info->play_state == BT_MUSIC_PLAY_STATE_PLAYING;

    /* 歌名行 ← artist 字段（旧蓝牙逻辑把 artist 当歌曲名用），空则回退 tr(music_none) */
    if (s_title != NULL) {
        txt = NULL;
        if (info != NULL && info->artist[0] != '\0') {
            txt = info->artist;
        } else {
            txt = locale_info_tr(locale_info(), "music_none");
        }
        widget_set_text_utf8(s_title, (txt != NULL) ? txt : "music_none");
    }

    /* 歌手行 ← lyrics 字段，空则占位 "--" */
    if (s_artist != NULL) {
        if (info != NULL && info->lyrics[0] != '\0') {
            widget_set_text_utf8(s_artist, info->lyrics);
        } else {
            widget_set_text_utf8(s_artist, "--");
        }
    }

    refresh_play_icon(playing);

    if (s_cover != NULL) {
        // widget_set_visible(s_cover, connected, FALSE);
    }
    return RET_REPEAT;
}

ret_t music_view_init(widget_t* win) {
    widget_t* prev = NULL;
    widget_t* next = NULL;
    return_value_if_fail(win != NULL, RET_BAD_PARAMS);

    s_title = widget_lookup(win, "lp_music_title", TRUE);
    s_artist = widget_lookup(win, "lp_music_artist", TRUE);
    s_cover = widget_lookup(win, "lp_music_cover", TRUE);
    s_play = widget_lookup(win, "lp_music_play", TRUE);

    prev = widget_lookup(win, "lp_music_prev", TRUE);
    next = widget_lookup(win, "lp_music_next", TRUE);
    MVVM_BIND_CLICK(prev, on_prev, NULL);
    MVVM_BIND_CLICK(s_play, on_play, NULL);
    MVVM_BIND_CLICK(next, on_next, NULL);

    widget_add_timer(win, on_timer, 200);
    return RET_OK;
}

ret_t music_view_deinit(void) {
    /* 全部置 NULL：定时器随窗口销毁自动移除，这里防迟到回调访问已销毁控件 */
    s_title = NULL;
    s_artist = NULL;
    s_cover = NULL;
    s_play = NULL;
    return RET_OK;
}
