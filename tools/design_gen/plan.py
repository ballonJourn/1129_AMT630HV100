#!/usr/bin/env python3
"""步骤 1：从 MasterGo 导出的 slices JSON 规划页面。

  python3 plan.py <mastergo_slices_*.json> [out_dir=out] [带 path 字段的 slices json]

输出
  out/plan.json              每页按 z 序的条目：img（要导出的图形素材）/ rect（原生圆角矩形）/ text（文字）
  out/mastergo_export_assets.js   在 MasterGo 控制台运行，导出 plan 里所有素材的 PNG（只读）

分类规则（每页自上而下遍历，隐藏的跳过）：
  TEXT                       -> text（原生标签）
  子树里没有文字：
    整屏背景矩形              -> 跳过（用页面背景渐变）
    含矢量 / 图片填充 / 渐变 / 阴影 / 实例  -> img（整节点导成 PNG）
    其余（纯色矩形 / 椭圆）    -> rect
  子树里有文字                -> 向下递归；自己是纯色 / 描边框就先画一个 rect
素材按「子树签名」去重：外形完全相同的只导一次。
"""
import json, sys, os, hashlib, re

NIGHT = {  # 黑夜稿：容器 id -> 页面名
    '84:8135': 'home_comfort', '80:01999': 'home_eco', '80:01378': 'home_sport',
    '80:02427': 'home_nolink', '80:02782': 'home_call',
    '84:5376': 'link_wait', '84:5559': 'link_nav', '84:6005': 'reverse', '84:6173': 'dvr',
    '88:5015': 'set_lang', '24:02189': 'set_volume', '35:5151': 'set_bt', '39:1883': 'set_display',
    '39:2364': 'set_time', '43:5511': 'set_unit', '43:5891': 'set_bright', '43:7689': 'set_system',
    '104:09998': 'set_ota', '104:12012': 'set_fault', '104:13176': 'ota_hmi',
    '84:5715': 'status',
    '39:14196': 'music', '43:0989': 'music_call', '43:2064': 'music_hangup',
}
EXPORT_INCLUDES_OWN_OPACITY = True
VEC = {'PEN', 'BOOLEAN_OPERATION', 'POLYGON', 'LINE', 'STAR'}


def page_name(cid, cname, pages_map):
    """容器 id -> 页面名：外部 pages.json（{容器id: 名字}）优先，其次内置的这套 UI，最后自动命名 page_<id>"""
    if pages_map is not None:
        return pages_map.get(cid)
    if USE_BUILTIN_PAGES:
        return NIGHT.get(cid)
    return 'page_' + re.sub(r'[^0-9A-Za-z]+', '_', cid)



def parents_from_field(children):
    """新导出（v5）每个图层直接带真实的 parent id；容器的直接子节点 parent = 容器 id（不在 nodes 里 -> 根）"""
    return {k['id']: (k['parent'] if 'parent' in k else k.get('parentId')) for k in children}


def parents_from_paths(children):
    """用 path（名字用 " / " 连接）还原真正的父子关系。
    注意：导出的 depth 是按 path.split(" / ") 算的，图层名本身含 " / "（Settings / Nav Item、
    Motorcycle / Status Bar…）时 depth 会偏大，据此建树会把子图层挂到兄弟身上。path 本身没问题。"""
    last, parent = {}, {}
    for k in children:
        name, path = k['name'], k['path']
        suffix = ' / ' + name
        ppath = path[:-len(suffix)] if path.endswith(suffix) else None
        parent[k['id']] = last.get(ppath)
        last[path] = k['id']
    return parent


def build_tree(children, parents):
    nodes = {k['id']: dict(k, kids=[]) for k in children}
    root = []
    for k in children:
        n = nodes[k['id']]
        p = parents.get(k['id'])
        (nodes[p]['kids'] if p in nodes else root).append(n)
    return root


def subtree(n):
    yield n
    for c in n['kids']:
        yield from subtree(c)


