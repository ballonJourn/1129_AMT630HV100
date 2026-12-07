#!/bin/bash
# 单元测试：产品路径(MW_BT_TPMS_ENABLE=1)下 proxy/vehicle_tpms.c 的轮位映射与保护，用假的 bt_tpms 后端。
#   bash tests/run_tests.sh        (LUBAN_ROOT 默认取仓库里的 luban-lite)
T="$(cd "$(dirname "${BASH_SOURCE[0]}")" && pwd)"
SIM_INC_ONLY=1 source "$T/../build.sh" || exit 1
cd "$SIM_DIR" || exit 1
OUT=$(mktemp -d)
CF="-Wall -Wextra -Wno-unused-parameter -DLV_CONF_INCLUDE_SIMPLE -DCACHE_LINE_SIZE=64 -DHCN_D123BBV_DEMO $INC"
rc=0
run() {   # run <名字> <源文件...>   (额外的 -D 通过环境变量 XD 传入)
  local name=$1; shift
  gcc $CF $XD "$@" -o "$OUT/$name" 2> "$OUT/$name.err" || { grep -E "error" "$OUT/$name.err" | head -5; echo "[$name] 编译失败"; rc=1; return; }
  "$OUT/$name" || rc=1
}
XD="-DMW_BT_TPMS_ENABLE=1" run tpms   "$T/test_vehicle_tpms.c"   "$UI/proxy/vehicle_tpms.c"
XD=""                      run status "$T/test_vehicle_status.c" "$UI/proxy/vehicle_status.c"
XD=""                      run bt     "$T/test_vehicle_bt.c"     "$UI/proxy/vehicle_bt.c"
XD=""                      run placeholders "$T/test_placeholders.c" \
    "$UI/proxy/vehicle_volume.c" "$UI/proxy/vehicle_ota.c" "$UI/proxy/vehicle_dvr.c" \
    "$UI/proxy/vehicle_reverse.c" "$UI/proxy/vehicle_carlink.c" "$UI/proxy/vehicle_adas.c"
XD=""                      run key_inject "$T/test_key_inject.c" "$HW/mw/key_module/key_inject.c"
XD=""                      run design_lamp "$T/test_design_lamp.c"
XD=""                      run design_clock "$T/test_design_clock.c" "$UI/proxy/vehicle_time.c"
XD=""                      run design_mode "$T/test_design_mode.c"
XD=""                      run audio_tone "$T/test_audio_tone.c" "$HW/mw/audio_manage/audio_tone.c" "$HW/mw/audio_manage/audio_volume.c"
XD=""                      run design_theme "$T/test_design_theme.c" "$UI/design_ui/design_theme.c"
python3 -I "$T/test_theme_map.py" || rc=1
python3 -I "$T/test_status_labels.py" || rc=1
bash "$T/test_vkeys.sh" || rc=1      # 屏幕虚拟按键：用 ./sim 无界面点屏幕（没有 sim 会先编译；5 个用例约 40 秒）
bash "$T/test_glyphs.sh" || rc=1     # 全页缺字检查（24 页 × 白天/黑夜，约 45 秒）
bash "$T/test_audio_sim.sh" || rc=1       # 声音:提示音 / 音量页 / 按键音(假声卡,约 20 秒)
bash "$T/test_audio_cfg.sh" || rc=1       # 声音开关一致性(板子配置下各文件不能编成空)
rm -rf "$OUT"; exit $rc
