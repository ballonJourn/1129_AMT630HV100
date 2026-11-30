#!/bin/bash
# 一次性准备：UI 代码里写死了 /rodata/lvgl_data、/data/set_param、/temp，需要 sudo 建这几个目录
: "${LUBAN_ROOT:=$(cd "$(dirname "${BASH_SOURCE[0]}")/../../luban-lite" 2>/dev/null && pwd)}"
SUDO=""; [ "$(id -u)" != 0 ] && SUDO=sudo
UI=$LUBAN_ROOT/packages/artinchip/lvgl-ui/aic_demo/ui_builder
HW=$LUBAN_ROOT/application/rt-thread/helloworld
[ -d "$UI/1024x600/assets" ] || { echo "找不到 $UI/1024x600/assets，请设置 LUBAN_ROOT"; exit 1; }
$SUDO mkdir -p /rodata /data/set_param /temp
$SUDO ln -sfn "$UI/1024x600/assets" /rodata/lvgl_data
$SUDO cp "$HW"/res/set_param/*.json /data/set_param/
$SUDO chmod -R a+rwX /data /temp
echo "OK: /rodata/lvgl_data -> $UI/1024x600/assets"
