# design_ui —— MasterGo 新设计稿（1024×600，黑夜）

旧界面（ZION 主页 / 设置弹窗 / 手机互联 / 开机动画 / UIBuilder 工程 / 800×480）已经删除，这里就是界面。
**业务逻辑没有重写**：`logic/`（定时刷新、参数恢复、里程）、`selfcheck`、`button_manager`（按键防抖 / 长短按）、
`window_manager` 的接口、`pop_tip_manager`（CAN 故障弹窗）、`custom_init`、`proxy/`、`mileage_calc` 全部沿用，
只是它们原来调用的「界面接口」换了实现。

## 怎么解耦的
| 原来 | 现在 |
|---|---|
| `home_refresh_*`（逻辑层刷新主界面）| 接口名不变，`design_compat.c` 实现：值落到 `design_live`，页面按需取（`compat/` 里是旧头文件名的转发，逻辑层一行没改）|
| 速度 / 功率平滑累加器 | 原样搬到 `design_compat.c` |
| `window_manager_set_target(WINDOW_x)` | 接口不变，落点是 `design_nav_window()`；换页后 `design_nav` 回报当前窗口 |
| `button_manager` 按窗口分发到 home/menu/phone 的按键处理 | 防抖和长短按保留，分发改成 `design_nav_click()` |
| `pop_tip_manager`（故障位图、5s、优先级）| 逻辑不动，呈现层 `design_pop_tip_page.c` 重写成顶部圆角条 |
| 开机动画 → `custom_init()` | `ui_init()` 直接 `design_nav_start()` → `custom_init()`；`boot_animation` 状态直接置 END（中间层在等它）|
| 语言选项 → 系统语言 | `language_option_to_lang_type()` 搬到 `design_compat.c`（菜单只有中英文）|

## 页面与切换（`design_nav.c`）
页面环：主页 1.1 → 手机互联 1.2/1.3 → 音乐 3.1 → 设置 2.x → 车辆状态 1.4 → 回主页。
叠加页：倒车（挡位 R）1.5、行车记录仪 1.6（`vehicle_get_dvr_playing`，沿用「先开预览再切页」）。
随数据换版本：主页（来电 / 蓝牙未连接 / 驾驶模式 E·N·S）、互联（亿联连接 1.3 / 未连接 1.2）、音乐（来电 3.2 / 通话中 3.3）。

按键：UP/DOWN = 前后一页（设置列表里是上下一项）；SET = 设置→进列表、音乐→播放暂停（来电=接听）、列表里选 OTA→升级页；
BACK = 退一级；长按 SET = 挂断；HOME = 回主页。

**沿用的业务规则**：设置页打开时车速非 0 会被强制退回主页（`logic.c`）。页面环里车速非 0 时直接跳过设置标签，并在屏幕上方提示「行驶中无法进入设置」。
sim 默认车速改成了 0，要看行驶效果用网页滑块或 `SPEED=<n>`。

## 设置页交互
| 页 | 操作 |
|---|---|
| 语言 / 显示 / 时间 / 单位 / 亮度 | SET 进编辑态 → UP/DOWN 移光标 → SET 应用并 `vehicle_save_param()`；BACK 放弃 |
| 音量 | SET 进编辑态（当前一路的行框变青色）→ UP 加 / DOWN 减 → SET 换下一路（最后一路再按 SET 退出）；BACK 退出。走 `vehicle_volume_get/set` |
| 蓝牙 | SET 进编辑态（当前行框变青色）→ UP/DOWN 在「开关 / 已配对设备」间移 → SET：开关行切换并落盘，设备行连接 / 断开；BACK 退出。走 `vehicle_bt_connect/disconnect` |
| 故障信息 | 显示 BMS1/2/3、MCU 的当前故障码（一次两条，设计稿的 2×2 表），没有故障显示「无故障」；SET 进编辑态后 UP/DOWN 滚动 |
| OTA | 选 HMI 升级 → SET：`vehicle_ota_start()` 成功就进升级页（进度条 + 百分比，完成显示「升级完成」）；没有升级包的目标提示「没有可用的升级包」 |

