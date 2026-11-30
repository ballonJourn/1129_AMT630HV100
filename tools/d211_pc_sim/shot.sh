#!/bin/bash
# 无界面截图：bash shot.sh [等待毫秒=16000] [输出png=/tmp/sim_shot.png]
cd "$(dirname "$0")"; MS=${1:-16000}; OUT=${2:-/tmp/sim_shot.png}; rm -f /temp/*.json
bash "$(dirname "$0")/script.sh" "$((MS)):SHOT=sim_shot,$((MS+300)):EXIT" /tmp >/dev/null 2>&1
python3 "$(dirname "$0")/raw2png.py" /tmp/sim_shot.raw "$OUT"
