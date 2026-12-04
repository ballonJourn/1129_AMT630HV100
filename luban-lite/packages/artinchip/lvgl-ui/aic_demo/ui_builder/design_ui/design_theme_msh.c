/* msh 命令 hmi_theme：串口里切白天 / 黑夜 / 自动主题（FR-018），光感没接好或还没标定时也能验证界面。
 *   hmi_theme day | night | auto     设置用户选项（和设置页「显示」同一个参数，掉电保存）
 *   hmi_theme                        查看：用户选项 / 实际生效 / 当前主题
 * 自动时的白天 / 黑夜由 mw/display_mode 的光感线程（PSADC AUX7）算出，UI 每 200ms 读一次中间层，变了就重建当前页。
 * 本文件只在板子上编译（sim 用脚本动作 THEME= / LIGHT=）。 */
#include <rtthread.h>
#include <rtdevice.h>
#include "design_theme.h"
#include "vehicle_argument.h"

static void hmi_theme_cmd(int argc, char **argv)
{
    uint8_t mode;

    if (argc >= 2) {
        if (design_theme_parse(argv[1], &mode) != 0) {
            rt_kprintf("usage: hmi_theme <day|night|auto>\n");
            return;
        }
        vehicle_set_param_display(mode);
    }
    rt_kprintf("hmi_theme: option=%s actual=%s\n",
               design_theme_mode_name(vehicle_get_param_display()),
               design_theme_mode_name(vehicle_get_cur_display_mode()));
}
MSH_CMD_EXPORT_ALIAS(hmi_theme_cmd, hmi_theme, switch UI theme: hmi_theme <day|night|auto>);