def fills(n, key='fills'):
    return [f for f in (n.get(key) or []) if isinstance(f, dict) and f.get('visible', True) is not False]


def is_gradient(n):
    return any('GRADIENT' in f.get('type', '') for f in fills(n) + fills(n, 'strokes'))


def has_blur(n):
    """图层模糊 / 背景模糊（光晕）原生画不了，必须导成图；投影 / 内阴影只是修饰，原生控件不画它"""
    return any(e.get('type') in ('LAYER_BLUR', 'BACKGROUND_BLUR') for e in (n.get('effects') or []))


def is_complex(n):
    # 带描边的椭圆多半是圆弧（速度弧 / 电量弧；导出数据里没有弧的起止角），原生只能画整圆 -> 导成图
    ring = n['type'] == 'ELLIPSE' and bool(fills(n, 'strokes'))
    return (n['type'] in VEC or n['type'] == 'INSTANCE' or ring or has_blur(n) or is_gradient(n)
            or any(f.get('type') == 'IMAGE' for f in fills(n)))


def signature(n):
    """子树外形签名：相对节点原点的 (类型, 位置, 尺寸, 填充, 描边, 圆角, 透明度)，忽略名字和 id"""
    ox, oy = n['bbox']['x'], n['bbox']['y']
    parts = []
    for x in subtree(n):
        if not x['visible']:
            continue
        b = x['bbox']
        parts.append((x['type'], round(b['x'] - ox, 1), round(b['y'] - oy, 1), round(b['w'], 1), round(b['h'], 1),
                      json.dumps(x.get('fills'), sort_keys=True), json.dumps(x.get('strokes'), sort_keys=True),
                      x.get('radius'), x.get('opacity'), json.dumps(x.get('effects'), sort_keys=True)))
    return hashlib.sha1(repr(parts).encode()).hexdigest()[:12]


STYLES = {}     # 文字节点 id -> 标准化样式（来自 v5 导出的 textStyles；旧数据里的文字节点用 STYLES_JSON 补）


def norm_style(ts):
    """MasterGo textStyles 的第一段 -> {size, family, style, weight, italic}（字段结构以真实导出为准：
    textStyles[0].textStyle = {fontName:{family,style}, fontSize, fontWeight, lineHeightByPx, ...}）"""
    if not isinstance(ts, list) or not ts or not isinstance(ts[0], dict):
        return None
    st = ts[0].get('textStyle') or ts[0]
    fn = st.get('fontName') or {}
    size = st.get('fontSize')
    if not isinstance(size, (int, float)):
        return None
    return dict(size=size, family=fn.get('family'), style=fn.get('style'), weight=st.get('fontWeight'),
                italic='italic' in str(fn.get('style', '')).lower(), line_h=st.get('lineHeightByPx'))


def font_style(f):
    """v4.6 导出把样式放在 font 里：{size, family, style, weight, lineHeightPx}（style 如 'Medium Italic'）"""
    if not isinstance(f, dict) or not isinstance(f.get('size'), (int, float)):
        return None
    return dict(size=f['size'], family=f.get('family'), style=f.get('style'), weight=f.get('weight'),
                italic='italic' in str(f.get('style', '')).lower(), line_h=f.get('lineHeightPx'))


def text_style(n):
    ts = (n.get('textRaw') or {}).get('textStyles') or n.get('textStyles')
    return norm_style(ts) or font_style(n.get('font')) or STYLES.get(n['id'])


def solid(f):
    return f.get('color'), int(round(255 * (f.get('alpha', 1) if 'alpha' in f else 1)))


def own_stroke(n):
    """节点自己的描边。纯色直接用；渐变描边近似成起点色（原生控件画不了渐变描边），
    且只近似粗描边（>=2px，如导航选中框）；细渐变线（1px，如默认项的淡边）不画。"""
    ss = fills(n, 'strokes')
    if not ss or not n.get('strokeWeight'):
        return None
    st = ss[0]
    if st.get('type') == 'SOLID':
        return solid(st)
    if 'GRADIENT' in st.get('type', '') and n.get('strokeWeight', 0) >= 2 and st.get('stops'):
        return (st['stops'][0].get('color'), 204)
    return None


