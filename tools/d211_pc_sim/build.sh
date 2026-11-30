#!/bin/bash
# 用法: bash build.sh    (默认使用仓库根目录下的 luban-lite；FORCE=1 强制全量重编；可用 LUBAN_ROOT 覆盖)
SIM_DIR="$(cd "$(dirname "$0")" && pwd)"
: "${LUBAN_ROOT:=$(cd "$(dirname "${BASH_SOURCE[0]}")/../../luban-lite" 2>/dev/null && pwd)}"
# Build D211 ui_builder on PC. Usage: ./build.sh   (objects in obj/, binary: sim)
R=$LUBAN_ROOT
LVR=$R/packages/artinchip/lvgl-ui/lvgl_v9
UI=$R/packages/artinchip/lvgl-ui/aic_demo/ui_builder
HW=$R/application/rt-thread/helloworld
cd "$SIM_DIR"; mkdir -p obj
INC="-I. -Ishim -I$LVR -I$LVR/lvgl -I$LVR/lvgl/src -I$LVR/lvgl/src/draw/sw -I$R/packages/artinchip/lvgl-ui $(pkg-config --cflags freetype2)"
for d in "" /custom /font /view /view/home_view /view/setting_view /view/phone_view /view/pop_tip_view /proxy /logic /1024x600; do INC="$INC -I$UI$d"; done
for d in /common /common/config /common/log /common/utils /hal/hal_pwm /hal/hal_eeprom /hal/hal_psadc /mw/init /mw/vehicle_param /mw/set_param /mw/uart_tpms /mw/can /mw/dashboard_state /mw/backlight /mw/light_sensor /mw/display_mode /mw/battery_module /mw/key_module /mw/io_module /mw/mileage_param /mw/avg_consumption /mw/power_manage /mw/wireless_unlock /mw/pwm_cap /mw/bt_module /mw/bt_tpms /mw/wifi_test /mw/watchdog /mw/usbhost /mw/dvr /third /third/json /third/carlink/inc /third/btstack/inc; do INC="$INC -I$HW$d"; done
DEF="-DCACHE_LINE_SIZE=64 -DLV_CONF_INCLUDE_SIMPLE -DHCN_D123BBV_DEMO"
CFLAGS="-O1 -g0 -w -fno-strict-aliasing $DEF $INC $(sdl2-config --cflags)"

{ find $LVR/lvgl/src -name '*.c'
  for p in '*.c' 'custom/*.c' 'font/*.c' 'view/*.c' 'view/home_view/*.c' 'view/setting_view/*.c' 'view/phone_view/*.c' 'view/pop_tip_view/*.c' 'proxy/*.c' 'logic/*.c' '1024x600/*.c'; do ls $UI/$p 2>/dev/null; done
  for f in mw/vehicle_param/vehicle_param.c mw/set_param/set_param.c mw/set_param/json_param_parse.c mw/mileage_param/mile_param.c third/json/cJSON.c third/json/json_utils.c mw/set_param/find_file_name.c mw/dashboard_state/dev_state.c; do ls $HW/$f; done
  ls "$SIM_DIR"/pc_*.c; } > srcs.txt
echo "sources: $(wc -l < srcs.txt)"

compile_one() { s="$1"; o="obj/$(echo "$s" | md5sum | cut -c1-12)_$(basename "$s" .c).o"; if [ ! -f "$o" ] || [ "$s" -nt "$o" ] || [ -n "$FORCE" ]; then gcc $CFLAGS -c "$s" -o "$o" 2>>build_err.log || echo "FAIL $s"; fi; }
export -f compile_one; export CFLAGS FORCE
: > build_err.log
xargs -a srcs.txt -P "$(nproc)" -I{} bash -c 'compile_one {}' | tee compile_fail.txt | head -40
echo "failed: $(grep -c FAIL compile_fail.txt)"
