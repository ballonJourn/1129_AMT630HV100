#include <stdlib.h>
#include <rtthread.h>
#include "usr_hal_pwm.h"
#include "app_log.h"
#include "usr_backlight.h"

#if MW_BL_PW_ENABLE

#define LEVEL_1_DUTY_VALUE (1000000)
#define LEVEL_2_DUTY_VALUE (600000)
#define LEVEL_3_DUTY_VALUE (400000)
#define LEVEL_4_DUTY_VALUE (200000)
#define LEVEL_5_DUTY_VALUE (1)
#define BREATH_BACKLIGHT_PERIOD (80)

///< 背光渐变参数: set_param 加载记忆亮度时从当前占空比平滑过渡, 避免跳变
#define BL_RAMP_STEPS         (20)
#define BL_RAMP_INTERVAL_MS   (20)

///< 调试开关: 0=关闭渐变与上电 PWM 初始化, 用于验证背光是否还会自行变化
#define BACKLIGHT_RAMP_ENABLE       (1)
#define BACKLIGHT_EARLY_INIT_ENABLE (1)

typedef struct {
    uint32_t pre_led_value;
    uint32_t cur_led_value;
    uint32_t target_led_value;
    uint32_t inc_led_value;
} breath_bl_param_t;

static uint8_t led_level = 0;
static uint8_t auto_led_level = 0;
static breath_bl_param_t auto_backlight;
#if BACKLIGHT_RAMP_ENABLE
static struct rt_semaphore bl_ramp_sem;
static rt_thread_t bl_ramp_thread = RT_NULL;

///< 背光渐变线程: 收到信号后从 cur 占空比分步过渡到 target
static void backlight_ramp_thread(void *parameter) {
    for (;;) {
        if (rt_sem_take(&bl_ramp_sem, RT_WAITING_FOREVER) != RT_EOK) {
            continue;
        }
        uint32_t target = auto_backlight.target_led_value;
        uint32_t cur = auto_backlight.cur_led_value;
        while (cur != target) {
            if (auto_backlight.target_led_value != target) {
                ///< 渐变途中目标被更新, 按新目标继续
                target = auto_backlight.target_led_value;
            }
            int32_t diff = (int32_t)target - (int32_t)cur;
            int32_t step = diff / BL_RAMP_STEPS;
            if (step == 0) {
                step = (diff > 0) ? 1 : -1;
            }
            int64_t next = (int64_t)cur + step;
            if ((step > 0 && next > (int64_t)target)
                || (step < 0 && next < (int64_t)target)) {
                cur = target;
            } else {
                cur = (uint32_t)next;
            }
            hal_pwm_config(LCD_PWM_CH, cur, PWM_BACKLIGHT_PERION);
            auto_backlight.cur_led_value = cur;
            rt_thread_mdelay(BL_RAMP_INTERVAL_MS);
        }
    }
}
#endif /* BACKLIGHT_RAMP_ENABLE */

static uint32_t get_dutu_cycle_value(uint8_t level) {
    uint32_t value = LEVEL_1_DUTY_VALUE;

    switch (level) {
        case 1:
            value = LEVEL_1_DUTY_VALUE;
            break;

        case 2:
        case 3:
            value = LEVEL_3_DUTY_VALUE;
            break;

        case 4:
        case 5:
            value = LEVEL_5_DUTY_VALUE;
            break;

        default:
            break;
    }

    return value;
}

void set_backlight_level(uint8_t level) {
    if (level != led_level) {
        if (level >= BACKLIGHT_LEVEL_1 && level <= BACKLIGHT_LEVEL_5) {
            uint32_t level_value = LEVEL_3_DUTY_VALUE;
            switch (level) {
                case 1:
                    level_value = LEVEL_1_DUTY_VALUE;
                    break;

                case 2:
                    level_value = LEVEL_2_DUTY_VALUE;
                    break;

                case 3:
                    level_value = LEVEL_3_DUTY_VALUE;
                    break;

                case 4:
                    level_value = LEVEL_4_DUTY_VALUE;
                    break;

                case 5:
                    level_value = LEVEL_5_DUTY_VALUE;
                    break;

                default:
                    break;
            }

            hal_pwm_config(LCD_PWM_CH, level_value, PWM_BACKLIGHT_PERION);
            hal_pwm_enable(LCD_PWM_CH);

            auto_backlight.target_led_value = level_value;
#if BACKLIGHT_RAMP_ENABLE
            ///< 目标亮度由渐变线程平滑过渡, 不直接跳变
            if (bl_ramp_thread) {
                rt_sem_release(&bl_ramp_sem);
            }
#else
            auto_backlight.cur_led_value = level_value;
#endif
            rt_log_info("Set pwm value:%lu\n", level_value);
            led_level = level;
        }
    }
}

uint8_t get_backlight_level(void) {
    return led_level;
}

void init_auto_backlight(uint8_t level) {
    if (auto_led_level != level) {
        uint32_t level_value = get_dutu_cycle_value(level);
        hal_pwm_config(LCD_PWM_CH, level_value, PWM_BACKLIGHT_PERION);
        hal_pwm_enable(LCD_PWM_CH);

        auto_backlight.target_led_value = level_value;
        auto_backlight.cur_led_value = level_value;
        auto_led_level = level;
    }
}

void init_backlight_pwm(void) {
    hal_pwm_config(LCD_PWM_CH, PWM_BACKLIGHT_PERION, PWM_BACKLIGHT_PERION);
    hal_pwm_enable(LCD_PWM_CH);
    ///< 记录当前占空比为 100%, 作为渐变起点(MCU 上电默认拉满背光)
    auto_backlight.cur_led_value = PWM_BACKLIGHT_PERION;
    rt_log_info("init pwm value:1000000\r\n");
}

///< 早期接管 PWM 通道: MCU 上电默认拉满背光(低有效电路 100% duty = 最暗),
///< 在 ENV 级(早于 set_param 加载)就截断全亮窗口, 参数就绪后由渐变线程平滑过渡
static int usr_backlight_early_init(void) {
#if BACKLIGHT_EARLY_INIT_ENABLE
    init_backlight_pwm();
#endif
#if BACKLIGHT_RAMP_ENABLE
    rt_sem_init(&bl_ramp_sem, "bl_ramp", 0, RT_IPC_FLAG_FIFO);
    bl_ramp_thread = rt_thread_create("bl_ramp", backlight_ramp_thread, RT_NULL,
                                      2048, 25, 10);
    if (bl_ramp_thread) {
        rt_thread_startup(bl_ramp_thread);
    } else {
        rt_log_error("create backlight ramp thread failed!\n");
    }
#endif
    return 0;
}
INIT_ENV_EXPORT(usr_backlight_early_init);

#endif