def plan_page(container, parents):
    items, eff_stack = [], []
    cx, cy = container['abs']['x'], container['abs']['y']

    def opa_of(n, parent_opa):
        return parent_opa * (n.get('opacity', 1) if isinstance(n.get('opacity', 1), (int, float)) else 1)

    def walk(n, parent_opa, clip=None, role=None):
        if not n['visible']:
            return
        opa = opa_of(n, parent_opa)
        b = n['bbox']
        if n.get('clip') and n['type'] != 'TEXT':
            rr = n.get('radius', 0)
            clip = (b['x'], b['y'], b['w'], b['h'], rr if isinstance(rr, (int, float)) else 0)
        # 速度弧：设计稿的「圆形 76」是底轨、「圆形 80」是进度（粗描边椭圆，导出数据里没有起止角，
        # 按仪表惯例 270°：左下 135° 顺时针到右下 45°）。画成原生圆弧，按车速变化。
        if n['type'] == 'ELLIPSE' and n['name'] in ('圆形 76', '圆形 80') and (n.get('strokeWeight') or 0) >= 10:
            rr = n.get('render') or {'x': b['x'], 'y': b['y'], 'w': b['w'], 'h': b['h']}   # 旋转后渲染框的中心 = 圆心
            st = fills(n, 'strokes')
            col = (st[0].get('color') or (st[0]['stops'][0]['color'] if st[0].get('stops') else '#ffffff')) if st else '#ffffff'
            items.append(dict(kind='arc', role=1 if n['name'] == '圆形 76' else 2, id=n['id'], name=n['name'],
                              cx=rr['x'] + rr['w'] / 2, cy=rr['y'] + rr['h'] / 2, d=b['w'], sw=n['strokeWeight'],
                              color=col, opa=round(opa, 3), arcRaw=n.get('arcRaw')))
            return
        # 功率箭头条：组 593001 里是两组各 10 个箭头（灰色底 + 绿色，绿色那组被裁成 98 宽显示 6 个），逐个单独成图，按功率显示前 N 个绿色
        if n['name'] == '组 593001' and n['type'] == 'GROUP':
            for k in n['kids']:
                walk(k, opa, clip, None)
            return
        if n['name'] in ('组 592999', '组 593000') and n['type'] == 'GROUP':
            for k in n['kids']:
                walk(k, opa, clip, 5 if n['name'] == '组 592999' else 6)
            return
        # 电量条：10 个格子（前几个亮，其余暗）各自单独成图，按电量切换亮暗
        if n['name'] == '容器 592787' and n['type'] == 'FRAME':
            for k in n['kids']:
                walk(k, opa, clip, 4)
            return
        r0 = n.get('render')
        if r0 and r0['w'] <= 1.5 and r0['h'] <= 1.5 and (b['w'] > 3 or b['h'] > 3):
            return   # 渲染范围几乎为 0：设计稿里实际不显示（被裁掉 / 透明）
        sub = list(subtree(n))
        has_text = any(x['type'] == 'TEXT' and x['visible'] for x in sub)

        if n['type'] == 'TEXT':
            f = fills(n)
            ta = (f[0].get('alpha', 1) if f else 1)
            items.append(dict(kind='text', id=n['id'], name=n['name'], text=n.get('text') or n['name'],
                              x=b['x'], y=b['y'], w=b['w'], h=b['h'],
                              color=(f[0].get('color') if f else '#ffffff') or '#ffffff',
                              align=n.get('align', 'LEFT'), opa=round(opa * ta, 3), style=text_style(n)))
            return
        if not has_text:
            full_bg = b['w'] >= 1000 and b['h'] >= 500 and n['type'] in ('RECTANGLE', 'FRAME', 'GROUP') \
                and not any(f.get('type') == 'IMAGE' for x in sub for f in fills(x))
            if full_bg or n['name'] == 'bg':
                return
            if any(is_complex(x) for x in sub):
                r = n.get('render') or {'x': b['x'], 'y': b['y'], 'w': b['w'], 'h': b['h']}
                items.append(dict(kind='img', sig=n.get('rasterSig') or signature(n), id=n['id'], name=n['name'],
                                  x=b['x'], y=b['y'], w=b['w'], h=b['h'],
                                  rx=r['x'], ry=r['y'], rw=r['w'], rh=r['h'],
                                  # 导出的 PNG 已经带上节点自己的透明度，只再叠上祖先的（否则重复变淡）
                                  opa=round(parent_opa if EXPORT_INCLUDES_OWN_OPACITY else opa, 3)))
                if role: items[-1]['role'] = role
                if n['name'] == '指针': items[-1]['role'] = 3      # 速度指针：按车速绕中心旋转
                if clip and (r['x'] < clip[0] - 1 or r['y'] < clip[1] - 1 or r['x'] + r['w'] > clip[0] + clip[2] + 1 or r['y'] + r['h'] > clip[1] + clip[3] + 1):
                    items[-1]['clip'] = list(clip)   # 素材超出所在裁剪框：设计稿里被裁掉（圆角画面、光晕…）
                return
            f = fills(n); s = fills(n, 'strokes')
            if f or s:
                items.append(dict(kind='rect', id=n['id'], name=n['name'], shape=n['type'],
                                  x=b['x'], y=b['y'], w=b['w'], h=b['h'], radius=n.get('radius', 0),
                                  fill=(solid(f[0]) if f and f[0].get('type') == 'SOLID' else None),
                                  stroke=(solid(s[0]) if s and s[0].get('type') == 'SOLID' else None),
                                  sw=n.get('strokeWeight', 0), opa=round(opa, 3)))
            for k in n['kids']:        # 组 / 框里的子形状（滑条的轨道、填充、旋钮…）逐个画
                walk(k, opa, clip)
            return
        # 有文字：自己带填充 / 描边的框（含组件实例）就先画一个原生矩形
        full_page = b['w'] >= 1000 and b['h'] >= 500      # 整页的外层实例 / 框（设计稿里 3.2、3.3 把 3.1 整页嵌进来）的填充是白色占位，不是背景
        if not full_page and n['type'] in ('RECTANGLE', 'FRAME', 'INSTANCE', 'GROUP') and not any(f.get('type') == 'IMAGE' for f in fills(n)):
            f = fills(n)
            fill = solid(f[0]) if f and f[0].get('type') == 'SOLID' else None
            # 组件实例自己的填充是主组件留下的占位（白天稿导航项是 #020202），真正的底在盖住它的同大小子框里：这时不画实例的填充
            if fill and any(k['visible'] and k['type'] in ('FRAME', 'RECTANGLE', 'GROUP', 'INSTANCE') and fills(k)
                            and abs(k['bbox']['w'] - b['w']) <= 1 and abs(k['bbox']['h'] - b['h']) <= 1
                            and abs(k['bbox']['x'] - b['x']) <= 1 and abs(k['bbox']['y'] - b['y']) <= 1 for k in n['kids']):
                fill = None
            stroke = own_stroke(n)
            # 导航项：设计稿里有的页面把「选中状态」实例的文字改成了灰色（实际没选中，也没有选中框），
            # 组件的描边数据却还是选中样式。只有文字是高亮青色时才画渐变描边。
            if stroke and n['type'] == 'INSTANCE' and any(st.get('type') != 'SOLID' for st in fills(n, 'strokes')):
                if not any(x['type'] == 'TEXT' and x['visible'] and any(ff.get('color') == '#1afcfc' for ff in fills(x)) for x in sub):
                    stroke = None
            if fill or stroke:
                items.append(dict(kind='rect', id=n['id'], name=n['name'], shape=n['type'],
                                  x=b['x'], y=b['y'], w=b['w'], h=b['h'], radius=n.get('radius', 0),
                                  fill=fill, stroke=stroke, sw=n.get('strokeWeight', 0), opa=round(opa, 3)))
        for k in n['kids']:
            walk(k, opa, clip)

    for r in build_tree(container['children'], parents):
        walk(r, 1.0, None)
    return items


