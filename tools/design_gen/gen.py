#!/usr/bin/env python3
"""步骤 3：plan.json + 导出的素材 -> 页面数据 C 文件 + PNG 素材。

  python3 gen.py out/plan.json <ui_builder 目录> --assets mastergo_assets_*_p*.json [...]
  python3 gen.py out/plan.json <ui_builder 目录> --standin mastergo_screens_*.json   # 没有真素材时，用设计稿整屏图裁切代替，只用来验证流程
  python3 gen.py day_plan.json <ui_builder 目录> --theme day --idmap idmap.json --assets ...   # 白天主题（theme_map.py 出 idmap）
白天主题：页面写成 scenes/scene_day_<页名>.c（页名同黑夜）；节点 id 换成黑夜稿里对应节点的 id，design_hooks.c 的绑定不用改；
素材文件按像素内容去重（白天和黑夜一样的图只存一份）。scenes.c 每次按目录里已有的 scene_*.c 重写，两个主题的页面都登记。

生成
  design_ui/scenes/scene_<page>.c、design_ui/scenes/scenes.c（页面注册表）
  1024x600/assets/image/design/a/<图层名拼音，自动名的用外形签名>.png
"""
import json, sys, os, io, base64, argparse, re, glob as _glob
from PIL import Image

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
from genfonts import build_font_map


def c_str(s):
    return '"' + s.replace('\\', '\\\\').replace('"', '\\"').replace('\n', '\\n') + '"'


AUTO_NAME = re.compile(r'^(组|矩形|圆形|蒙版组|蒙版备份|路径|形状|编组|椭圆|多边形|直线|容器|图层|矢量|位图|布尔|线条|指针|Rectangle|Ellipse|Group|Vector|Frame|Line|Path|Mask)[\s\d（）()边框]*$|^[0-9a-f]{20,}$|^\d+$')


def readable(label, sig):
    """素材文件名：MasterGo 图层名转成 ASCII（中文转拼音）；自动图层名（圆形 85 之类）和取不到名字的，用外形签名"""
    label = (label or '').strip()
    if not label or AUTO_NAME.match(label):
        return sig
    try:
        from pypinyin import lazy_pinyin
    except ImportError:
        return sig
    parts = []
    for tok in re.split(r'[^0-9A-Za-z\u4e00-\u9fff]+', label):
        if tok:
            parts.append(''.join(x.capitalize() if i else x for i, x in enumerate(lazy_pinyin(tok))) if re.search(r'[\u4e00-\u9fff]', tok) else tok)
    s = re.sub(r'_+', '_', '_'.join(parts).lower()).strip('_')
    if len(s) > 40:
        s = s[:40].rsplit('_', 1)[0] or s[:40]
    return s or sig


