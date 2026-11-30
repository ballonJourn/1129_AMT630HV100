/*
 * Copyright (C) 2026 ArtInChip Technology Co., Ltd.
 */

#ifndef _SCREEN_TEST_H
#define _SCREEN_TEST_H

#ifdef __cplusplus
extern "C" {
#endif

/* 屏幕测试使能：
 *   1 = 上电直接进入纯色屏幕测试界面（跳过开机动画与主界面自检流程）
 *   0 = 正常开机动画 → 主界面流程 */
#ifndef SCREEN_TEST_ENABLE
#define SCREEN_TEST_ENABLE 0
#endif

#if SCREEN_TEST_ENABLE
void screen_test_init(void);
#endif

#ifdef __cplusplus
}
#endif

#endif // _SCREEN_TEST_H
