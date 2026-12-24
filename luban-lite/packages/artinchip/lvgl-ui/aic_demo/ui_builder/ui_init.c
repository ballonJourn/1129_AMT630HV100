#include "ui_init.h"
#include "aic_ui.h"
#include "custom/custom.h"
#include "logic.h"
#include "design_page.h"
#include "boot_animation.h"
#include "battery_module.h"
#include "dev_state.h"

#if !defined(AIC_STARTUP_UI_SHOW)
void boot_animation_preload_cb(void)
{
    design_nav_preload();
    boot_recovery_timer_start();
}

void boot_animation_finish_cb(void)
{
    set_boot_animation_status(ANIMATION_STATE_END);
    design_nav_show_preloaded();
    custom_init();
}
#endif

void ui_init(void)
{
#if MW_BATTERY_MODULE_ENABLE
    if (battery_is_voltage_protected()) {
        battery_protect_screen_off();
        return;
    }
#endif

    aic_font_list_init();

#if defined(AIC_STARTUP_UI_SHOW)
    design_nav_start();
    boot_recovery_timer_start();
    set_boot_animation_status(ANIMATION_STATE_END);
    custom_init();
#else
    boot_animation_init();
#endif
}