def hex_rgb(h):
    return int(h.lstrip('#')[:6], 16) if h else 0


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument('plan'); ap.add_argument('ui')
    ap.add_argument('--registry-only', action='store_true', help='只按目录里现有的 scene_*.c 重写 scenes.c（plan 参数随便给一个存在的文件）')
    ap.add_argument('--assets', nargs='*'); ap.add_argument('--standin')
    ap.add_argument('--theme', choices=['night', 'day'], default='night')
    ap.add_argument('--idmap', help='theme_map.py 的输出：{页名: {本主题节点 id: 黑夜节点 id}}')
    ap.add_argument('--font-plan', help='字号归并按这份 plan（黑夜 + 白天合并后的，同 genfonts 用的那份）算，白天页才不会选到字库里没有的字号')
    ap.add_argument('--standin-missing', help='有 --assets 时，没导到的素材用整屏图裁切顶替（只用来预览，别提交）')
    a = ap.parse_args()
    if a.registry_only:
        write_registry(f'{a.ui}/design_ui/scenes'); return
    day = a.theme == 'day'
    idmap = json.load(open(a.idmap)) if a.idmap else {}
    plan = json.load(open(a.plan))
    adir = f'{a.ui}/1024x600/assets/image/design/a'
    os.makedirs(adir, exist_ok=True)
    sdir = f'{a.ui}/design_ui/scenes'
    os.makedirs(sdir, exist_ok=True)

    import hashlib
    sizes = {}   # sig -> (w, h)
    fname = {}   # sig -> 素材文件名（不含 .png）；内容和已有文件逐像素相同时指向已有的
    by_pix = {}
    for fp in _glob.glob(f'{adir}/*.png'):
        im0 = Image.open(fp).convert('RGBA')
        by_pix.setdefault(hashlib.md5(im0.tobytes() + repr(im0.size).encode()).hexdigest(), os.path.basename(fp)[:-4])

    def put(sig, im, label=None):
        h = hashlib.md5(im.tobytes() + repr(im.size).encode()).hexdigest()
        if h in by_pix:
            fname[sig] = by_pix[h]
        else:
            # 签名相同、像素不同的（白天和黑夜外形一样但颜色不同）绝不能覆盖已有文件：换个名字存
            base = name = readable(label, sig)
            if os.path.exists(f"{adir}/{name}.png"):
                name = f"{base}_{a.theme}"
                k = 2
                while os.path.exists(f"{adir}/{name}.png"):
                    name = f"{base}_{a.theme}{k}"; k += 1
            im.save(f"{adir}/{name}.png", optimize=True)
            by_pix[h] = fname[sig] = name
        sizes[sig] = im.size

    if a.assets:
        for fn in a.assets:
            for it in json.load(open(fn))['assets']:
                put(it['sig'], Image.open(io.BytesIO(base64.b64decode(it['png']))).convert('RGBA'), it.get('name'))
        if a.standin_missing:
            shots = {x['id']: Image.open(io.BytesIO(base64.b64decode(x['png']))).convert('RGBA')
                     for x in json.load(open(a.standin_missing))['screens'] if x.get('png')}
            for name, pg in plan['pages'].items():
                for it in pg['items']:
                    if it['kind'] == 'img' and it['sig'] not in sizes and pg['id'] in shots:
                        x, y, w, h = [max(0, int(round(v))) for v in (it['rx'], it['ry'], it['rw'], it['rh'])]
                        put(it['sig'], shots[pg['id']].crop((x, y, x + max(w, 1), y + max(h, 1))))
    elif a.standin:
        shots = {x['id']: Image.open(io.BytesIO(base64.b64decode(x['png']))).convert('RGBA')
                 for x in json.load(open(a.standin))['screens']}
        for name, pg in plan['pages'].items():
            for it in pg['items']:
                if it['kind'] == 'img' and it['sig'] not in sizes and pg['id'] in shots:
                    x, y, w, h = [max(0, int(round(v))) for v in (it['rx'], it['ry'], it['rw'], it['rh'])]
                    im = shots[pg['id']].crop((x, y, x + max(w, 1), y + max(h, 1)))
                    put(it['sig'], im)

    if a.assets and not a.standin_missing:
        open(f'{adir}/READY', 'w').write('1')   # 引擎据此判断素材已到位
    decor = {}
    dp = os.path.join(os.path.dirname(os.path.abspath(__file__)), 'decor_day.json' if day else 'decor.json')
    if os.path.exists(dp):
        decor = json.load(open(dp))
    fmap = build_font_map(json.load(open(a.font_plan)) if a.font_plan else plan)   # 文字节点 id -> (字号, 样式码)，和 genfonts 用同一份
    regs = []
    imap_all = idmap
    for name, pg in plan['pages'].items():
        imap = imap_all.get(name, {})
        cname = lambda i: imap.get(i, i)          # 条目 id（白天主题换成黑夜稿里对应节点的 id）
        sym = ('day_' + name) if day else name
        rows = []
        for di, dr in enumerate(decor.get(name, [])):      # 面板垫在最底下（id = decor0、decor1…，运行时按行高亮）
            f = dict(kind=1, align=0, opa=255, ellipse=0, has_fill=1, has_stroke=1, fill_a=dr.get('fill_a', 255), stroke_a=dr.get('stroke_a', 255), sw=dr.get('sw', 1), bi=0, size=0,
                     x=dr['x'], y=dr['y'], w=dr['w'], h=dr['h'], radius=dr.get('radius', 0), fill=hex_rgb(dr['fill']), stroke=hex_rgb(dr['stroke']), color=0,
                     text='NULL', src='NULL', id=c_str('decor%d' % di), cx=0, cy=0, cw=0, ch=0, cr=0, has_clip=0, role=0,
                     grad_dir=1 if dr.get('fill2') else 0, fill2=hex_rgb(dr.get('fill2', '#000000')))
            rows.append(f)
        for it in pg['items']:
            opa = int(round(255 * it.get('opa', 1)))
            f = dict(kind=0, align=0, opa=opa, ellipse=0, has_fill=0, has_stroke=0, fill_a=255, stroke_a=255, sw=0, bi=0, size=0,
                     x=0, y=0, w=0, h=0, radius=0, fill=0, stroke=0, color=0, text='NULL', src='NULL', id=c_str(cname(it['id'])),
                     cx=0, cy=0, cw=0, ch=0, cr=0, has_clip=0, role=int(it.get('role') or 0), grad_dir=0, fill2=0)
            if it['kind'] == 'img':
                sig = it['sig']
                if sig not in sizes:
                    continue
                f['kind'] = 0; f['src'] = c_str(f'design/a/{fname[sig]}.png')
                rw, rh = it['rw'], it['rh']
                pw, ph = sizes[sig]
                if abs(pw - round(rw)) <= 1 and abs(ph - round(rh)) <= 1:
                    f['x'], f['y'] = round(it['rx']), round(it['ry'])
                elif abs(pw - round(it['w'])) <= 1 and abs(ph - round(it['h'])) <= 1:
                    f['x'], f['y'] = round(it['x']), round(it['y'])
                else:
                    # 旋转 / 描边虚线圈等：导出的 PNG 尺寸和 bbox、渲染框都对不上，按渲染框中心居中
                    f['x'], f['y'] = round(it['rx'] + rw / 2 - pw / 2), round(it['ry'] + rh / 2 - ph / 2)
                f['w'], f['h'] = sizes[sig]
                if it.get('clip'):
                    cl = it['clip']
                    f['has_clip'] = 1; f['cx'], f['cy'], f['cw'], f['ch'], f['cr'] = [int(round(v)) for v in cl]
            elif it['kind'] == 'arc':
                f['kind'] = 3; d = it['d']
                f['x'], f['y'] = round(it['cx'] - d / 2), round(it['cy'] - d / 2)
                f['w'] = f['h'] = round(d)
                f['sw'] = int(max(1, round(it['sw']))); f['color'] = hex_rgb(it['color'])
            elif it['kind'] == 'rect':
                f['kind'] = 1
                f['x'], f['y'], f['w'], f['h'] = [int(round(it[k])) for k in ('x', 'y', 'w', 'h')]
                r = it.get('radius') or 0
                f['radius'] = int(round(r if isinstance(r, (int, float)) else (r.get('tl', 0) if isinstance(r, dict) else 0)))
                f['ellipse'] = 1 if it.get('shape') == 'ELLIPSE' else 0
                if it.get('fill'):
                    f['has_fill'] = 1; f['fill'] = hex_rgb(it['fill'][0]); f['fill_a'] = it['fill'][1]
                if it.get('stroke') and it.get('sw'):
                    f['has_stroke'] = 1; f['stroke'] = hex_rgb(it['stroke'][0]); f['stroke_a'] = it['stroke'][1]
                    f['sw'] = int(max(1, round(it['sw'])))
                if not f['has_fill'] and not f['has_stroke']:
                    continue
            else:
                f['kind'] = 2
                f['x'], f['y'], f['w'], f['h'] = [int(round(it[k])) for k in ('x', 'y', 'w', 'h')]
                f['size'], f['bi'] = fmap[it['id']]
                f['color'] = hex_rgb(it['color']); f['text'] = c_str(it['text'])
                f['align'] = {'CENTER': 1, 'RIGHT': 2}.get(it.get('align'), 0)
            rows.append(f)
        with open(f'{sdir}/scene_{sym}.c', 'w', encoding='utf-8') as o:
            o.write(f'/* 由 tools/design_gen/gen.py 生成，不要手改（设计稿容器 {pg["id"]}{"，白天主题" if day else ""}）*/\n#include "design_scene.h"\n\n')
            o.write(f'static const sc_item_t items_{sym}[] = {{\n')
            for f in rows:
                o.write('    { %(kind)d, %(align)d, %(opa)d, %(ellipse)d, %(has_fill)d, %(has_stroke)d, %(fill_a)d, %(stroke_a)d, %(sw)d, %(bi)d, %(size)d, '
                        '%(x)d, %(y)d, %(w)d, %(h)d, %(radius)d, 0x%(fill)06x, 0x%(stroke)06x, 0x%(color)06x, %(text)s, %(src)s, %(id)s, '
                        '%(cx)d, %(cy)d, %(cw)d, %(ch)d, %(cr)d, %(has_clip)d, %(role)d, %(grad_dir)d, 0x%(fill2)06x },\n' % f)
            o.write('};\n')
            o.write(f'const sc_page_t scene_{sym} = {{ "{name}", items_{sym}, {len(rows)} }};\n')
        regs.append(sym)
        print(f'{sym:18s} {len(rows):4d} 条')
    write_registry(sdir)


