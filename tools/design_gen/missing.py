#!/usr/bin/env python3
"""只导缺的素材：python3 missing.py out/plan.json <已有的 mastergo_assets_*.json...> -> out/mastergo_export_missing.js"""
import json, sys, os
plan = json.load(open(sys.argv[1]))
have = set()
for fn in sys.argv[2:]:
    have |= {a['sig'] for a in json.load(open(fn))['assets']}
ids = {a['id']: sig for sig, a in plan['assets'].items() if sig not in have}
tpl = open(os.path.join(os.path.dirname(os.path.abspath(__file__)), 'export_assets.js.tpl'), encoding='utf-8').read()
out = os.path.join(os.path.dirname(os.path.abspath(sys.argv[1])), 'mastergo_export_missing.js')
open(out, 'w', encoding='utf-8').write(tpl.replace('__IDS__', json.dumps(ids)))
print(len(ids), '个缺的素材 ->', out)
