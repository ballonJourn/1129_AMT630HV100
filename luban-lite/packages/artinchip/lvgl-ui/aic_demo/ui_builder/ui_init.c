/*
 * 仪表界面入口。
 * 原来：开机动画 → 创建旧主界面 → custom_init() 启动业务逻辑。
 * 现在：直接进设计稿主页 → custom_init() 启动业务逻辑（自检、定时刷新、按键、里程……全部沿用）。
 * 开机动画去掉了（旧品牌动画），但中间层仍然等 boot_animation 状态，所以这里直接置为 END。
 */
#include "ui_init.h"
#include "aic_ui.h"
#include "custom/custom.h"
#include "logic.h"
#include "design_page.h"
#include "battery_module.h"
#include "dev_state.h"

void ui_init(void)
{
    /* 高低压保护: 开机自检判定电压超限(<=7.8V 或 >=18V)时不创建 UI.
     * LVGL 线程在 INIT_LATE_APP 启动时已把面板点亮, 这里立即关掉;
     * 电压恢复后由 battery_module 复位重启, 届时再正常走整套初始化.
     * 依赖 PSADC 的 battery_module, 门控关闭时(如 PSADC 未使能)跳过检查 */
#if MW_BATTERY_MODULE_ENABLE
    if (battery_is_voltage_protected()) {
        battery_protect_screen_off();
        return;
    }
#endif

    aic_font_list_init();

    design_nav_start();                 /* 设计稿主页上屏 */
    boot_recovery_timer_start();        /* 单位 / 语言 / 里程参数恢复（200ms 轮询，完成后自删） */

    set_boot_animation_status(ANIMATION_STATE_END);   /* 没有开机动画了；CAN / carlink 在等这个状态 */
    custom_init();                      /* 业务逻辑：自检 + 定时刷新 + 按键回调 */
}
