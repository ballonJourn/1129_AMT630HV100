# mw/audio_manage —— 提示音 + 音量

移植自 AMT630 `qiji-hmi` 分支(GitHub `main`,`app/hcn/mw/audio_manage`、`mw/mw_init/hcn_alarm_audio.c`、`ui/audio/*.wav`)。
**硬件层换成 D211 片上 DSPK(RT-Thread 的 `sound0`)**;qiji-hmi 的 AD82128B 功放 / I2S1 / ES7243E 采集 / 蓝牙下行 / 收音环回不搬。

## 搬了什么 / 没搬什么

| qiji-hmi | D211 | 状态 |
|---|---|---|
| `audio_manage_tone_play / stop / playing`(覆盖式、loops、max_ms、preemptible) | `audio_tone.c` | ✅ 语义一致,核心不依赖 RT-Thread,PC 上有单测 |
| 提示音 ID(`ALARM_WAV_*` 1..10)和 `g_tone_map` | `audio_tone.h` / `k_tones[]` | ✅ 数值一致,以后搬 `alarm_manage` 规则表不用改 |
| 8 个 wav(510KB) | `ui_builder/1024x600/assets/audio/` → 板上 `/rodata/lvgl_data/audio/` | ✅ |
| 一路全局音量 + 静音 | `audio_volume.c`:导航 / 电话 / 媒体**三路各自独立**(界面 0~10 档),落到硬件的是「正在发声的那一路」(硬件 0~100) | ✅ 曲线是估计值,**要在板子上按响度标定** |
| 按键音(`hcn_key_chime_play`) | `button_manager.c` 里每次按键响一声 | ✅ `MW_AUDIO_KEYTONE_ENABLE` 可关 |
| `alarm_manage` 报警规则引擎(942 行,表驱动,依赖 S10 CAN 信号) | — | ❌ 没搬:38 个信号 D211 只有 10 个,先要迁 `can_module` / `vehicle_param` |
| 蓝牙音乐 / 通话下行、MIC 上行、收音、混音 ducking、功放寄存器音量曲线 | — | ❌ 没搬:D211 没有这些通路 / 这颗功放 |
| 音量掉电记忆(3s 去抖后写 usr_param) | — | ❌ 要在用户参数里加字段,会改参数布局,另行决定 |

## 文件

- `audio_tone.[ch]`:WAV 解析 + 提示音状态机(`audio_tone_step()` 每次最多处理一块 4096B,线程里循环调用)。
- `audio_volume.[ch]`:档位 ↔ 硬件百分比。
- `audio_manage.[ch]`:对外接口;板子上的 `sound0` 平台(`KERNEL_RTTHREAD && RT_USING_AUDIO`)和音频线程。
- `audio_manage_msh.c`:串口命令 `hmi_tone`、`hmi_vol`。
- 界面侧:`ui_builder/proxy/vehicle_volume_audio.c` 把音量页接到这里。

## 板上怎么用

开关在 `dev_config.h`:`MW_AUDIO_ENABLE`(有 `RT_USING_AUDIO` 就自动开)、`MW_AUDIO_KEYTONE_ENABLE`。
串口:
```
hmi_tone            列出所有 ID
hmi_tone 10         按键音
hmi_tone 8          600Hz 3 遍
hmi_tone 3          长鸣(连续)      hmi_tone stop  停止
hmi_vol              查看三路音量      hmi_vol 5  三路一起设
hmi_vol nav 3       只设导航 3 档,并用导航的音量响一声示例音(phone / media 同理)
hmi_tone 10 nav     用导航的音量播按键音(不带通路 = 本地提示音,跟媒体);用来听三路各自的大小
hmi_audio_log 2     串口日志级别(0 关 / 1 默认 / 2 全部)
```
串口日志(printf,和 `[design] page:` 同一个串口):
- 级别 1(默认):`audio: volume 9/10 (hardware 71%)`(音量变化)、`audio: tone 600hz_500ms_on_500ms_off.wav loops=3 max_ms=0`(报警类提示音开始)。
- 级别 2:再加按键音 `tone car_button_chime.wav`、`pcm open 44100 Hz 1 ch`、`tone end (7056 bytes)`、按键音被报警音挡掉 `dropped`。
  按键音每按一次一组,所以默认不打;排查「有没有走到声卡」时开 2。
- 成功的操作原来在板上是静默的(`mw_log` 默认只打错误),所以没有日志不代表没响,但也没法确认;现在有了。
没声音时先看串口:`audio: ready (sound0 ...)` 在开机时应该出现;`tone: cannot open ...` = wav 没装进 rodata;
`audio: device sound0 not found` = 音频驱动没起来。

## 三路音量(「假设各有接口」)

D211 上现在只有**本地提示音**(按键音 / 报警音)能真的发声;导航(亿联)、电话(蓝牙 HFP)、媒体(蓝牙 A2DP)的声源要等蓝牙栈 / 亿联库的 RV64 版。
但三路已经按「每路都有声源」做好,界面上是三条独立的滑块,调一路不会动另外两路:
- 每路各存一个档位(开机默认 8);提示音请求带 `src`(`AUDIO_SRC_NAV / PHONE / MEDIA`),开始播放时把**那一路**的音量下发给声卡;
- 没指定来源的本地提示音(按键音、报警音)跟 `AUDIO_TONE_FOLLOWS_CH`(默认「媒体」,在 `audio_volume.h` 改);
- 在音量页调某一路,用那一路的音量响一声示例音(和按键音复用同一次声卡打开,不会多等一次 200ms 的功放稳定);
- 以后哪路的声源接进来,发声时带上自己的 `src` 就行,界面和这里都不用改。

## 没在板子上验证的(我没有板子)

1. **扬声器通路**:`sound0` 的参数来自 defconfig(`AIC_AUDIO_SPK_1`、功放使能脚低有效),代码按 SDK 的 `aplay` 示例写(find → open → 配置 → START 开功放 → 等 200ms → write → close)。
2. **每个提示音都要开关功放**,所以每次响之前有约 200ms 的功放稳定时间(SDK 示例里的经验值):按键音会比按键晚 0.2 秒。听感不行就改成功放常开、空闲时喂静音。
3. **音量曲线**:每档 3dB 的对数表。驱动的 `AUDIO_MIXER_VOLUME` 是线性幅度(0~100,0 = 静音)。
4. **单声道 44.1kHz 的 wav 直接喂 sound0**:SDK 的 aplay 也是直接按 wav 头配置的,应该可以;如果驱动要求立体声,在 `audio_tone.c` 里复制声道。
5. 编译:板子那一段用 SDK 真实的 RT-Thread 头文件 + 最小 `rtconfig.h` 单独编过(`-Wall -Wextra` 零告警),没用板子工具链编。

## 测试

- 单元:`tests/test_audio_tone.c`(WAV 解析、loops、max_ms、stop、覆盖、按键音不打断报警音、音量换算)
- 模拟器:`tests/test_audio_sim.sh`(按键音、音量页、提示音,假声卡 `pc_audio.c`)
