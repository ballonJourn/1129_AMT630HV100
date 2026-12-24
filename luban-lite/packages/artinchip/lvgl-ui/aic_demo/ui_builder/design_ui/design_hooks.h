#ifndef DESIGN_HOOKS_H
#define DESIGN_HOOKS_H

#include "design_scene.h"

/* 页面的数据绑定与设置交互（页面静态布局来自 scenes/，见 tools/design_gen）。
 * 绑定方式：按设计稿里的占位文字（"100"、"TRIP:32.8km"…）或节点 id 找控件，运行时改文字。
 * 取不到有效数据的一律显示 "--"，不显示设计稿里的示例值。 */

void design_hooks_refresh_clock(const sc_inst_t *inst);
void design_hooks_show(const char *page, sc_inst_t *inst);   /* 页面刚建好 */
void design_hooks_tick(const char *page, sc_inst_t *inst);   /* 每 200ms */
void design_hooks_gauge_sweep(void);                         /* 开机自检：速度弧 + 指针扫一遍（0→满量程→当前车速） */

/* 设置里的「选项页」（语言 / 显示 / 时间 / 单位 / 亮度 / OTA）：SET 进入编辑态，上下移光标，SET 应用，BACK 放弃；
 * 音量页也走编辑态：UP 加 / DOWN 减当前一路，SET 换下一路，BACK 退出 */
/* 不需要选项态的即时动作页（蓝牙开关）：SET 直接切换；返回 true = 已处理 */
bool design_hooks_press(const char *page, sc_inst_t *inst);
bool design_hooks_has_options(const char *page);
void design_hooks_opt_enter(const char *page, sc_inst_t *inst);
void design_hooks_opt_move(const char *page, sc_inst_t *inst, int dir);
/* SET：选项页 = 应用光标项（落盘）；音量页 = 切到下一路。返回值告诉导航接下来怎么办 */
enum { DESIGN_OPT_STAY = 0, DESIGN_OPT_DONE = 1, DESIGN_OPT_OPEN_OTA = 2 };
int design_hooks_opt_apply(const char *page, sc_inst_t *inst);

#endif
