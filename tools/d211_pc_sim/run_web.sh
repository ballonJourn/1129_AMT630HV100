#!/bin/bash
# VS Code Remote / SSH 场景：不开窗口，在远端起一个网页，画面和按键都走浏览器
#   bash run_web.sh [端口=8765]
#   SIM_DESIGN14=1 bash run_web.sh     # 开机约 15 秒后自动切到新设计稿 1.4「车辆状态」页
cd "$(dirname "$0")"; PORT=${1:-8765}; rm -f /temp/*.json
echo "============================================================"
echo " 浏览器打开:  http://localhost:$PORT"
echo " （VS Code 会在『端口 / PORTS』面板自动转发该端口；没出现就手动添加 $PORT）"
echo "============================================================"
SDL_VIDEODRIVER=dummy SDL_AUDIODRIVER=dummy SIM_WEB=$PORT exec ./sim
