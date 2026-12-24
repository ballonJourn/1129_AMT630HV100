#!/bin/bash
# 用法: bash build.sh    (默认使用仓库根目录下的 luban-lite；FORCE=1 强制全量重编；可用 LUBAN_ROOT 覆盖)
SIM_DIR="$(cd "$(dirname "${BASH_SOURCE[0]}")" && pwd)"
: "${LUBAN_ROOT:=$(cd "$(dirname "${BASH_SOURCE[0]}")/../../luban-lite" 2>/dev/null && pwd)}"
# Build D211 ui_builder on PC. Usage: ./build.sh   (objects in obj/, binary: sim)
R=$LUBAN_ROOT
LVR=$R/packages/artinchip/lvgl-ui/lvgl_v9
UI=$R/packages/artinchip/lvgl-ui/aic_demo/ui_builder
HW=$R/application/rt-thread/helloworld
cd "$SIM_DIR"; mkdir -p obj
INC="-I. -Ishim -I$LVR -I$LVR/lvgl -I$LVR/lvgl/src -I$LVR/lvgl/src/draw/sw -I$R/packages/artinchip/lvgl-ui $(pkg-config --cflags freetype2)"
for d in "" /custom /font /view /view/pop_tip_view /proxy /logic /design_ui /design_ui/compat /1024x600; do INC="$INC -I$UI$d"; done
for d in /common /common/config /common/log /common/utils /hal/hal_pwm /hal/hal_eeprom /hal/hal_psadc /mw/init /mw/vehicle_param /mw/set_param /mw/uart_tpms /mw/can /mw/dashboard_state /mw/backlight /mw/light_sensor /mw/display_mode /mw/battery_module /mw/key_module /mw/io_module /mw/mileage_param /mw/avg_consumption /mw/power_manage /mw/wireless_unlock /mw/pwm_cap /mw/audio_manage /mw/uart_communicate /mw/uart_mcu_update /mw/bt_module /mw/bt_tpms /mw/wifi_test /mw/watchdog /mw/usbhost /mw/dvr /third /third/json /third/carlink/eclink_demo/inc /third/btstack/inc; do INC="$INC -I$HW$d"; done
DEF="-DCACHE_LINE_SIZE=64 -DLV_CONF_INCLUDE_SIMPLE -DHCN_D123BBV_DEMO -DSIM_WEB_POINTER=${WEB_POINTER:-1}"   # WEB_POINTER=0 bash build.sh：不编网页点击转发
CFLAGS="-O1 -g0 -w -fno-strict-aliasing $DEF $INC $(sdl2-config --cflags)"
[ -n "$SIM_INC_ONLY" ] && return 0   # 被 tests/run_tests.sh source 时，只取 INC/UI/HW 等变量

{ find $LVR/lvgl/src -name '*.c'
  for p in '*.c' 'custom/*.c' 'font/*.c' 'view/*.c' 'view/pop_tip_view/*.c' 'proxy/*.c' 'logic/*.c' 'design_ui/*.c' 'design_ui/fonts/*.c' 'design_ui/scenes/*.c' '1024x600/*.c'; do ls $UI/$p 2>/dev/null; done
  for f in mw/vehicle_param/vehicle_param.c mw/set_param/set_param.c mw/set_param/json_param_parse.c mw/mileage_param/mile_param.c third/json/cJSON.c third/json/json_utils.c mw/set_param/find_file_name.c mw/dashboard_state/dev_state.c mw/audio_manage/audio_tone.c mw/audio_manage/audio_volume.c mw/audio_manage/audio_manage.c; do ls $HW/$f; done
  ls "$SIM_DIR"/pc_*.c; } > srcs.txt
echo "sources: $(wc -l < srcs.txt)"

# 目标文件名只由源文件路径决定（不用 md5），并且每次构建后清理不在本次清单里的旧 .o
objname() { local s="$1" rel; case "$s" in "$R"/*) rel="${s#$R/}";; "$SIM_DIR"/*) rel="sim/${s#$SIM_DIR/}";; *) rel="$s";; esac; echo "obj/${rel//\//__}.o"; }
compile_one() { s="$1"; o="$(objname "$s")"; if [ ! -f "$o" ] || [ "$s" -nt "$o" ] || [ "$NEWEST_H" -nt "$o" ] || [ -n "$FORCE" ]; then gcc $CFLAGS -c "$s" -o "$o" 2>>build_err.log || echo "FAIL $s"; fi; }
# 项目头文件改了（如结构体加字段）要全量重编：没有依赖文件，只改头文件会留下布局不一致的旧 .o，运行时崩溃
NEWEST_H=$(find "$UI" "$R/packages/artinchip/lvgl-ui/aic_ui.h" "$HW/mw" "$HW/common" -name '*.h' -printf '%T@ %p\n' 2>/dev/null | sort -n | tail -1 | cut -d" " -f2-)
export -f objname compile_one; export CFLAGS FORCE R SIM_DIR NEWEST_H
: > build_err.log
xargs -a srcs.txt -P "$(nproc)" -I{} bash -c 'compile_one {}' | tee compile_fail.txt | head -40
while read -r f; do objname "$f"; done < srcs.txt > objs.txt
find obj -name '*.o' | sort > /tmp/.sim_all_objs.$$; sort objs.txt > /tmp/.sim_keep_objs.$$
stale=$(comm -23 /tmp/.sim_all_objs.$$ /tmp/.sim_keep_objs.$$ | wc -l); comm -23 /tmp/.sim_all_objs.$$ /tmp/.sim_keep_objs.$$ | xargs -r rm -f
rm -f /tmp/.sim_all_objs.$$ /tmp/.sim_keep_objs.$$
[ "$stale" -gt 0 ] && echo "removed stale objects: $stale"
echo "failed: $(grep -c FAIL compile_fail.txt)"
