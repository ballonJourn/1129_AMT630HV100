(async () => {
  // 导出设计稿页面用到的图形素材（只读）。IDS: 图层 id -> 素材签名。
  // 分批下载：每个文件约 8 MB，浏览器若拦截多个下载请点"允许"。
  const IDS = {"104:09760": "06ce4be31b84", "104:10360": "a208ade35fc4", "104:10372": "f19297e094c7", "104:10380": "bfe2c3842944", "84:8189": "52a0cdc783bf", "84:8195": "683cf5df1183"};
  const BATCH_BYTES = 8 * 1024 * 1024;
  const L = (...a) => console.log('%c[导出素材]', 'color:#09f;font-weight:bold', ...a);
  const kids = n => { try { return n.children || []; } catch (e) { return []; } };
  const found = {};
  (function walk(n) {
    if (IDS[n.id] && !found[n.id]) found[n.id] = n;
    for (const c of kids(n)) walk(c);
  })(mg.document.currentPage);
  const toB64 = d => {
    const u8 = d instanceof ArrayBuffer ? new Uint8Array(d) : new Uint8Array(d.buffer, d.byteOffset, d.byteLength);
    let s = ''; for (let i = 0; i < u8.length; i += 0x8000) s += String.fromCharCode.apply(null, u8.subarray(i, i + 0x8000));
    return btoa(s);
  };
  const stamp = Date.now();
  let part = 1, cur = [], curBytes = 0;
  const flush = async () => {
    if (!cur.length) return;
    const text = JSON.stringify({ part, assets: cur });
    const a = document.createElement('a');
    a.href = URL.createObjectURL(new Blob([text], { type: 'application/json' }));
    a.download = `mastergo_assets_${stamp}_p${part}.json`;
    document.body.appendChild(a); a.click();
    setTimeout(() => { URL.revokeObjectURL(a.href); a.remove(); }, 8000);
    L(`已下载第 ${part} 个文件：${cur.length} 个素材，约 ${(text.length / 1048576).toFixed(1)} MB`);
    part++; cur = []; curBytes = 0;
    await new Promise(r => setTimeout(r, 1500));
  };
  const ids = Object.keys(IDS);
  let ok = 0, miss = 0, fail = 0, i = 0;
  for (const id of ids) {
    const n = found[id];
    i++;
    if (!n) { miss++; L('没找到', id); continue; }
    try {
      const data = await n.exportAsync({ format: 'PNG', constraint: { type: 'SCALE', value: 1 } });
      const b64 = toB64(data);
      const bb = n.absoluteBoundingBox || {};
      cur.push({ sig: IDS[id], id, name: n.name, bw: bb.width, bh: bb.height, png: b64 });
      curBytes += b64.length; ok++;
      if (curBytes >= BATCH_BYTES) await flush();
    } catch (e) { fail++; L('失败', id, String(e)); }
    if (i % 20 === 0) L(`进度 ${i} / ${ids.length}`);
  }
  await flush();
  L(`完成：成功 ${ok}，没找到 ${miss}，失败 ${fail}，共 ${ids.length}`);
})();
