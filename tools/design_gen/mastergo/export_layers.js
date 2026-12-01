(async () => {
  // =====================================================================
  // MasterGo 切图数据导出 v4（只读，不修改设计稿）—— 在 v3 基础上增量
  //   新增：
  //   ① 每个图层的"内容属性"：文字(字符/字号/字体/字重/对齐/行高)、填充(纯色/渐变/图片引用)、
  //      描边、圆角、透明度、阴影/模糊、clipsContent、自动布局、INSTANCE 的主组件名、相对父层坐标 rel
  //   ② 切图框(「切图」/「区域 N」)里的 COMPONENT_SET / SECTION 自动展开成变体
  //      (如 Nav Item：default/selected × light/dark)，每个变体单独一张 PNG + variant 属性
  //   ③ 容器整屏参考图 1x PNG（单独一个 screens JSON，避免主文件过大）
  //   ④ 默认跳过名字含「白天」的容器（先只做黑夜）
  //   输出 2 个文件：mastergo_slices_*.json（数据）+ mastergo_screens_*.json（整屏图）
  // =====================================================================
  const CFG = {
    CONTAINER_RE: /^\s*\d+(?:\.\d+)*\s*[-_—–－﹣‐]\s*\S/,
    SLICE_FRAME_RE: /^(\u5207\u56fe|\u533a\u57df\s*\d*)$/,   // 「切图」或「区域 2」「区域2」
    EXPAND_TYPES: ['COMPONENT_SET', 'SECTION'],              // 这些类型在切图框里展开成变体/子项
    SKIP_NAME_RE: /\u767d\u5929/,                            // 「白天」：先不管
    EXPORT_SLICE_PNG: true,
    EXPORT_SCREEN_PNG: true,                                 // 每个容器整屏 PNG
    SCREEN_SCALE: 1,
    EXPORT_CONTAINER_CHILDREN: true,                         // 容器下全部子图层
    CHILD_PROPS: true,                                       // 子图层带内容属性（文字/填充/圆角…）
    DROP_PATH: true,                                         // 不存 path 字符串（可由 depth+z 还原），省约 1MB
    TIMEOUT_MS: 30000,
    STOP_AFTER_FAILS: 3
  };

  const L = (...a) => console.log('%c[切图v4]', 'color:#09f;font-weight:bold', ...a);
  const W = (...a) => console.log('%c[切图v4]', 'color:#e60;font-weight:bold', ...a);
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
    if (!probeLogged) { probeLogged = true; console.log('%c[切图v4]', 'color:#09f;font-weight:bold', 'TEXT 节点全部属性名：', names.join(', ')); }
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
    name.split(',').forEach(p => { const i = p.indexOf('='); if (i > 0) o[p.slice(0, i).trim()] = p.slice(i + 1).trim(); });
    return Object.keys(o).length ? o : undefined;
  };

  function toBase64(data) {
    if (typeof data === 'string') return data.replace(/^data:.*?base64,/, '');
    const u8 = data instanceof ArrayBuffer ? new Uint8Array(data) : new Uint8Array(data.buffer, data.byteOffset, data.byteLength);
    let s = '';
    for (let i = 0; i < u8.length; i += 0x8000) s += String.fromCharCode.apply(null, u8.subarray(i, i + 0x8000));
    return btoa(s);
  }

  let fails = 0, exportOff = false, firstErr = null;
  async function png(node, scale) {
    if (exportOff) return { error: '已停止导出' };
    try {
      if (typeof node.exportAsync !== 'function') throw new Error('exportAsync 不可用');
      const data = await withTimeout(node.exportAsync({ format: 'PNG', constraint: { type: 'SCALE', value: scale } }), CFG.TIMEOUT_MS);
      fails = 0;
      return { png: toBase64(data) };
    } catch (e) {
      const msg = String(e && e.message || e);
      firstErr = firstErr || msg;
      if (++fails >= CFG.STOP_AFTER_FAILS) { exportOff = true; W('连续导出失败，停止导出图片，只输出位置。原因：' + msg); }
      return { error: msg };
    }
  }

  function download(text, fileName) {
    const a = document.createElement('a');
    a.href = URL.createObjectURL(new Blob([text], { type: 'application/json' }));
    a.download = fileName;
    document.body.appendChild(a);
    a.click();
    setTimeout(() => { URL.revokeObjectURL(a.href); a.remove(); }, 5000);
  }

  try {
    L('第1步：开始');
    const page = mg.document.currentPage;

    // ---------- 找容器和切图框 ----------
    const allContainers = [], frames = [];
    (function find(n) {
      const name = (n.name || '').trim();
      if (CFG.SLICE_FRAME_RE.test(name)) { frames.push(n); return; }
      if (CFG.CONTAINER_RE.test(name) && bb(n)) { allContainers.push(n); return; }
      for (const c of kids(n)) find(c);
    })(page);
    const skipped = allContainers.filter(c => CFG.SKIP_NAME_RE.test(c.name));
    const containers = allContainers.filter(c => !CFG.SKIP_NAME_RE.test(c.name));
    L(`第2步：页面「${page.name}」，容器 ${allContainers.length} 个（跳过白天 ${skipped.length}，处理 ${containers.length}），切图框 ${frames.length} 个`);
    if (!frames.length) W('没找到切图框（名字应为「切图」或「区域 N」），请截图发我');

    const nameCount = {};
    allContainers.forEach(c => { const k = c.name.trim(); nameCount[k] = (nameCount[k] || 0) + 1; });

    // ---------- 切图（含展开变体） ----------
    async function sliceItem(c, org, ctx) {
      const b = bb(c);
      const item = Object.assign({
        name: c.name.trim(), id: c.id, uid: uid(c), type: c.type, visible: vis(c),
        size: b ? { w: r2(b.width), h: r2(b.height) } : null,
        at: b && org ? { x: r2(b.x - org.x), y: r2(b.y - org.y) } : null,     // 在切图框/集合里的位置
        variant: parseVariant(c.name.trim())
      }, ctx || {});
      Object.assign(item, props(c, org));
      if (CFG.EXPORT_SLICE_PNG && b) Object.assign(item, await png(c, 1));
      return item;
    }
    const slices = [];
    const sliceNameCount = {};
    frames.forEach(f => kids(f).forEach(c => { const k = c.name.trim(); sliceNameCount[k] = (sliceNameCount[k] || 0) + 1; }));
    let i = 0, total = 0;
    frames.forEach(f => kids(f).forEach(c => { total += 1 + (CFG.EXPAND_TYPES.includes(c.type) ? kids(c).length : 0); }));
    for (const f of frames) {
      const fb = bb(f);
      for (const c of kids(f)) {
        const item = await sliceItem(c, fb, { frameId: f.id, duplicateName: sliceNameCount[c.name.trim()] > 1 || undefined });
        i++;
        if (CFG.EXPAND_TYPES.includes(c.type)) {
          item.variants = [];
          const cb = bb(c);
          for (const v of kids(c)) {
            item.variants.push(await sliceItem(v, cb, { parent: c.name.trim(), parentId: c.id }));
            if (++i % 25 === 0) L(`第3步：切图 ${i} / ${total}` + (exportOff ? '（图片已停止导出）' : ''));
          }
        }
        slices.push(item);
        if (i % 25 === 0 || i === total) L(`第3步：切图 ${i} / ${total}` + (exportOff ? '（图片已停止导出）' : ''));
      }
    }

    // ---------- 容器（含内容属性） ----------
    const ctOut = [];
    for (const ct of containers) {
      const b = bb(ct);
      const o = { id: ct.id, name: ct.name.trim(), uid: uid(ct), abs: rect(b), duplicateName: nameCount[ct.name.trim()] > 1 || undefined };
      Object.assign(o, CFG.CHILD_PROPS ? { self: props(ct, b) } : {});
      if (CFG.EXPORT_CONTAINER_CHILDREN) {
        const list = [];
        let z = 0;
        (function walk(n, path, hidden) {
          for (const c of kids(n)) {
            const cb = bb(c), p = path + ' / ' + c.name, h = hidden || !vis(c);
            if (cb) {
              const e = { id: c.id, name: c.name, type: c.type, visible: !h, depth: p.split(' / ').length - 1, path: p, z: z++,
                          bbox: { x: r2(cb.x - b.x), y: r2(cb.y - b.y), w: r2(cb.width), h: r2(cb.height) } };
              if (CFG.CHILD_PROPS) Object.assign(e, props(c, b));
              if (CFG.DROP_PATH) delete e.path;
              list.push(e);
            }
            walk(c, p, h);
          }
        })(ct, ct.name.trim(), false);
        o.children = list;
      }
      ctOut.push(o);
    }
    L('第4步：容器数据完成（含文字/填充/圆角等属性）');

    // ---------- 整屏参考图 ----------
    const screens = [];
    if (CFG.EXPORT_SCREEN_PNG) {
      let k = 0;
      for (const ct of containers) {
        const r = await png(ct, CFG.SCREEN_SCALE);
        screens.push(Object.assign({ id: ct.id, name: ct.name.trim(), uid: uid(ct), abs: rect(bb(ct)), scale: CFG.SCREEN_SCALE }, r));
        if (++k % 5 === 0 || k === containers.length) L(`第5步：整屏图 ${k} / ${containers.length}` + (exportOff ? '（图片已停止导出）' : ''));
      }
    }

    // ---------- 输出 ----------
    const countPng = arr => arr.reduce((s, x) => s + (x.png ? 1 : 0) + (x.variants ? countPng(x.variants) : 0), 0);
    const countAll = arr => arr.reduce((s, x) => s + 1 + (x.variants ? countAll(x.variants) : 0), 0);
    const okPng = countPng(slices), allSlices = countAll(slices);
    const stamp = Date.now();
    const out = {
      meta: {
        version: 'v4.2-slice-dump', page: page.name, generatedAt: new Date().toISOString(),
        containers: containers.length, skippedContainers: skipped.map(c => ({ id: c.id, name: c.name.trim() })),
        sliceFrames: frames.length, slices: slices.length, slicesWithVariants: allSlices,
        slicePngOk: okPng, slicePngFailed: allSlices - okPng,
        screensOk: screens.filter(s => s.png).length, firstExportError: firstErr
      },
      sliceFrames: frames.map(f => ({ id: f.id, name: f.name, abs: rect(bb(f)), childCount: kids(f).length })),
      slices,
      containers: ctOut
    };
    window.__mgDump = out; window.__mgScreens = screens;
    const text = JSON.stringify(out);
    const fileName = `mastergo_slices_${page.name}_${stamp}.json`;
    download(text, fileName);
    L(`已下载 ${fileName}（约 ${(text.length / 1048576).toFixed(1)} MB）`);
    if (screens.length) {
      await sleep(1500);   // 浏览器若拦截第二个下载，请点"允许多个下载"
      const st = JSON.stringify({ meta: { page: page.name, scale: CFG.SCREEN_SCALE, generatedAt: out.meta.generatedAt }, screens });
      const sn = `mastergo_screens_${page.name}_${stamp}.json`;
      download(st, sn);
      L(`已下载 ${sn}（约 ${(st.length / 1048576).toFixed(1)} MB）`);
    }
    L(`第6步：完成。切图 PNG 成功 ${okPng} / ${allSlices}（含变体），整屏图 ${out.meta.screensOk} / ${screens.length}`);
    if (okPng < allSlices || out.meta.screensOk < screens.length) W('有图片没导出成功，原因：' + firstErr);
  } catch (e) {
    console.error('[切图v4] 出错：', e);
  }
})();