音量、OTA 和蓝牙一样是 proxy 层的接口 + 后端注册（`vehicle_volume_register_backend()` / `vehicle_ota_register_backend()`），
界面不用改；未注册时音量显示 `--`。**音量现在接了真实后端** `proxy/vehicle_volume_audio.c`（`custom_init()` 里注册），
接中间层 `mw/audio_manage`（移植自 qiji-hmi，硬件是 `sound0` 片上 DSPK，说明见该目录 README）；三路**各自独立**（每路自己的档位）：现在只有本地提示音能发声，
导航 / 电话 / 媒体的声源还没有，接口按「每路都有声源」做好了；在音量页调某一路，会用那一路的音量响一声示例音。sim 里用假声卡（`pc_audio.c`），OTA 仍是 `pc_settings_demo.c` 的演示后端（HMI 升级 8 秒走完）。

## 现状：页面怎么来的（`tools/design_gen`）
页面不是手写坐标：`tools/design_gen` 读 MasterGo 导出的图层数据，生成每页的条目（`scenes/scene_*.c`）、字库（`fonts/`，Roboto + Noto SC 子集）和素材 PNG（`assets/image/design/a/`）。
运行时 `design_scene.c` 按条目建控件；`design_hooks.c` 按设计稿里的占位文字 / 节点 id 绑定数据。重新导出设计稿后重新运行生成器即可，流程见 `tools/design_gen/README.md`。

| 页面 | 数据绑定 |
|---|---|
| 所有页 | 车速、小计 / 总里程（随单位）、电量、状态栏时钟（逻辑层没有时间来源时显示 `--:--`）|
| 1.1 主页 | 按驾驶模式 / 蓝牙连接 / 来电选版本；来电页号码 + 归属地 |
| 1.2 / 1.3 互联 | 亿联连接选版本；设备名 |
| 1.4 车辆状态 | 9 个数据项，无效显示 `--` |
| 2.x 设置 | 见下「设置页交互」；系统版本、MCU 版本；蓝牙已配对设备 |
| 3.x 音乐 / 来电 | 歌名、歌手 · 专辑、歌词；来电号码、通话时长 |

素材没到位（`assets/image/design/a/READY` 不存在）时，页面回退到整屏参考图 `design/ref/`，车辆状态回退手写版 `design_page14.c`。
**原生、随数据变化的控件**（不是图）：音量 / 音乐 / OTA 滑条和进度条（填充条两端圆角不变，只改宽度）、蓝牙开关（SET 切换并落盘）、
速度弧（270°，进度 = 车速 / `SPEED_MAX`）、速度指针（绕仪表中心旋转）、电量格（10 格按电量亮 / 暗）。
设计稿数据里没有的面板（音量 / 蓝牙 / 系统页的行底板）按设计稿截图量出的位置补在 `tools/design_gen/decor.json`。

**功率箭头条**（主页速度表下面的 `>>>>>>`）：10 个箭头，前 N 个换成绿色，N = (功率 − `POWER_MIN`) / (`POWER_MAX` − `POWER_MIN`) × 10。

**素材**：设计稿用到的 157 个图形素材已全部是 MasterGo 导出的真图（`assets/image/design/a/`），没有替身。

## 已丢掉 / 还没接的
- 旧品牌开机动画、旧主页的仪表动画 / 自检指针扫动（`selfcheck` 逻辑还在，只是没有画面）。
- 白天 / 黑夜主题：设计稿两套都有。`design_theme.c` 把中间层的 `vehicle_get_cur_display_mode()`（自动时由 mw/display_mode 光感线程算出）翻译成主题，
  `design_nav` 每 200ms 读一次，变了重建当前页；`global_refresh_display()`（开机恢复、自动跟随）走同一条路。白天页面是 `scenes/scene_day_<页名>.c`，
  节点 id 换成了黑夜稿里对应节点的 id，`design_hooks.c` 的绑定不用改；白天缺哪一页（素材没装全）就退回黑夜版。页面底色和 hooks 用到的几个颜色见 `design_palette()`。
  串口 `hmi_theme day|night|auto` 设用户选项（同设置页「显示」，掉电保存），不带参数查看。出厂默认值是 `set_param.c` 里的 theme=0（白天）。
  **1.4 车辆状态的轮胎标签**：白天稿里左右后轮标签的位置和黑夜稿对调了（白天右上角写"左后轮"），数值节点却沿用黑夜稿的 id，
  只绑数值会出现"标签写左后轮、数据是右后轮"。现在 `design_hooks.c` 的 `k_tire_rows` 把标签、数值、数据槽位配成一行，同时写标签和数值，以数值位置为准
  （右上 = 右后轮，右下 = 左后轮，两个主题一致）；`tests/test_status_labels.py` 检查每个标签都紧贴自己的数值节点。设计稿换了、节点 id 变了，改这张表。
  已知缺口：白天稿「1.3 亿联已连接」整页是一张位图（地图、车速、电量都烤在图里），白天版没有独立图层，车速 / 电量不会随数据变。
