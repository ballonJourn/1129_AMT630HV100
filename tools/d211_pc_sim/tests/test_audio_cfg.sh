#!/bin/bash
# 声音模块的「开关一致性」检查:所有包含 audio_manage.h 的文件,看到的 MW_AUDIO_ENABLE 必须一样。
# 历史教训:audio_manage.h 曾在包含 dev_config.h 之前就把宏默认成 0,模拟器靠命令行硬传 -DMW_AUDIO_ENABLE=1 盖住了,
# 板子上 audio_manage.c / audio_manage_msh.c 编成空文件,链接报 undefined reference。
# 这里不手动传宏,只靠 rtconfig.h 里有没有 RT_USING_AUDIO(板子上由 AIC_AUDIO_DRV select),分别编译、用 nm 看符号。
T="$(cd "$(dirname "${BASH_SOURCE[0]}")" && pwd)"; S="$T/.."
cd "$S" || exit 1
rc=0
bash -c '
SIM_INC_ONLY=1 source ./build.sh
D=$(mktemp -d); mkdir -p $D/on $D/off
echo "#define RT_USING_AUDIO 1" > $D/on/rtconfig.h        # 板子的配置:有音频组件
echo "" > $D/off/rtconfig.h                                # 别的配置:没有音频组件
UIP=$UI/proxy
syms() { gcc -c -w $DEFS -I$1 $INC "${@:2}" -o $D/o.o 2>/dev/null && nm $D/o.o | grep -E " [TtDdBb] " | awk "{print \$3}" | tr "\n" " "; }
fail=0
ok() { echo "  ok   $1"; }
bad() { echo "  FAIL $1"; fail=1; }
has() { case " $1" in *" $2 "*) return 0;; esac; return 1; }

echo "[audio_cfg] 有 RT_USING_AUDIO(板子)"
A=$(syms $D/on $HW/mw/audio_manage/audio_manage.c)
has "$A" audio_manage_init && has "$A" audio_manage_key_chime && has "$A" audio_manage_attach && ok "audio_manage.c 导出 init / key_chime / attach" || bad "audio_manage.c 编成了空文件: [$A]"
M=$(syms $D/on $HW/mw/audio_manage/audio_manage_msh.c)
has "$M" hmi_tone_cmd && has "$M" hmi_vol_cmd && ok "audio_manage_msh.c 有 hmi_tone / hmi_vol" || bad "audio_manage_msh.c 编成了空文件: [$M]"
V=$(syms $D/on $UIP/vehicle_volume_audio.c)
has "$V" be_get && has "$V" be_set && ok "vehicle_volume_audio.c 有真实后端" || bad "vehicle_volume_audio.c 只剩空的注册函数: [$V]"
printf "#include \"audio_manage.h\"\n#if !MW_AUDIO_ENABLE\n#error off\n#endif\n#if !MW_AUDIO_KEYTONE_ENABLE\n#error keytone off\n#endif\nint x;\n" > $D/c1.c
gcc -fsyntax-only -w -I$D/on $INC $D/c1.c 2>/dev/null && ok "只包含 audio_manage.h 就能看到 MW_AUDIO_ENABLE=1(和包含顺序无关)" || bad "单独包含 audio_manage.h 看到 MW_AUDIO_ENABLE=0"

echo "[audio_cfg] 没有 RT_USING_AUDIO(别的配置,应整体关闭而不是编不过)"
A=$(syms $D/off $HW/mw/audio_manage/audio_manage.c)
has "$A" audio_manage_key_chime && bad "关闭时 audio_manage.c 仍导出符号" || ok "audio_manage.c 整体关闭"
printf "#include \"audio_manage.h\"\n#if MW_AUDIO_ENABLE\n#error on\n#endif\nint main(void){ audio_manage_key_chime(); return audio_manage_init(); }\n" > $D/c2.c
gcc -c -w -I$D/off $INC $D/c2.c -o $D/c2.o 2>/dev/null && ok "关闭时调用方用内联空实现,能编过、不依赖 audio_manage.o" || bad "关闭时调用方编不过"
nm $D/c2.o 2>/dev/null | grep -q " U audio_manage_" && bad "关闭时调用方仍引用 audio_manage_* 外部符号" || ok "关闭时没有未定义引用"
rm -rf $D
exit $fail'
rc=$?
[ $rc -eq 0 ] && echo "ALL TESTS PASSED (audio_cfg)"
exit $rc