PAGES_MAP = None
USE_BUILTIN_PAGES = False


def load_styles(path):
    """从 v5 导出（mastergo_layers_*.json）里取每个文字节点的样式，给只有旧导出的页面补真实字号 / 字重"""
    for c in json.load(open(path))['containers']:
        for k in c['children']:
            if k['type'] == 'TEXT':
                st = norm_style((k.get('textRaw') or {}).get('textStyles'))
                if st:
                    STYLES[k['id']] = st


def main():
    global PAGES_MAP, USE_BUILTIN_PAGES
    if os.environ.get('STYLES_JSON'):
        load_styles(os.environ['STYLES_JSON'])
    if os.environ.get('PAGES_JSON'):
        PAGES_MAP = json.load(open(os.environ['PAGES_JSON']))   # {容器id: 页面名}，下一套 UI 用
    src = sys.argv[1]
    out = sys.argv[2] if len(sys.argv) > 2 else 'out'
    paths_src = sys.argv[3] if len(sys.argv) > 3 else src   # 带 path 字段的导出（v4.0；v4.1 起为省体积不再存 path）
    os.makedirs(out, exist_ok=True)
    d = json.load(open(src))
    pdoc = json.load(open(paths_src))
    parents_by_container = {}
    for c in pdoc['containers']:
        if not c['children']:
            continue
        if 'parent' in c['children'][0] or 'parentId' in c['children'][0]:
            parents_by_container[c['id']] = parents_from_field(c['children'])
        elif 'path' in c['children'][0]:
            parents_by_container[c['id']] = parents_from_paths(c['children'])
    for c in d['containers']:                       # 数据文件自己带 parent 时不需要第三个参数
        if c['id'] not in parents_by_container and c['children'] and ('parent' in c['children'][0] or 'parentId' in c['children'][0]):
            parents_by_container[c['id']] = parents_from_field(c['children'])
    USE_BUILTIN_PAGES = any(c['id'] in NIGHT for c in d['containers'])   # 认得这套 UI 的容器就只处理黑夜稿；不认得（下一套 UI）就全部自动命名
    meta = d.get('meta', {})
    own_opa = meta.get('exportIncludesOwnOpacity')      # True/False/None（None = 没探测出来，按这套 UI 实测的 True）
    global EXPORT_INCLUDES_OWN_OPACITY
    EXPORT_INCLUDES_OWN_OPACITY = True if own_opa is None else bool(own_opa)
    pages, assets = {}, {}
    for c in d['containers']:
        name = page_name(c['id'], c['name'], PAGES_MAP)
        if not name:
            continue
        its = plan_page(c, parents_by_container[c['id']])
        pages[name] = dict(id=c['id'], w=c['abs']['w'], h=c['abs']['h'], origin=[c['abs']['x'], c['abs']['y']], items=its)
        for it in its:
            if it['kind'] == 'img':
                assets.setdefault(it['sig'], dict(id=it['id'], name=it['name'], w=it['w'], h=it['h'], uses=0))['uses'] += 1
    json.dump(dict(pages=pages, assets=assets), open(f'{out}/plan.json', 'w'), ensure_ascii=False)
    ids = {a['id']: sig for sig, a in assets.items()}
    js = open(os.path.join(os.path.dirname(os.path.abspath(__file__)), 'export_assets.js.tpl'), encoding='utf-8').read()
    open(f'{out}/mastergo_export_assets.js', 'w', encoding='utf-8').write(js.replace('__IDS__', json.dumps(ids)))
    n_items = sum(len(p['items']) for p in pages.values())
    print(f'{len(pages)} 页, {n_items} 条, 素材 {len(assets)} 个 (像素 {sum(a["w"]*a["h"] for a in assets.values()):.0f})')


if __name__ == '__main__':
    main()