- 故障弹窗的图标和底图（旧品牌图已删，只显示文字条）。
- 单位恒为公制；时间显示是图里的静态 15:25。

## 屏幕虚拟按键
设计稿里没有按键，触摸屏上板调试用：`custom/custom.h` 的宏 `TOUCH_SCREEN`（默认打开）在右边缘画 UP / DOWN / SET / BACK / HOME，
可收起，走实体按键同一条路径；细节和测试方法见 `tools/d211_pc_sim/README.md`。出货版本注释掉这个宏即可。

## 开发辅助
- `design_common.c`：背景渐变、状态栏、dock（真控件页用）。
- `font_design_22.c`：设计稿新增汉字（温次平均能耗前轮右后左℃）的补充字库，fallback 挂在当前语言 22 号字体后：
  `lv_font_conv --size 22 --bpp 4 --font <default.ttf> -r <码点> --format lvgl --no-compress --lv-include lvgl.h -o design_ui/font_design_22.c`
  （`default.ttf` 来自已删除的 UIBuilde_Project/resources/temps，需要时从 git 历史取）。
- 素材由 `mastergo_*.js`（MasterGo 控制台脚本）导出。

## 上板前核对（我没有板子的工具链，下面是静态核对的结论和需要你在板子上确认的）
**体积**（sim 编译产物统计）：设计稿字库 .rodata 约 642 KB（33 个「字号 + 字重 + 斜体」组合，按设计稿 textStyles 的真实字号 / 字重生成）；场景数据约 148 KB；
素材 PNG 约 160 个共约 4.9 MB（最大的是倒车 / 行车记录仪的照片背景，各 0.6~0.8 MB）。旧界面的素材（约 25 MB）已全部删除。

**LVGL 配置核对**（`lvgl_v9/lv_conf.h` + `lv_conf_custom.h`）：板子是 `LV_COLOR_DEPTH 16`；`LV_USE_QRCODE 1` 已开（二维码用）；
圆弧、图片旋转、渐变、圆角裁剪走默认开启的软件绘制（`LV_USE_ARC` / `LV_DRAW_SW_COMPLEX` 默认 1，工程没有走 Kconfig 的 `CONFIG_LV_*` 开关）。

**需要在板子上确认的**
1. PNG 解码：素材全是 8 位 RGBA、非交错的 PNG（同旧界面）。页面切换时一次建 80~100 个对象、其中 20~60 张图，看切页是否有明显卡顿；
   卡的话把小图标合成图集，或预解码常驻。
2. 速度指针用 `lv_image_set_rotation` 旋转 380×380 的图（软件旋转），看刷新帧率；不够就把指针改成 `lv_line` / 三角形原生绘制。
3. 速度弧是 `lv_arc`（270°，纯色）。设计稿的弧是青→绿渐变，这里取了起点色，板子上如要还原渐变需要换绘制方式。
4. 字库：拉丁用 Roboto（Light / Regular / Medium / Bold + 斜体），汉字用 Noto Sans CJK SC（设计稿的「Source Han Sans CN」）对应字重的子集，均为可商用开源字体；
   字号、字重、斜体取自设计稿 `textStyles`（`STYLES_JSON=<mastergo_layers_*.json> python3 plan.py …`）。新增中文文案后要重新运行 `tools/design_gen/genfonts.py`（它会扫本目录代码里写死的中文）。
5. 构建：`SConscript` 已加入 `design_ui/`、`design_ui/fonts/`、`design_ui/scenes/` 和 `design_ui/compat/` 头文件路径，没有在板子工具链上编译过。

