#!/usr/bin/env python3
"""步骤 2：按 plan.json 里文字的真实样式生成设计稿用的 LVGL 字库（design_ui/fonts/）。

  python3 genfonts.py out/plan.json <ui_builder 目录>

样式来源：plan 里每个文字的 style（MasterGo 的 textStyles：字号 / 字体 / 字重 / 是否斜体）。
没有真实样式的文字（旧导出）退回按文字框高度估字号（汉字 h/1.46，拉丁 h/1.17）。
字体：拉丁用 Roboto（Light / Regular / Medium / Bold + 斜体）；设计稿里的「Source Han Sans CN」就是 Noto Sans CJK SC，
汉字（和用该字体写的拉丁字母）用它对应字重的子集。字号相差 ≤1px 的合并，避免生成几十个字库。
样式码（design_font 的 style 参数 / 条目里的 bi 字段）：字重序号*2 + 斜体；字重序号 400→0、500→1、700→2、300→3、350→4；
|0x80 = 拉丁字母也用 Noto（Source Han）。
"""
import json, os, sys, subprocess, urllib.request, collections, glob, re

SNAP = [14, 16, 18, 20, 22, 24, 26, 28, 32, 36, 40, 48, 56, 64, 72, 90, 115]
ROBOTO = 'https://raw.githubusercontent.com/googlefonts/roboto/main/src/hinted/Roboto-%s.ttf'
CACHE = os.path.join(os.path.dirname(os.path.abspath(__file__)), '.cache')
W_LATIN = {300: 'Light', 400: 'Regular', 500: 'Medium', 700: 'Bold'}
W_CJK = {300: 'Light', 350: 'DemiLight', 400: 'Regular', 500: 'Medium', 700: 'Bold'}
WIDX = {400: 0, 500: 1, 700: 2, 300: 3, 350: 4}
IDX_W = {v: k for k, v in WIDX.items()}


def snap(v):
    return min(SNAP, key=lambda s: abs(s - v))


def is_cjk(text):
    return any(ord(c) > 0x2e80 for c in text)


def nearest(w, keys):
    return min(keys, key=lambda k: abs(k - (w or 400)))


def resolve_one(it):
    """单个文字 -> (字号, 样式码)；真实样式优先"""
    text = it['text']
    st = it.get('style')
    cjk = is_cjk(text)
    if st and isinstance(st.get('size'), (int, float)):
        size = int(round(st['size']))
        han = bool(re.search(r'source han|noto|思源', str(st.get('family') or ''), re.I))
        w = nearest(st.get('weight') or 400, W_CJK if (cjk or han) else W_LATIN)
        code = WIDX[w] * 2 + (1 if st.get('italic') else 0) + (0x80 if han and not cjk else 0)
        return size, code
    # 退回估算（旧导出没有 textStyles）
    size = snap(it['h'] / 1.46 if cjk else it['h'] / 1.17)
    big_num = (not cjk) and size >= 36 and any(c.isdigit() for c in text)
    return size, (WIDX[700] * 2 + 1 if big_num else 0)


def build_font_map(plan):
    """全部文字 -> {节点 id: (字号, 样式码)}；同一样式码下字号相差 ≤1px 的合并成出现次数最多的那个"""
    raw = {}
    for pg in plan['pages'].values():
        for it in pg['items']:
            if it['kind'] == 'text':
                raw[it['id']] = resolve_one(it)
    per = collections.defaultdict(collections.Counter)
    for size, code in raw.values():
        per[code][size] += 1
    rep = {}
    for code, cnt in per.items():
        sizes = sorted(cnt)
        cluster = [sizes[0]]
        for sz in sizes[1:] + [None]:
            if sz is not None and sz - cluster[-1] <= 1:
                cluster.append(sz); continue
            best = max(cluster, key=lambda x: cnt[x])
            for c in cluster: rep[(c, code)] = best
            cluster = [sz] if sz is not None else []
    return {i: (rep[(sz, code)], code) for i, (sz, code) in raw.items()}


def fetch(name):
    os.makedirs(CACHE, exist_ok=True)
    p = f'{CACHE}/Roboto-{name}.ttf'
    if not os.path.exists(p):
        urllib.request.urlretrieve(ROBOTO % name, p)
    return p


