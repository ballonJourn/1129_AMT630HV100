#!/bin/bash
# 单元测试：产品路径(MW_BT_TPMS_ENABLE=1)下 proxy/vehicle_tpms.c 的轮位映射与保护，用假的 bt_tpms 后端。
#   bash tests/run_tests.sh        (LUBAN_ROOT 默认取仓库里的 luban-lite)
T="$(cd "$(dirname "${BASH_SOURCE[0]}")" && pwd)"
SIM_INC_ONLY=1 source "$T/../build.sh" || exit 1
cd "$SIM_DIR" || exit 1
OUT=$(mktemp -d)
gcc -Wall -Wextra -Wno-unused-parameter -DMW_BT_TPMS_ENABLE=1 -DLV_CONF_INCLUDE_SIMPLE -DCACHE_LINE_SIZE=64 -DHCN_D123BBV_DEMO $INC \
    "$T/test_vehicle_tpms.c" "$UI/proxy/vehicle_tpms.c" -o "$OUT/t" 2> "$OUT/err.log" \
  || { grep -E "error" "$OUT/err.log" | head; echo "编译失败"; exit 1; }
"$OUT/t"; rc=$?; rm -rf "$OUT"; exit $rc