def write_registry(sdir):
    # scenes.c：按目录里现有的 scene_*.c 重写（黑夜 scene_<页>，白天 scene_day_<页>），两个主题都登记
    have = sorted(os.path.basename(f)[6:-2] for f in _glob.glob(f'{sdir}/scene_*.c'))
    night_syms = [n for n in have if not n.startswith('day_')]
    day_syms = [n for n in have if n.startswith('day_')]
    with open(f'{sdir}/scenes.c', 'w', encoding='utf-8') as o:
        o.write('/* 由 tools/design_gen/gen.py 生成，不要手改 */\n#include <string.h>\n#include "design_scene.h"\n#include "design_theme.h"\n\n')
        for n in have: o.write(f'extern const sc_page_t scene_{n};\n')
        o.write('\nstatic const sc_page_t *const all_night[] = {\n' + ''.join(f'    &scene_{n},\n' for n in night_syms) + '};\n')
        o.write('\nstatic const sc_page_t *const all_day[] = {\n' + (''.join(f'    &scene_{n},\n' for n in day_syms) or '    NULL,\n') + '};\n')
        o.write('''
static const sc_page_t *lookup(const sc_page_t *const *tab, unsigned n, const char *name)
{
    for (unsigned i = 0; i < n; i++)
        if (tab[i] && !strcmp(tab[i]->name, name))
            return tab[i];
    return NULL;
}

/* 白天主题缺这一页（素材没装全）时退回黑夜版，不会黑屏 */
const sc_page_t *design_scene_find_theme(const char *name, int theme)
{
    const sc_page_t *p = NULL;
    if (theme == DESIGN_THEME_DAY)
        p = lookup(all_day, sizeof all_day / sizeof all_day[0], name);
    return p ? p : lookup(all_night, sizeof all_night / sizeof all_night[0], name);
}

const sc_page_t *design_scene_find(const char *name)
{
    return design_scene_find_theme(name, design_theme_get());
}
''')


if __name__ == '__main__':
    main()