def noto_sc(weight):
    p = f'{CACHE}/NotoSansCJK-SC-{W_CJK[weight]}.otf'
    if not os.path.exists(p):
        from fontTools.ttLib import TTCollection
        ttc = TTCollection(f'/usr/share/fonts/opentype/noto/NotoSansCJK-{W_CJK[weight]}.ttc')
        for f in ttc.fonts:
            if 'SC' in f['name'].getDebugName(1):
                f.save(p); break
    return p


def latin_file(weight, italic):
    w = nearest(weight, W_LATIN)
    n = W_LATIN[w]
    if italic:
        n = 'Italic' if n == 'Regular' else n + 'Italic'
    return fetch(n)


def main():
    plan = json.load(open(sys.argv[1]))
    ui = sys.argv[2]
    out_dir = f'{ui}/design_ui/fonts'
    for f in glob.glob(f'{out_dir}/*.c'):
        os.remove(f)                                  # 样式组合变了，旧字库文件清掉
    os.makedirs(out_dir, exist_ok=True)
    fmap = build_font_map(plan)
    need = collections.defaultdict(set)               # (size, code) -> chars
    for pg in plan['pages'].values():
        for it in pg['items']:
            if it['kind'] == 'text':
                need[fmap[it['id']]] |= set(it['text'])
    # 代码里写死的中文（提示、状态文字…）也要有字形：扫 design_ui/*.c 里的字符串
    extra = set()
    for fn in glob.glob(f'{ui}/design_ui/*.c'):
        for lit in re.findall(r'"([^"\\\n]*)"', open(fn, encoding='utf-8').read()):
            extra |= set(c for c in lit if ord(c) >= 0x2e80)
    for (size, code), chars in need.items():
        if any(ord(c) >= 0x2e80 for c in chars):
            chars |= extra
        # 动态数字 / 文字：小字号带全部 ASCII，大字号只带数字和常用符号
        chars |= set(chr(c) for c in range(0x20, 0x7f)) if size <= 40 else set('0123456789.-:%')
    conv = os.path.join(os.path.dirname(os.path.abspath(__file__)), 'node_modules/.bin/lv_font_conv')
    if not os.path.exists(conv):
        conv = 'lv_font_conv'
    from fontTools.ttLib import TTFont
    table = []
    for (size, code), chars in sorted(need.items()):
        han = bool(code & 0x80)
        base = code & 0x7f
        weight, italic = IDX_W[base // 2], bool(base % 2)
        name = f'design_font_{size}_{code}'
        cjk_file = noto_sc(weight if weight in W_CJK else 400)
        lat_file = cjk_file if han else latin_file(weight, italic)
        lat_cmap = set(TTFont(lat_file).getBestCmap()); cjk_cmap = set(TTFont(cjk_file).getBestCmap())
        # 泰文由引擎直接用仓库自带的 c_thai_* 字库，这里不生成
        chars = set(c for c in chars if not (0x0e00 <= ord(c) < 0x0e80))
        latin = sorted(c for c in chars if ord(c) in lat_cmap and not (ord(c) >= 0x2e80))
        cjk = sorted(c for c in chars if (ord(c) not in lat_cmap or ord(c) >= 0x2e80) and ord(c) in cjk_cmap)
        if not latin and not cjk:
            continue
        args = [conv, '--size', str(size), '--bpp', '4', '--format', 'lvgl', '--no-compress', '--lv-include', 'lvgl.h',
                '--lv-font-name', name, '-o', f'{out_dir}/{name}.c']
        if latin:
            args += ['--font', lat_file, '-r', ','.join(hex(ord(c)) for c in latin)]
        if cjk:
            args += ['--font', cjk_file, '-r', ','.join(hex(ord(c)) for c in cjk)]
        subprocess.run(args, check=True)
        table.append((size, code, name))
        print(name, len(latin), len(cjk))
    with open(f'{ui}/design_ui/design_fonts.c', 'w', encoding='utf-8') as f:
        f.write('/* 由 tools/design_gen/genfonts.py 生成，不要手改 */\n#include "design_scene.h"\n\n')
        for _, _, n in table:
            f.write(f'extern const lv_font_t {n};\n')
        f.write('\nconst design_font_t design_font_table[] = {\n')
        for size, code, n in table:
            f.write(f'    {{ {size}, {code}, &{n} }},\n')
        f.write('};\nconst int design_font_table_n = %d;\n' % len(table))


if __name__ == '__main__':
    main()
