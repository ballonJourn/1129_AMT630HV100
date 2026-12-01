#!/usr/bin/env python3
"""步骤 3：plan.json + 导出的素材 -> 页面数据 C 文件 + PNG 素材。

  python3 gen.py out/plan.json <ui_builder 目录> --assets mastergo_assets_*_p*.json [...]
  python3 gen.py out/plan.json <ui_builder 目录> --standin mastergo_screens_*.json   # 没有真素材时，用设计稿整屏图裁切代替，只用来验证流程

生成
  design_ui/scenes/scene_<page>.c、design_ui/scenes/scenes.c（页面注册表）
  1024x600/assets/image/design/a/<签名>.png
"""
import json, sys, os, io, base64, argparse, re
from PIL import Image

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
from genfonts import font_size, style_of


def c_str(s):
    return '"' + s.replace('\\', '\\\\').replace('"', '\\"').replace('\n', '\\n') + '"'


def hex_rgb(h):
    return int(h.lstrip('#')[:6], 16) if h else 0


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument('plan'); ap.add_argument('ui')
    ap.add_argument('--assets', nargs='*'); ap.add_argument('--standin')
    a = ap.parse_args()
    plan = json.load(open(a.plan))
    adir = f'{a.ui}/1024x600/assets/image/design/a'
    os.makedirs(adir, exist_ok=True)
    sdir = f'{a.ui}/design_ui/scenes'
    os.makedirs(sdir, exist_ok=True)

    sizes = {}   # sig -> (w, h)
    if a.assets:
        for fn in a.assets:
            for it in json.load(open(fn))['assets']:
                im = Image.open(io.BytesIO(base64.b64decode(it['png']))).convert('RGBA')
                im.save(f"{adir}/{it['sig']}.png", optimize=True)
                sizes[it['sig']] = im.size
    elif a.standin:
        shots = {x['id']: Image.open(io.BytesIO(base64.b64decode(x['png']))).convert('RGBA')
                 for x in json.load(open(a.standin))['screens']}
        for name, pg in plan['pages'].items():
            for it in pg['items']:
                if it['kind'] == 'img' and it['sig'] not in sizes and pg['id'] in shots:
                    x, y, w, h = [max(0, int(round(v))) for v in (it['rx'], it['ry'], it['rw'], it['rh'])]
                    im = shots[pg['id']].crop((x, y, x + max(w, 1), y + max(h, 1)))
                    im.save(f"{adir}/{it['sig']}.png"); sizes[it['sig']] = im.size

    if a.assets:
        open(f'{adir}/READY', 'w').write('1')   # 引擎据此判断素材已到位
    decor = {}
    dp = os.path.join(os.path.dirname(os.path.abspath(__file__)), 'decor.json')
    if os.path.exists(dp):
        decor = json.load(open(dp))
    regs = []
    for name, pg in plan['pages'].items():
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
                     x=0, y=0, w=0, h=0, radius=0, fill=0, stroke=0, color=0, text='NULL', src='NULL', id=c_str(it['id']),
                     cx=0, cy=0, cw=0, ch=0, cr=0, has_clip=0, role=int(it.get('role') or 0), grad_dir=0, fill2=0)
            if it['kind'] == 'img':
                sig = it['sig']
                if sig not in sizes:
                    continue
                f['kind'] = 0; f['src'] = c_str(f'design/a/{sig}.png')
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
                size, cjk = font_size(it['text'], it['h'], it.get('style'))
                f['size'] = size; f['bi'] = 1 if style_of(it['text'], size, cjk) == 'BI' else 0
                f['color'] = hex_rgb(it['color']); f['text'] = c_str(it['text'])
                f['align'] = {'CENTER': 1, 'RIGHT': 2}.get(it.get('align'), 0)
            rows.append(f)
        with open(f'{sdir}/scene_{name}.c', 'w', encoding='utf-8') as o:
            o.write(f'/* 由 tools/design_gen/gen.py 生成，不要手改（设计稿容器 {pg["id"]}）*/\n#include "design_scene.h"\n\n')
            o.write(f'static const sc_item_t items_{name}[] = {{\n')
            for f in rows:
                o.write('    { %(kind)d, %(align)d, %(opa)d, %(ellipse)d, %(has_fill)d, %(has_stroke)d, %(fill_a)d, %(stroke_a)d, %(sw)d, %(bi)d, %(size)d, '
                        '%(x)d, %(y)d, %(w)d, %(h)d, %(radius)d, 0x%(fill)06x, 0x%(stroke)06x, 0x%(color)06x, %(text)s, %(src)s, %(id)s, '
                        '%(cx)d, %(cy)d, %(cw)d, %(ch)d, %(cr)d, %(has_clip)d, %(role)d, %(grad_dir)d, 0x%(fill2)06x },\n' % f)
            o.write('};\n')
            o.write(f'const sc_page_t scene_{name} = {{ "{name}", items_{name}, {len(rows)} }};\n')
        regs.append(name)
        print(f'{name:14s} {len(rows):4d} 条')
    with open(f'{sdir}/scenes.c', 'w', encoding='utf-8') as o:
        o.write('/* 由 tools/design_gen/gen.py 生成，不要手改 */\n#include <string.h>\n#include "design_scene.h"\n\n')
        for n in regs: o.write(f'extern const sc_page_t scene_{n};\n')
        o.write('\nstatic const sc_page_t *const all[] = {\n' + ''.join(f'    &scene_{n},\n' for n in regs) + '};\n')
        o.write('\nconst sc_page_t *design_scene_find(const char *name)\n{\n    for (unsigned i = 0; i < sizeof all / sizeof all[0]; i++)\n        if (!strcmp(all[i]->name, name))\n            return all[i];\n    return NULL;\n}\n')


if __name__ == '__main__':
    main()
