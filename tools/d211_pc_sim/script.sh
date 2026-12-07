#!/bin/bash
# 无界面按键脚本：bash script.sh "毫秒:动作,毫秒:动作,..." [截图输出目录=/tmp/sim_shots]
#   动作: UP DOWN SET SETL BACK BACKL HOME SPEED=<n> SHOT=<名字> EXIT
#   例:   bash script.sh "16000:SHOT=home,17000:SET,18000:SHOT=menu,19000:EXIT"
# 然后: python3 raw2png.py /tmp/sim_shots/home.raw home.png
cd "$(dirname "$0")"; DIR=${2:-/tmp/sim_shots}; mkdir -p "$DIR"; rm -f /temp/*.json
[ -z "$SIM_VKEYS" ] && export SIM_NO_VKEYS=1   # 截图默认不带屏幕虚拟按键；要测它们：SIM_VKEYS=1 bash script.sh ...
SDL_VIDEODRIVER=dummy SDL_AUDIODRIVER=dummy SIM_SHOT_DIR="$DIR" SIM_SCRIPT="$1" timeout -s KILL 300 ./sim > "$DIR/sim.log" 2>&1
echo "log: $DIR/sim.log"
