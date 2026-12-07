# 设计稿（MasterGo 1024×600）数据接口清单

界面只调用 proxy 层；proxy 层再去调中间层 / 数据总线。本表记录**设计稿每个页面用到的数据**对应哪个接口、现在是什么状态。
改动接口时请同步更新本表；搜索 `PLACEHOLDER` 可以找到所有占位文件。

状态：
- **已有**：代理函数存在，且中间层有数据来源
- **等后端**：接口和数据防护已做好，但板上没有数据来源；中间层补上后注册即可（界面不用改）
- **缺来源**：接口已做好，但全工程没有任何代码产生这个数据
- **占位**：只定了接口，实现恒为"不可用"（取值 false / 控制 -1）
- **待确认**：含义或规则需要你（或设计师）拍板

| 设计稿 | 数据项 | 接口 | 状态 |
|---|---|---|---|
| 1.1 主页 | 车速、驾驶模式、电量、ODO、TRIP | `vehicle_data.h` / `vehicle_mile.h` 里现有函数（现有主页在用） | 已有 |
| 1.1 主页 | 歌曲信息、来电号码 / 归属地、"蓝牙未连接" | `vehicle_bt.h` | 等后端 |
| 1.1 主页 | "车距 5"、"0°" | `vehicle_adas.h`（名字是猜的） | 占位 + 待确认 |
| 1.2 亿联未连接 | 连接状态 | `vehicle_carlink.h`：`vehicle_carlink_is_connected()`（读总线 `VEH_CARLINK_CONNECTED`） | 已有 |
| 1.2 亿联未连接 | 设备名 ABCD-1234、二维码内容 | `vehicle_carlink.h` | 占位 |
| 1.4 车辆状态 | 电压、电量、电池温度、三轮胎压、本次里程、平均速度、平均能耗 | `vehicle_status.h`（胎压见 `vehicle_tpms.h`） | 电压/电量/温度/里程/左前左后胎压已有；**右后胎压**中间层不支持；**平均速度、平均能耗缺来源** |
| 1.5 倒车 | 倒车状态、影像预览 | `vehicle_reverse.h` | 占位 |
| 1.6 行车记录仪 | 预览 | `vehicle_data.h`：`vehicle_dvr_preview_start/stop`、`vehicle_get_dvr_playing` | 已有 |
| 1.6 行车记录仪 | 拍照、录制、加锁、录音、前后切换、回放、循环时间 | `vehicle_dvr.h`（接入时参考 `mw/dvr/mw_dvr.h`） | 占位 |
| 2.1 语言 | 中文 / English / 泰语 | `vehicle_get/set_param_language` | 已有；**泰语没有参数取值**（参数注释只定义 0 英文、1 中文），`aic_lang.h` 有泰文文案，取值对应关系待定 |
| 2.2 音量 | 导航 / 电话 / 媒体三路音量 | `vehicle_volume.h` | 已接 `mw/audio_manage`（`vehicle_volume_audio.c`），三路各自独立，调某一路响示例音；待确认：音量曲线标定、是否持久化；声源（蓝牙通话 / 音乐、亿联导航）接进来后，发声时带上自己的 `AUDIO_SRC_*` 即可 |
| 2.3 蓝牙 | 开关 | `vehicle_get/set_param_bluetooth` | 已有 |
| 2.3 蓝牙 | 已配对设备列表、已连接 / 未连接、连接 / 断开 | `vehicle_bt.h` | 等后端 |
| 2.4 显示 | 日间 / 夜间 / 自动 | `vehicle_get/set_param_display`、`vehicle_get_cur_display_mode` | 已有 |
| 2.5 时间 | 24h / 12h | `vehicle_get/set_param_time_format`（0:12h 1:24h） | 已有（本次新增） |
| 2.6 单位 | 公制 / 英制 | `vehicle_get/set_param_unit` | 已有 |
| 2.7 亮度 | 自动调节、1/2/3 档 | `vehicle_get/set_param_brightness`、`vehicle_get_brightness_is_auto`、`vehicle_set_brightness_auto` | 已有 |
| 2.8 系统 | 系统版本号 | `veicle_get_data_version()` | 已有 |
| 2.8 系统 | MCU 版本 | `vehicle_ota.h`：`vehicle_sys_get_mcu_version` | 占位（`vehicle_data.c` 里有被 `#if 0` 关掉的实现） |
| 2.8 OTA | HMI / ADAS / TBOX / BMS / VCU 五个目标、进度 | `vehicle_ota.h` | 占位 |
| 2.8 故障信息 | BMS1~3、MCU 故障码 | `vehicle_get_fault_code(item)` | 已有 |
| 3.1 蓝牙音乐 | 歌名、歌手·专辑、歌词、播放状态、控制 | `vehicle_bt.h` | 等后端 |
| 3.2 / 3.3 来电 / 挂断 | 号码、归属地、通话时长、接听 / 挂断 | `vehicle_bt.h` | 等后端；**归属地没有数据来源** |

## 已知的数据缺口（要中间层 / 外部配合）
1. 平均速度、平均能耗：总线槽位 `VEH_SPEED_AVG_A`、`VEH_FUEL_CONSUMPTION_A` 无人写；`avg_consumption` 模块未初始化。
2. 蓝牙通话 / 音乐 / 连接：`bt_module` 只解析 "IS" 和 "LP" 两条指示，`VEH_BT_*` 槽位无人写。
3. 右后轮胎压：蓝牙胎压中间层写死两轮；要扩展会改用户参数里 `bt_tpms_mac` 的存储布局。
4. 号码归属地：AMT630 也没有，需要归属地库或手机侧信息。

## 测试
`bash tools/d211_pc_sim/tests/run_tests.sh`：vehicle_tpms（产品路径）、vehicle_status、vehicle_bt、占位接口的契约。
