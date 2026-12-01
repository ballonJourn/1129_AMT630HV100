#!/usr/bin/env python3
"""步骤 2：按 plan.json 里的文字生成设计稿用的 LVGL 字库（design_ui/fonts/）。

  python3 genfonts.py out/plan.json <ui_builder 目录>

字体：拉丁 Roboto（常规 / 粗斜体，设计稿大数字是粗斜体）+ 汉字 Noto Sans CJK SC（只含用到的字）。
字号：按文字框高度估算（汉字 h/1.46，拉丁 h/1.17），再吸附到下面的常用字号表，避免生成几十个字库。
"""
import json, os, sys, subprocess, urllib.request, collections

SNAP = [14, 16, 18, 20, 22, 24, 26, 28, 32, 36, 40, 48, 56, 64, 72, 90, 115]
ROBOTO = 'https://raw.githubusercontent.com/googlefonts/roboto/main/src/hinted/Roboto-%s.ttf'
CACHE = os.path.join(os.path.dirname(os.path.abspath(__file__)), '.cache')


def snap(v):
    return min(SNAP, key=lambda s: abs(s - v))


def real_size(style):
    """导出数据里 textStyles 的字号（字段名宽松匹配：fontSize / size）；没有返回 None"""
    if isinstance(style, dict):
        for k in ('fontSize', 'font_size', 'size'):
            v = style.get(k)
            if isinstance(v, (int, float)) and v > 0:
                return v
    return None


def font_size(text, h, style=None):
    cjk = any(ord(c) > 0x2e80 for c in text)
    rs = real_size(style)
    return snap(rs if rs else (h / 1.46 if cjk else h / 1.17)), cjk


def style_of(text, size, cjk):
    return 'BI' if (not cjk and size >= 36 and any(c.isdigit() for c in text)) else 'R'


def fetch(name):
    os.makedirs(CACHE, exist_ok=True)
    p = f'{CACHE}/Roboto-{name}.ttf'
    if not os.path.exists(p):
        urllib.request.urlretrieve(ROBOTO % name, p)
    return p


def noto_sc():
    p = f'{CACHE}/NotoSansCJK-SC-Regular.otf'
    if not os.path.exists(p):
        from fontTools.ttLib import TTCollection
        ttc = TTCollection('/usr/share/fonts/opentype/noto/NotoSansCJK-Regular.ttc')
        for f in ttc.fonts:
            if 'SC' in f['name'].getDebugName(1):
                f.save(p); break
    return p


def main():
    plan = json.load(open(sys.argv[1]))
    ui = sys.argv[2]
    out_dir = f'{ui}/design_ui/fonts'
    os.makedirs(out_dir, exist_ok=True)
    need = collections.defaultdict(set)     # (size, style) -> chars
    for pg in plan['pages'].values():
        for it in pg['items']:
            if it['kind'] != 'text':
                continue
            size, cjk = font_size(it['text'], it['h'], it.get('style'))
            need[(size, style_of(it['text'], size, cjk))] |= set(it['text'])
    # 代码里写死的中文（提示、状态文字…）也要有字形：扫 design_ui/*.c 里的字符串，补进所有带汉字的字号
    import glob, re
    extra = set()
    for fn in glob.glob(f'{ui}/design_ui/*.c'):
        for lit in re.findall(r'"([^"\\\n]*)"', open(fn, encoding='utf-8').read()):
            extra |= set(c for c in lit if ord(c) >= 0x2e80)
    for k, chars in need.items():
        if any(ord(c) >= 0x2e80 for c in chars) or k[0] in (20, 22, 24):
            if k[1] == 'R':
                chars |= extra
    # 1.4 车辆状态（手写页）也用这几个数字字号，补进去
    for k, chars in list(need.items()):
        size, st = k
        if st == 'BI':
            chars |= set('0123456789.-:%')
        else:
            chars |= set(chr(c) for c in range(0x20, 0x7f)) if size <= 40 else set('0123456789.-:%')
    conv = os.path.join(os.path.dirname(os.path.abspath(__file__)), 'node_modules/.bin/lv_font_conv')
    if not os.path.exists(conv):
        conv = 'lv_font_conv'
    reg, bi, sc = fetch('Regular'), fetch('BoldItalic'), noto_sc()
    from fontTools.ttLib import TTFont
    rob = set(TTFont(reg).getBestCmap()); noto = set(TTFont(sc).getBestCmap())
    table = []
    for (size, st), chars in sorted(need.items()):
        name = f'design_font_{size}_{st.lower()}'
        # 泰文由引擎直接用仓库自带的 c_thai_* 字库，这里不生成；Roboto 没有的字落到 Noto
        chars = set(c for c in chars if not (0x0e00 <= ord(c) < 0x0e80))
        latin = sorted(c for c in chars if ord(c) in rob)
        cjk = sorted(c for c in chars if ord(c) not in rob and ord(c) in noto)
        args = [conv, '--size', str(size), '--bpp', '4', '--format', 'lvgl', '--no-compress', '--lv-include', 'lvgl.h',
                '--lv-font-name', name, '-o', f'{out_dir}/{name}.c',
                '--font', bi if st == 'BI' else reg, '-r', ','.join(hex(ord(c)) for c in latin)]
        if cjk:
            args += ['--font', sc, '-r', ','.join(hex(ord(c)) for c in cjk)]
        subprocess.run(args, check=True)
        table.append((size, st, name))
        print(name, len(latin), len(cjk))
    with open(f'{ui}/design_ui/design_fonts.c', 'w', encoding='utf-8') as f:
        f.write('/* 由 tools/design_gen/genfonts.py 生成，不要手改 */\n#include "design_scene.h"\n\n')
        for _, _, n in table:
            f.write(f'extern const lv_font_t {n};\n')
        f.write('\nconst design_font_t design_font_table[] = {\n')
        for size, st, n in table:
            f.write(f'    {{ {size}, {1 if st == "BI" else 0}, &{n} }},\n')
        f.write('};\nconst int design_font_table_n = %d;\n' % len(table))


if __name__ == '__main__':
    main()