## 顶栏指示灯
设计稿把所有指示灯都画成"亮"的状态，页面里是一直绘制的静态图，所以必须按数据决定显隐（`design_hooks.c` 的 `bind_telltales()`，每 200ms）：
- 自检期间（`design_live.signal_visible`）全部点亮一下（灯检），之后按数据亮灭；**无数据 / 无效值一律不亮**。判断在 `design_lamp.h`：用 `> 0`，不能用 `!= 0`，因为 `VEH_INVALID_VALUE` 是 `INT32_MIN`。
- 数据来源：逻辑层 `signal_view_update()` 周期写入 `design_live.signal[]`（映射表 `proxy/vehicle_data.c` 的 `signalMaps`）。READY 不在这张表里，直接读 `VEH_LIGHT_READY`。

| 灯 | 设计稿节点 | 数据 |
|---|---|---|
| 左转向 | 35:4365 | `ICON_LEFT` |
| READY | 35:4360 | `VEH_LIGHT_READY` |
| 位置灯 | 104:14367 | `VEH_LIGHT_LOCATION` |
| 近光 | 104:12759 | `ICON_NEAR_BEAM` |
| 远光 | 35:4387 / 35:4394 | `ICON_HIGH_BEAM`（远光里的 "A" 35:4395 没有数据来源，只在灯检时亮）|
| ABS | 104:12303 / 12298 / 12302 / 12297 | `ICON_ABS` |
| 驻车 P | 104:12552 / 12554 / 12553 / 12551 | `ICON_BRAKE` |
| 巡航 | 84:8292（只在舒适页；其余 4 个主页 id 不同，按素材文件 `961f8ba3db23.png` 匹配） | `ICON_CC_STATUS` |

右上角状态条在设计稿里是一张 384x48 的整图，运行时被切成 7 个小容器（`strip_icons[]`，列范围按透明间隔），各自显隐：
手机互联（`vehicle_carlink_is_connected`）、蓝牙（`vehicle_bt_is_connected`）、WiFi（`VEH_LIGHT_WIFI`）、GPS（`ICON_TC` → `VEH_LIGHT_GPS`）、充电（充电器状态 == 2）、右转向（`ICON_RIGHT`）；
**红点的含义待确认**，目前只在灯检时亮。
注：蓝色那个图标看起来更像"蓝牙头盔"（MasterGo 导出里有"蓝牙头盔"设置页和头盔 1/2 图标），现在绑的是手机互联，待确认；代码里没有头盔相关的数据信号。

## 状态栏时钟
- 时间来源 `proxy/vehicle_time.c`：系统时间（RTC，按本地时间存）；年份 < 2020 视为没设过时间，显示 `--:--`。00:00 是有效时间，所以有单独的 `design_live.clock_valid`，不能再用"时分都为 0"判断。
- 12 / 24 小时制取自"时间设置"页（`vehicle_get_param_time_format`）；12 小时制 0 点和 12 点显示 12，设计稿没有 AM/PM 的位置，所以不显示。
- 设计稿里"时间设置"页只有 24 h / 12 h 两个选项，没有改具体时间的界面。板子上用 msh 命令设置 RTC：`date 2026-12-04 10:30:00`。
- 时钟刷新放在 `logic.c` 的 `WINDOW_MAIN` 门控之前，进设置弹窗后时钟也会继续走。

## 模式条 P / E / C / S / R
设计稿的模式条是 5 个位置，被选中的字母放中间（字号 40、不透明），其余靠两边。ECO / 舒适 / 运动各一页摆好了；"蓝牙未连接"（`home_nolink`）和"来电"（`home_call`）只有一种摆法（固定选中 C）。
没有蓝牙后端时主页永远是 `home_nolink`，模式条就永远显示 C。`design_hooks.c` 的 `bind_mode_row()` 把当前驾驶模式对应页（`design_mode_page()`）的 5 个位置照搬到这两页上（`design_scene_restyle_text()`）。
P、R 在设计稿里始终是半透明，没有"挂 P 挡 / 挂 R 挡时高亮"的设计，所以没做；挂 R 挡时导航会切到倒车页。
