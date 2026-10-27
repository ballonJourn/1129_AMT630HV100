// src/view/home_view/music_view.c — 左面板音乐页

// 字段映射沿用旧蓝牙逻辑：artist 字段实为"艺术家/歌曲名"，当歌曲名行显示。
#include "music_view.h"
#include "awtk.h"
#include "proxy/bluetooth_data.h"
#include "MVVM/model/bt_model.h"
#include "MVVM/core/binding.h"

static widget_t* s_title = NULL;    // lp_music_title  歌名行(实际取 artist 字段)
static widget_t* s_artist = NULL;   // lp_music_artist 歌手行(实际取 album 字段)
static widget_t* s_cover = NULL;    // lp_music_cover  封面图(可见性跟连接态)
static widget_t* s_play = NULL;     // lp_music_play   播放/暂停图标
static widget_t* s_bar = NULL;      // lp_music_bar    音乐进度条(0-100，按播放秒数换算)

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
    return bt_model_music_play_toggle();
}

/* 播放/暂停图标：normal+pressed+focused 三态一起切（本 SDK pressed 不继承 normal 的内联 icon*/
static void refresh_play_icon(bool_t playing) {
    if (s_play == NULL) return;
    widget_set_style_str(s_play, "normal:icon", playing ? "icon_pause_n" : "icon_play_n");
    widget_set_style_str(s_play, "pressed:icon", playing ? "icon_pause_p" : "icon_play_p");
    widget_set_style_str(s_play, "focused:icon", playing ? "icon_pause_p" : "icon_play_p");
}

/* bt_model 快照变化回调（500ms 轮询 diff 驱动，视图零轮询） */
static void on_bt_model_change(void* ctx, const void* value) {
    const bt_model_t* m = (const bt_model_t*)value;
    const char* txt = NULL;
    (void)ctx;
    if (m == NULL) return;

    /* 歌名行：song_title(artist 字段当歌名用)，空则回退 tr(music_none) */
    if (s_title != NULL) {
        if (m->song_title[0] != 0) {
            txt = m->song_title;
        } else {
            txt = locale_info_tr(locale_info(), "music_none");
        }
        widget_set_text_utf8(s_title, (txt != NULL) ? txt : "music_none");
    }

    /* 歌词：song_lyrics(lyrics 字段)，空则占位 -- */
    if (s_artist != NULL) {
        if (m->song_lyrics[0] != 0) {
            widget_set_text_utf8(s_artist, m->song_lyrics);
        } else {
            widget_set_text_utf8(s_artist, "--");
        }
    }

    refresh_play_icon(m->music_playing);

    /* 进度条：elapsed/total 换算百分比（total=0 或越界按 0 处理；total 兜底防除零）。
     * 播放中 elapsed 每秒递增 → bt_model 1Hz diff emit 驱动本回调走格 */
    if (s_bar != NULL) {
        uint32_t percent = 0;
        if (m->song_total_s > 0 && m->song_elapsed_s > 0) {
            uint32_t e = (m->song_elapsed_s <= m->song_total_s) ? m->song_elapsed_s
                                                                : m->song_total_s;
            percent = (e * 100) / m->song_total_s;
        }
        if ((int32_t)percent != (int32_t)widget_get_value(s_bar)) {
            widget_set_prop_int(s_bar, WIDGET_PROP_VALUE, (int32_t)percent);
        }
    }

    if (s_cover != NULL) {
        // widget_set_visible(s_cover, m->connected, FALSE);
    }
}

ret_t music_view_init(widget_t* win) {
    widget_t* prev = NULL;
    widget_t* next = NULL;
    return_value_if_fail(win != NULL, RET_BAD_PARAMS);

    s_title = widget_lookup(win, "lp_music_title", TRUE);
    s_artist = widget_lookup(win, "lp_music_artist", TRUE);
    s_cover = widget_lookup(win, "lp_music_cover", TRUE);
    s_play = widget_lookup(win, "lp_music_play", TRUE);
    s_bar = widget_lookup(win, "lp_music_bar", TRUE);

    prev = widget_lookup(win, "lp_music_prev", TRUE);
    next = widget_lookup(win, "lp_music_next", TRUE);
    MVVM_BIND_CLICK(prev, on_prev, NULL);
    MVVM_BIND_CLICK(s_play, on_play, NULL);
    MVVM_BIND_CLICK(next, on_next, NULL);

    MVVM_BIND(win, bt_model_get_emitter(), on_bt_model_change);
    on_bt_model_change(NULL, bt_model_get_data());
    return RET_OK;
}

ret_t music_view_deinit(void) {
    /* 全部置 NULL：定时器随窗口销毁自动移除，这里防迟到回调访问已销毁控件 */
    s_title = NULL;
    s_artist = NULL;
    s_cover = NULL;
    s_play = NULL;
    s_bar = NULL;
    return RET_OK;
}
