#!/usr/bin/env python3
"""theme_map.py：按图层路径配对 + 同名同位置兜底。用合成数据，不依赖设计稿导出。"""
import sys, os
sys.path.insert(0, os.path.join(os.path.dirname(os.path.abspath(__file__)), '..', '..', 'design_gen'))
import theme_map as tm

def child(i, path, t='FRAME'):
    return {'id': i, 'path': path, 'type': t}

night = {'children': [child('n1', 'C / 仪表 / 100', 'TEXT'), child('n2', 'C / 仪表 / 圆形'), child('n3', 'C / 仪表 / 圆形')]}
day   = {'children': [child('d1', 'D / 仪表 / 100', 'TEXT'), child('d2', 'D / 仪表 / 圆形'), child('d3', 'D / 仪表 / 圆形'), child('d4', 'D / 多出来的')]}
nk = {k: i for i, k in tm.keys(night)}
m = {i: nk[k] for i, k in tm.keys(day) if k in nk}
assert m == {'d1': 'n1', 'd2': 'n2', 'd3': 'n3'}, m          # 同路径同类型按先序配；容器名那一段不参与；多出来的不配

def it(i, kind, name, x, y, w, h, text=None):
    return {'id': i, 'kind': kind, 'name': name, 'x': x, 'y': y, 'w': w, 'h': h, 'text': text}
dn = [it('d1', 'text', 'a', 100, 100, 50, 20, '中 文'), it('d2', 'img', '矩形 66', 400, 200, 384, 76), it('d3', 'img', '远', 0, 0, 10, 10)]
nn = [it('n1', 'text', 'a', 104, 96, 50, 20, '中 文'), it('n2', 'img', '矩形 66', 400, 190, 384, 76), it('n3', 'img', '远', 300, 300, 10, 10),
      it('n4', 'text', 'a', 100, 100, 50, 20, 'English')]
got = tm.fallback(dn, nn, set(), set())
assert got == {'d1': 'n1', 'd2': 'n2'}, got                  # 文字要同内容；位置差 > 30px 的不配；已被占用的不重复配
got2 = tm.fallback(dn, nn, {'d1'}, {'n1'})
assert got2 == {'d2': 'n2'}, got2
print('ALL TESTS PASSED (theme_map)')
