// src/view/home_view/music_view.h — 左面板音乐页（蓝牙音乐：拉模型 500ms 轮询）
#ifndef HOME_MUSIC_VIEW_H
#define HOME_MUSIC_VIEW_H

#include "awtk.h"

BEGIN_C_DECLS

ret_t music_view_init(widget_t* win);
ret_t music_view_deinit(void);

END_C_DECLS
#endif
