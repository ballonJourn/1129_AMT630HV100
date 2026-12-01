(async () => {
  // =====================================================================
  // MasterGo 设计稿一次导出（只读，不修改设计稿）—— 下一套 UI 只需要跑这一个脚本
  //
  // 一次运行产出（同一个时间戳）：
  //   mastergo_layers_<页面>_<时间戳>.json     图层数据：真实父 id / 层级 / 位置 / 文字(含 textStyles) / 填充 / 描边 / 圆角 /
  //                                            阴影 / 圆弧原始属性 / 组件名 / 切图框变体；每个需要导成图的节点带 rasterSig
  //   mastergo_assets_<时间戳>_p<N>.json       图形素材 PNG（按「外形签名」去重，每个签名只导一次），可能分几个文件
  //   mastergo_screens_<页面>_<时间戳>.json    每个容器一张 1x 整屏图（做像素对比用）
  //
  // 「哪些节点要导成图」在这里按通用规则判断（子树里没有文字、且含矢量 / 图片填充 / 渐变 / 图层模糊 / 组件实例 /
  // 带描边的椭圆）。整页背景矩形不导；顶层要导的组 / 框，它的直接子节点也一并导（电量格、箭头串这类「一排小图」
  // 需要单独成图才能随数据变）。下游 tools/design_gen/plan.py 读 rasterSig，不用再算一遍。
  //
  // 另外探测两件以前靠猜的事，写进 meta：
  //   exportIncludesOwnOpacity  导出的 PNG 是否已经带了节点自己的透明度（带了就不能再叠一遍）
  //   textStyleKeys             文字节点上和字体相关的属性名（MasterGo 没有 fontSize 这类属性，样式在 textStyles 里）
  // =====================================================================
  const CFG = {
    CONTAINER_RE: /^\s*\d+(?:\.\d+)*\s*[-_—–－﹣‐]\s*\S/,        // 页面容器名（如「1.1-黑夜-仪表盘」）
    SLICE_FRAME_RE: /^(\u5207\u56fe|\u533a\u57df\s*\d*)$/,         // 「切图」「区域 N」
    SKIP_NAME_RE: null,                                           // 不处理的容器，如 /白天/；null = 全处理
    EXPAND_TYPES: ['COMPONENT_SET', 'SECTION'],                   // 切图框里这些类型展开成变体 / 子项
    EXPORT_SCREENS: true,
    SCREEN_SCALE: 1,
    EXPLODE_LEVELS: 2,                                            // 顶层素材的子节点再导几层
    EXPLODE_MAX_KIDS: 24,
    FULL_BG_MIN: { w: 1000, h: 500 },                             // 整页背景的尺寸下限（设计稿宽 × 高的大部分）
    BATCH_BYTES: 8 * 1024 * 1024,
    TIMEOUT_MS: 30000,
    STOP_AFTER_FAILS: 3
  };

  const L = (...a) => console.log('%c[导出]', 'color:#09f;font-weight:bold', ...a);
  const W = (...a) => console.log('%c[导出]', 'color:#e60;font-weight:bold', ...a);
  const r2 = v => typeof v === 'number' ? Math.round(v * 100) / 100 : v;
  const bb = n => { try { return n.absoluteBoundingBox || null; } catch (e) { return null; } };
  const rb = n => { try { return n.absoluteRenderBounds || null; } catch (e) { return null; } };
  const kids = n => { try { return n.children || []; } catch (e) { return []; } };
  const vis = n => { try { return n.visible !== false && n.opacity !== 0; } catch (e) { return true; } };
  const rect = b => b ? { x: r2(b.x), y: r2(b.y), w: r2(b.width), h: r2(b.height) } : null;
  const withTimeout = (p, ms) => Promise.race([p, new Promise((_, rej) => setTimeout(() => rej(new Error('超时 ' + ms + 'ms')), ms))]);
  const sleep = ms => new Promise(r => setTimeout(r, ms));
  const uid = n => (n.name || 'x').trim().replace(/[^\w\u4e00-\u9fa5.-]+/g, '_') + '__' + String(n.id).replace(/[^\w]/g, '_');

  // ---------- 属性提取（全部带保护：取不到就省略） ----------
  const isMixed = v => typeof v === 'symbol';
  const get = (n, k) => { try { const v = n[k]; return isMixed(v) ? 'mixed' : v; } catch (e) { return undefined; } };
  const rng = (n, m) => { try { const v = n[m](0, 1); return isMixed(v) ? undefined : v; } catch (e) { return undefined; } };
  const h2 = v => ('0' + Math.round(Math.max(0, Math.min(1, v)) * 255).toString(16)).slice(-2);
  const hex = c => {
    if (!c || typeof c.r !== 'number') return undefined;
    const k = (c.r > 1 || c.g > 1 || c.b > 1) ? 255 : 1;
    return '#' + h2(c.r / k) + h2(c.g / k) + h2(c.b / k);
  };
  const alphaOf = c => (c && typeof c.a === 'number' && c.a !== 1) ? r2(c.a) : undefined;
  const paint = p => {
    if (!p || typeof p !== 'object') return p;
    const o = { type: p.type };
    if (p.visible === false) o.visible = false;
    if (typeof p.opacity === 'number' && p.opacity !== 1) o.opacity = r2(p.opacity);
    if (p.blendMode && p.blendMode !== 'NORMAL' && p.blendMode !== 'PASS_THROUGH') o.blend = p.blendMode;
    if (p.color) { o.color = hex(p.color); o.alpha = alphaOf(p.color); }
    if (p.gradientStops) o.stops = p.gradientStops.map(s => ({ pos: r2(s.position), color: hex(s.color), alpha: alphaOf(s.color) }));
    if (p.gradientTransform) o.gradientTransform = p.gradientTransform;
    if (p.type === 'IMAGE') { o.imageRef = p.imageRef || p.imageHash || p.hash || p.imageUrl; o.scaleMode = p.scaleMode; }
    return o;
  };
  const paints = v => Array.isArray(v) ? v.map(paint) : v;
  const fx = v => Array.isArray(v) ? v.map(e => ({
    type: e.type, visible: e.visible === false ? false : undefined, color: hex(e.color), alpha: alphaOf(e.color),
    x: e.offset && r2(e.offset.x), y: e.offset && r2(e.offset.y), radius: r2(e.radius), spread: r2(e.spread)
  })) : v;
  const compact = o => {
    for (const k of Object.keys(o)) {
      const v = o[k];
      if (v === undefined || v === null || (Array.isArray(v) && !v.length)) delete o[k];
    }
    return o;
  };


  // ---------- 文字样式探测 ----------
  const TEXT_KEY_RE = /font|line|letter|size|weight|decorat|case|paragraph|spacing|style|family|indent|ellipsis|truncat|segment/i;
  const protoNames = n => {
    const set = new Set();
    let o = n, guard = 0;
    while (o && o !== Object.prototype && guard++ < 8) { try { Object.getOwnPropertyNames(o).forEach(k => set.add(k)); } catch (e) {} o = Object.getPrototypeOf(o); }
    return [...set];
  };
  let probeLogged = false;
  function textRaw(n) {
    const names = protoNames(n);
    if (!probeLogged) { probeLogged = true; console.log('%c[导出]', 'color:#09f;font-weight:bold', 'TEXT 节点全部属性名：', names.join(', ')); }
    const raw = {};
    for (const k of names) {
      if (!TEXT_KEY_RE.test(k)) continue;
      let v; try { v = n[k]; } catch (e) { continue; }
      if (typeof v === 'function') continue;
      if (typeof v === 'symbol') { raw[k] = 'mixed'; continue; }
      if (v === undefined || v === null) continue;
      if (k === 'textStyles' || k === 'textState') { try { raw[k] = JSON.parse(JSON.stringify(v, (kk, vv) => typeof vv === 'symbol' ? 'mixed' : vv)); } catch (e) { raw[k] = 'ERR ' + e; } continue; }   // MasterGo 的字号/字体在这里
      if (k === 'refStyles' || /StyleId$/.test(k) || k === 'hasMissingFont' || k === 'isMaskOutline') continue;   // 噪音
      if (typeof v === 'object') { try { const j = JSON.stringify(v); if (j.length < 400) raw[k] = JSON.parse(j); } catch (e) {} }
      else raw[k] = v;
    }
    let seg; try { if (typeof n.getStyledTextSegments === 'function') seg = n.getStyledTextSegments(['fontSize', 'fontName', 'fontWeight', 'lineHeight', 'letterSpacing', 'fills', 'textDecoration']); } catch (e) {}
    if (Array.isArray(seg)) raw.segments = seg.map(x => { const y = Object.assign({}, x); if (y.fills) y.fills = paints(y.fills); return y; });
    return raw;
  }

  // org: 坐标原点的 absoluteBoundingBox（容器 / 切图框 / 集合），render 框相对它输出
  function props(n, org) {
    const t = n.type, g = k => get(n, k), o = {};
    const op = g('opacity'); if (op !== 1) o.opacity = r2(op);
    const bm = g('blendMode'); if (bm && bm !== 'NORMAL' && bm !== 'PASS_THROUGH') o.blend = bm;
    const rot = g('rotation'); if (rot) o.rotation = r2(rot);
    const x = g('x'), y = g('y'); if (typeof x === 'number') o.rel = { x: r2(x), y: r2(y) };   // 相对父层坐标，用来和 abs 对照
    o.fills = paints(g('fills'));
    o.strokes = paints(g('strokes'));
    if (o.strokes && o.strokes.length) { o.strokeWeight = r2(g('strokeWeight')); o.strokeAlign = g('strokeAlign'); }
    const cr = g('cornerRadius');
    if (cr === 'mixed') o.radius = { tl: g('topLeftRadius'), tr: g('topRightRadius'), br: g('bottomRightRadius'), bl: g('bottomLeftRadius') };
    else if (cr) o.radius = r2(cr);
    o.effects = fx(g('effects'));
    if (g('clipsContent')) o.clip = true;
    if (g('isMask')) o.mask = true;
    const lm = g('layoutMode');
    if (lm && lm !== 'NONE') o.layout = { mode: lm, gap: r2(g('itemSpacing')), pad: [g('paddingTop'), g('paddingRight'), g('paddingBottom'), g('paddingLeft')], primary: g('primaryAxisAlignItems'), counter: g('counterAxisAlignItems') };
    if (t === 'INSTANCE') {
      let m; try { m = n.mainComponent || n.masterComponent; } catch (e) {}
      if (m) o.component = { id: m.id, name: m.name, set: (m.parent && m.parent.type === 'COMPONENT_SET') ? m.parent.name : undefined };
    }
    if (t === 'TEXT') {
      o.text = g('characters');
      let fs = g('fontSize'), fn = g('fontName'), fw = g('fontWeight');
      if (fs === 'mixed') fs = rng(n, 'getRangeFontSize');
      if (fn === 'mixed') fn = rng(n, 'getRangeFontName');
      if (fw === 'mixed') fw = rng(n, 'getRangeFontWeight');
      if (o.fills === 'mixed') o.fills = paints(rng(n, 'getRangeFills'));
      o.font = compact({ size: fs, family: fn && fn.family, style: fn && fn.style, weight: fw });
      o.align = g('textAlignHorizontal'); o.valign = g('textAlignVertical');
      o.lineHeight = g('lineHeight'); o.letterSpacing = g('letterSpacing');
      o.textCase = g('textCase'); o.decoration = g('textDecoration'); o.autoResize = g('textAutoResize');
      o.textRaw = textRaw(n);   // 兜底：把字体相关属性原样带出来
    }
    // 阴影/模糊会让渲染范围大于 bbox，记下来
    const a = bb(n), r = rb(n);
    if (a && r && org && (Math.abs(r.x - a.x) > 0.5 || Math.abs(r.y - a.y) > 0.5 || Math.abs(r.width - a.width) > 0.5 || Math.abs(r.height - a.height) > 0.5))
      o.render = { x: r2(r.x - org.x), y: r2(r.y - org.y), w: r2(r.width), h: r2(r.height) };
    return compact(o);
  }

  const parseVariant = name => {
    if (!/=/.test(name)) return undefined;
    const o = {};
    name.split(',').forEach(p => { const i = p.indexOf('='); if (i > 0) o[p.slice(0, i).replace(/\[a\d+\]/g, '').trim()] = p.slice(i + 1).trim(); });   /* MasterGo 会给属性名加 [a1] 之类的后缀 */
    return Object.keys(o).length ? o : undefined;
  };

  function toBase64(data) {
    if (typeof data === 'string') return data.replace(/^data:.*?base64,/, '');
    const u8 = data instanceof ArrayBuffer ? new Uint8Array(data) : new Uint8Array(data.buffer, data.byteOffset, data.byteLength);
    let s = '';
    for (let i = 0; i < u8.length; i += 0x8000) s += String.fromCharCode.apply(null, u8.subarray(i, i + 0x8000));
    return btoa(s);
  }


  // ---------- 外形签名（相对节点原点；忽略名字和 id；外形完全相同的素材只导一次）----------
  function fnv(str) {                                   // FNV-1a 64 位，输出 16 位 hex 的前 12 位
    let h1 = 0x811c9dc5, h2 = 0xc9dc5118;
    for (let i = 0; i < str.length; i++) {
      const c = str.charCodeAt(i);
      h1 = Math.imul(h1 ^ c, 0x01000193) >>> 0;
      h2 = Math.imul(h2 ^ c, 0x85ebca6b) >>> 0;
    }
    return (h1.toString(16).padStart(8, '0') + h2.toString(16).padStart(8, '0')).slice(0, 12);
  }
  const GRAD = p => p && typeof p === 'object' && /GRADIENT/.test(p.type || '');
  const hasBlur = r => (r.effects || []).some(e => e && (e.type === 'LAYER_BLUR' || e.type === 'BACKGROUND_BLUR'));
  const VEC = new Set(['PEN', 'BOOLEAN_OPERATION', 'POLYGON', 'LINE', 'STAR']);
  const isPaintArr = v => Array.isArray(v) ? v : [];
  function selfComplex(r) {                              // 节点自己是否「原生画不了」
    if (VEC.has(r.type) || r.type === 'INSTANCE' || hasBlur(r)) return true;
    if (r.type === 'ELLIPSE' && isPaintArr(r.strokes).length) return true;      // 带描边的椭圆多半是圆弧
    return isPaintArr(r.fills).some(p => p && (p.type === 'IMAGE' || GRAD(p))) || isPaintArr(r.strokes).some(GRAD);
  }
  function signature(r) {
    const ox = r.bbox.x, oy = r.bbox.y, parts = [];
    (function w(n) {
      if (!n.visible) return;
      parts.push([n.type, r2(n.bbox.x - ox), r2(n.bbox.y - oy), r2(n.bbox.w), r2(n.bbox.h), JSON.stringify(n.fills || null),
                  JSON.stringify(n.strokes || null), n.radius === undefined ? null : JSON.stringify(n.radius), n.opacity === undefined ? 1 : n.opacity,
                  JSON.stringify(n.effects || null)].join('|'));
      n.kidsRec.forEach(w);
    })(r);
    return fnv(parts.join('\n'));
  }

  // ---------- 导出 ----------
  let fails = 0, exportOff = false, firstErr = null;
  async function exportPng(node, scale) {
    if (exportOff) return { error: '已停止导出' };
    try {
      if (typeof node.exportAsync !== 'function') throw new Error('exportAsync 不可用');
      const data = await withTimeout(node.exportAsync({ format: 'PNG', constraint: { type: 'SCALE', value: scale } }), CFG.TIMEOUT_MS);
      fails = 0;
      return { png: toBase64(data), raw: data };
    } catch (e) {
      const msg = String(e && e.message || e);
      if (/transparent or invisible/i.test(msg))            // 这个图层本身导不出东西（全透明 / 不可见）：节点的问题，不是导出故障
        return { error: msg, empty: true };
      firstErr = firstErr || msg;
      if (++fails >= CFG.STOP_AFTER_FAILS) { exportOff = true; W('连续导出失败，停止导出图片。原因：' + msg); }
      return { error: msg };
    }
  }

  // 探测：导出的 PNG 是否已经带了节点自己的透明度。找一个叶子矩形（纯色、不透明度 0.05~0.95）导出，读中心像素的 alpha。
  async function probeOwnOpacity(allRecs) {
    const notes = [];
    try {
      const cands = allRecs.filter(r => r.visible && r.kidsRec.length === 0 && r.opacity !== undefined && r.opacity > 0.05 && r.opacity < 0.95
        && r.bbox.w >= 4 && r.bbox.h >= 4 && isPaintArr(r.fills).length === 1 && r.fills[0].type === 'SOLID' && !r.fills[0].alpha
        && !isPaintArr(r.strokes).length && !(r.effects || []).length).slice(0, 12);
      if (!cands.length) return { value: null, note: '没找到合适的探测节点' };
      for (const cand of cands) {
        const res = await exportPng(cand.node, 1);
        if (!res.png) { notes.push(cand.id + ': ' + res.error); continue; }
        const bmp = await createImageBitmap(new Blob([res.raw], { type: 'image/png' }));
        const cv = document.createElement('canvas'); cv.width = bmp.width; cv.height = bmp.height;
        const cx = cv.getContext('2d'); cx.drawImage(bmp, 0, 0);
        // 取节点中心附近几个点里最不透明的一个（中心可能正好是镂空）
        let a = 0;
        for (const [fx, fy] of [[0.5, 0.5], [0.25, 0.5], [0.75, 0.5], [0.5, 0.25], [0.5, 0.75]])
          a = Math.max(a, cx.getImageData(Math.min(bmp.width - 1, Math.floor(bmp.width * fx)), Math.min(bmp.height - 1, Math.floor(bmp.height * fy)), 1, 1).data[3] / 255);
        if (a < 0.02) { notes.push(cand.id + ': 导出的图是全透明'); continue; }            // 没有像素，不能据此判断
        const value = Math.abs(a - cand.opacity) < 0.08 ? true : (a > 0.95 ? false : null);
        return { value, alpha: r2(a), nodeOpacity: cand.opacity, node: cand.id, tried: notes.length + 1 };
      }
      return { value: null, note: '候选都没法判断', notes };
    } catch (e) { return { value: null, note: String(e && e.message || e), notes }; }
  }

  function makeDownloader(stamp) {
    return function download(text, fileName) {
      const a = document.createElement('a');
      a.href = URL.createObjectURL(new Blob([text], { type: 'application/json' }));
      a.download = fileName;
      document.body.appendChild(a);
      a.click();
      setTimeout(() => { URL.revokeObjectURL(a.href); a.remove(); }, 8000);
    };
  }

  // ---------- 遍历一个容器：建记录（真实父 id / 层级）----------
  function buildRecs(ct) {
    const org = bb(ct), list = [];
    let z = 0;
    function mk(n, parentId, depth, hidden) {
      const b = bb(n);
      const h = hidden || !vis(n);
      const rec = { id: n.id, name: n.name, type: n.type, visible: !h, depth, parent: parentId, z: z++, node: n, kidsRec: [] };
      if (b) rec.bbox = { x: r2(b.x - org.x), y: r2(b.y - org.y), w: r2(b.width), h: r2(b.height) };
      else   rec.bbox = { x: 0, y: 0, w: 0, h: 0 };
      Object.assign(rec, props(n, org));
      if (n.type === 'ELLIPSE') {                               // 圆弧：起止角 / 扫角 / 内径比例等（名字里带这些词的属性，原样带出）
        const raw = {};
        for (const k of protoNames(n)) {
          if (!/arc|sweep|angle|ratio|inner/i.test(k)) continue;
          let v; try { v = n[k]; } catch (e) { continue; }
          if (typeof v === 'function' || v === undefined || v === null) continue;
          try { raw[k] = JSON.parse(JSON.stringify(v, (kk, vv) => typeof vv === 'symbol' ? 'mixed' : vv)); } catch (e) {}
        }
        if (Object.keys(raw).length) rec.arcRaw = raw;
      }
      list.push(rec);
      for (const c of kids(n)) if (bb(c)) rec.kidsRec.push(mk(c, n.id, depth + 1, h));
      return rec;
    }
    const roots = [];
    for (const c of kids(ct)) if (bb(c)) roots.push(mk(c, ct.id, 1, false));
    return { list, roots, org };
  }

  // 子树特征（自底向上）：有没有文字、有没有原生画不了的东西
  function annotate(r) {
    r.subText = r.type === 'TEXT' && r.visible;
    r.subComplex = r.visible && selfComplex(r);
    for (const k of r.kidsRec) { annotate(k); r.subText = r.subText || k.subText; r.subComplex = r.subComplex || k.subComplex; }
  }

  // 自顶向下：找「要导成图的根」
  function markRasters(roots, assets) {
    const addAsset = (r, role) => {
      r.rasterSig = signature(r);
      if (!assets.has(r.rasterSig)) assets.set(r.rasterSig, { node: r.node, id: r.id, name: r.name, w: r.bbox.w, h: r.bbox.h, role });
    };
    const explode = (r, level) => {                         // 顶层素材是一组 / 一排：子节点也各自单独成图
      if (level <= 0 || !['GROUP', 'FRAME', 'INSTANCE'].includes(r.type)) return;
      const ks = r.kidsRec.filter(k => k.visible && !k.subText);
      if (ks.length < 2 || ks.length > CFG.EXPLODE_MAX_KIDS) return;
      for (const k of ks) { addAsset(k, 'child'); explode(k, level - 1); }
    };
    const walk = r => {
      if (!r.visible || r.type === 'TEXT') return;
      if (!r.subText) {
        const full = r.bbox.w >= CFG.FULL_BG_MIN.w && r.bbox.h >= CFG.FULL_BG_MIN.h && ['RECTANGLE', 'FRAME', 'GROUP'].includes(r.type)
          && !isPaintArr(r.fills).some(p => p && p.type === 'IMAGE');
        if (full || r.name === 'bg') return;
        if (r.subComplex) { addAsset(r, 'root'); explode(r, CFG.EXPLODE_LEVELS); return; }
      }
      r.kidsRec.forEach(walk);
    };
    roots.forEach(walk);
  }

  // ---------- 主流程 ----------
  try {
    L('第1步：开始');
    const page = mg.document.currentPage;
    const stamp = Date.now();
    const download = makeDownloader(stamp);

    const containers = [], frames = [], skipped = [];
    (function find(n) {
      const name = (n.name || '').trim();
      if (CFG.SLICE_FRAME_RE.test(name)) { frames.push(n); return; }
      if (CFG.CONTAINER_RE.test(name) && bb(n)) {
        if (CFG.SKIP_NAME_RE && CFG.SKIP_NAME_RE.test(name)) skipped.push({ id: n.id, name }); else containers.push(n);
        return;
      }
      for (const c of kids(n)) find(c);
    })({ name: '', children: kids(page) });                  // 从页面的子节点开始找（页面名本身可能也长得像容器名，如 1024_600）
    L(`第2步：页面「${page.name}」，容器 ${containers.length} 个（跳过 ${skipped.length}），切图框 ${frames.length} 个`);
    if (!containers.length) W('没找到容器：检查 CFG.CONTAINER_RE 是否匹配你的页面命名');

    const nameCount = {};
    containers.forEach(c => { const k = c.name.trim(); nameCount[k] = (nameCount[k] || 0) + 1; });

    // 容器：建记录 + 标注 + 找素材根
    const assets = new Map();                 // sig -> {node,id,name,w,h,role}
    const ctRecs = [];
    const allRecs = [];
    let ci = 0;
    for (const ct of containers) {
      const { list, roots, org } = buildRecs(ct);
      roots.forEach(annotate);
      markRasters(roots, assets);
      ctRecs.push({ ct, list, roots, org });
      allRecs.push(...list);
      if (++ci % 5 === 0 || ci === containers.length) L(`第3步：容器 ${ci} / ${containers.length}，累计图层 ${allRecs.length}，素材 ${assets.size}`);
    }

    // 切图框（「区域 N」）：每个子项 / 变体都要导图
    const sliceOut = [];
    for (const f of frames) {
      const fb = bb(f);
      const item = (c, org, ctx) => {
        const b = bb(c);
        const rec = { name: c.name.trim(), id: c.id, uid: uid(c), type: c.type, visible: vis(c), size: b ? { w: r2(b.width), h: r2(b.height) } : null,
                      at: b && org ? { x: r2(b.x - org.x), y: r2(b.y - org.y) } : null, variant: parseVariant(c.name.trim()), ...ctx };
        Object.assign(rec, props(c, org));
        if (b) {                                            // 切图本身也按外形签名去重导出
          const pseudo = { node: c, bbox: { x: 0, y: 0, w: r2(b.width), h: r2(b.height) }, type: c.type, visible: true, kidsRec: [], fills: rec.fills, strokes: rec.strokes, effects: rec.effects, radius: rec.radius, opacity: rec.opacity };
          rec.rasterSig = fnv('slice|' + c.type + '|' + rec.size.w + 'x' + rec.size.h + '|' + JSON.stringify(rec.fills || null) + '|' + c.id);
          assets.set(rec.rasterSig, { node: c, id: c.id, name: rec.name, w: rec.size.w, h: rec.size.h, role: 'slice' });
        }
        return rec;
      };
      for (const c of kids(f)) {
        const it = item(c, fb, { frameId: f.id });
        if (CFG.EXPAND_TYPES.includes(c.type)) {
          it.variants = [];
          const cb = bb(c);
          for (const v of kids(c)) it.variants.push(item(v, cb, { parent: c.name.trim(), parentId: c.id }));
        }
        sliceOut.push(it);
      }
    }
    L(`第4步：素材 ${assets.size} 个（已按外形去重）`);

    // 探测：导出 PNG 是否带节点自己的透明度
    const probe = await probeOwnOpacity(allRecs);
    L('探测 exportIncludesOwnOpacity =', probe.value, JSON.stringify(probe));

    // 文字样式属性名（让下游知道 MasterGo 的字体属性叫什么）
    const firstText = allRecs.find(r => r.type === 'TEXT');
    const textStyleKeys = firstText ? protoNames(firstText.node).filter(k => TEXT_KEY_RE.test(k)) : [];

    // 写图层数据（去掉 node / kidsRec 这些运行时字段）
    const clean = r => { const o = Object.assign({}, r); delete o.node; delete o.kidsRec; delete o.subText; delete o.subComplex; return o; };
    const ctOut = ctRecs.map(({ ct, list, org }) => ({
      id: ct.id, name: ct.name.trim(), uid: uid(ct), abs: rect(org), duplicateName: nameCount[ct.name.trim()] > 1 || undefined,
      self: props(ct, org), children: list.map(clean)
    }));
    const layersOut = {
      meta: {
        version: 'v5-export-all', page: page.name, generatedAt: new Date().toISOString(), stamp,
        containers: containers.length, skippedContainers: skipped, sliceFrames: frames.length,
        layers: allRecs.length, assets: assets.size,
        exportIncludesOwnOpacity: probe.value, ownOpacityProbe: probe, textStyleKeys,
        childrenHaveParentId: true, explodeLevels: CFG.EXPLODE_LEVELS
      },
      sliceFrames: frames.map(f => ({ id: f.id, name: f.name, abs: rect(bb(f)), childCount: kids(f).length })),
      slices: sliceOut,
      containers: ctOut
    };
    const text = JSON.stringify(layersOut);
    download(text, `mastergo_layers_${page.name}_${stamp}.json`);
    L(`已下载图层数据（约 ${(text.length / 1048576).toFixed(1)} MB，${allRecs.length} 个图层）`);
    await sleep(1500);

    // 素材 PNG（分批下载）
    let part = 1, cur = [], curBytes = 0, ok = 0, bad = 0, n = 0;
    const emptyAssets = [];                 // 导出时提示「透明或不可见」的素材签名（设计稿里实际不显示，下游跳过即可）
    const flush = async () => {
      if (!cur.length) return;
      const t = JSON.stringify({ part, assets: cur });
      download(t, `mastergo_assets_${stamp}_p${part}.json`);
      L(`已下载素材第 ${part} 个文件：${cur.length} 个，约 ${(t.length / 1048576).toFixed(1)} MB`);
      part++; cur = []; curBytes = 0;
      await sleep(1500);
    };
    for (const [sig, a] of assets) {
      const res = await exportPng(a.node, 1);
      n++;
      if (res.png) {
        const b = bb(a.node) || {};
        cur.push({ sig, id: a.id, name: a.name, role: a.role, bw: b.width, bh: b.height, png: res.png });
        curBytes += res.png.length; ok++;
        if (curBytes >= CFG.BATCH_BYTES) await flush();
      } else if (res.empty) emptyAssets.push(sig);
      else bad++;
      if (n % 25 === 0 || n === assets.size) L(`第5步：素材 ${n} / ${assets.size}`);
    }
    await flush();

    // 整屏参考图
    let screensOk = 0;
    if (CFG.EXPORT_SCREENS) {
      const screens = [];
      for (const { ct, org } of ctRecs) {
        const res = await exportPng(ct, CFG.SCREEN_SCALE);
        screens.push(Object.assign({ id: ct.id, name: ct.name.trim(), uid: uid(ct), abs: rect(org), scale: CFG.SCREEN_SCALE }, res.png ? { png: res.png } : { error: res.error }));
        if (res.png) screensOk++;
      }
      const st = JSON.stringify({ meta: { page: page.name, scale: CFG.SCREEN_SCALE, generatedAt: layersOut.meta.generatedAt, stamp }, screens });
      download(st, `mastergo_screens_${page.name}_${stamp}.json`);
      L(`已下载整屏图（约 ${(st.length / 1048576).toFixed(1)} MB）`);
    }
    // 空素材清单追加成单独一个小文件（图层数据已经下载过了，不再重写）
    if (emptyAssets.length) download(JSON.stringify({ stamp, emptyAssets }), `mastergo_empty_assets_${stamp}.json`);
    L(`完成：图层 ${allRecs.length}，素材成功 ${ok} / 空（透明或不可见，已记录）${emptyAssets.length} / 失败 ${bad}，整屏图 ${screensOk} / ${containers.length}。`
      + (bad ? ' 有素材没导出成功，原因：' + firstErr : ''));
    window.__mgDump = layersOut;
  } catch (e) {
    console.error('[导出] 出错：', e);
  }
})();
