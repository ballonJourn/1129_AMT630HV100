#!/usr/bin/env python3
"""白天稿 -> 黑夜稿的节点 id 对应表：让 design_hooks.c 里按黑夜稿 id 写的数据绑定，白天页面不改就能用。

  python3 theme_map.py <mastergo_slices_*.json> <night_pages.json> <day_pages.json> <out_idmap.json> [night_plan.json day_plan.json]

night_pages.json / day_pages.json 都是 {容器 id: 页面名}（同 plan.py 的 PAGES_JSON）。
设计稿里白天、黑夜是各自独立复制的图层，节点 id 完全不同，但图层树的名字路径一致（容器名里的「白天 / 黑夜」不算）。
对应方法：每页把每个节点的「路径（去掉容器名那一段）」当 key，同 key 的按先序出现的次序配对。
输出 {页面名: {白天节点 id: 黑夜节点 id}}，没配上的不在表里（白天页自己的 id 照用）。
给了两份 plan.json 时再补一轮兜底（白天稿把整页嵌套了一层、图层名改过的节点路径对不上）：
同页里同类型、同名（文字则同内容）、位置相差 ≤ 30px、尺寸相差 ≤ 25% 的最近一对。
"""
import json, sys, collections


def keys(container):
    """先序列表 -> [(节点 id, key)]；key = (去掉第一段的 path, 同 path 里的第几个)"""
    seen = collections.Counter()
    out = []
    for e in container.get('children', []):
        p = e.get('path')
        if not p:
            continue
        rest = p.split(' / ', 1)[1] if ' / ' in p else p
        k = (rest, e['type'])
        out.append((e['id'], (k, seen[k])))
        seen[k] += 1
    return out


def center(it):
    return it['x'] + it['w'] / 2, it['y'] + it['h'] / 2


def fallback(day_items, night_items, taken_day, taken_night):
    """没按路径配上的 plan 条目：同类型 + 同名（文字则同内容）+ 位置 / 尺寸接近，按距离从近到远一对一配"""
    cands = []
    for d in day_items:
        if d['id'] in taken_day or d['kind'] not in ('text', 'img', 'rect'):
            continue
        for n in night_items:
            if n['id'] in taken_night or n['kind'] != d['kind']:
                continue
            if d['kind'] == 'text':
                if d['text'] != n['text']:
                    continue
            elif d.get('name') != n.get('name'):
                continue
            (dx, dy), (nx, ny) = center(d), center(n)
            dist = ((dx - nx) ** 2 + (dy - ny) ** 2) ** 0.5
            if dist > 30:
                continue
            if d['kind'] != 'text' and (abs(d['w'] - n['w']) > 0.25 * max(n['w'], 1) or abs(d['h'] - n['h']) > 0.25 * max(n['h'], 1)):
                continue
            cands.append((dist, d['id'], n['id']))
    got = {}
    for dist, di, ni in sorted(cands):
        if di in got or ni in taken_night:
            continue
        got[di] = ni; taken_night.add(ni)
    return got


def main():
    src, npg, dpg, outp = sys.argv[1:5]
    nplan = json.load(open(sys.argv[5]))['pages'] if len(sys.argv) > 6 else None
    dplan = json.load(open(sys.argv[6]))['pages'] if len(sys.argv) > 6 else None
    d = json.load(open(src))
    night = json.load(open(npg)); day = json.load(open(dpg))
    cts = {c['id']: c for c in d['containers']}
    byname_night = {}
    for cid, name in night.items():
        byname_night[name] = cts[cid]
    res, report = {}, []
    for cid, name in day.items():
        n = byname_night.get(name)
        if n is None:
            continue
        nk = {k: i for i, k in keys(n)}
        m = {}
        for i, k in keys(cts[cid]):
            if k in nk:
                m[i] = nk[k]
        tot = len(keys(cts[cid]))
        extra = 0
        if nplan and name in nplan and name in dplan:
            dit, nit = dplan[name]['items'], nplan[name]['items']
            plan_day_ids = {i['id'] for i in dit}
            got = fallback(dit, nit, {i for i in m if i in plan_day_ids}, {v for v in m.values()})
            m.update(got); extra = len(got)
        res[name] = m
        report.append((name, len(m), tot, len(nk), extra))
    json.dump(res, open(outp, 'w'), ensure_ascii=False)
    for name, a, t, nn, ex in report:
        print(f'{name:14s} 白天节点 {t:4d}  配上 {a:4d}（兜底 {ex:3d}）  黑夜节点 {nn:4d}')


if __name__ == '__main__':
    main()
