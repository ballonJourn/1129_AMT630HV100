#!/usr/bin/env node
'use strict';
// Bench stand-in for the ADAS module: what the D211 /adas/ relay talks to.
// A read-only server for one folder.
//
//   node adas-sim.js "C:\Users\hcn\Downloads"
//   node adas-sim.js D:\music --port 8000 --allow 192.168.1.1
//
// The board (192.168.1.1) fetches from here for the phones on its hotspot. The real
// module is a customer's device; this only lets the relay be tried without it.
// No dependencies, Node 14 or newer. What it does and does not do:
//  - GET and HEAD only, one folder, nothing outside it (no "..", no symlink
//    or junction that leads out, no dot files);
//  - only whitelisted file types (and folders) are listed or served, so pointing it at
//    the Downloads folder does not expose installers or documents;
//  - only the address given with --allow may use it (default 192.168.1.1, the
//    board); anyone else gets a 403, whatever the firewall says;
//  - a single Range is supported, so players can seek.

const http = require('http');
const fs = require('fs');
const path = require('path');

const MIME = {
  '.mp3': 'audio/mpeg', '.flac': 'audio/flac', '.wav': 'audio/wav', '.m4a': 'audio/mp4', '.aac': 'audio/aac',
  '.ogg': 'audio/ogg', '.opus': 'audio/ogg', '.oga': 'audio/ogg', '.wma': 'audio/x-ms-wma', '.ape': 'audio/x-ape',
  '.m3u': 'audio/x-mpegurl', '.m3u8': 'application/vnd.apple.mpegurl', '.lrc': 'text/plain; charset=utf-8',
  '.jpg': 'image/jpeg', '.jpeg': 'image/jpeg', '.png': 'image/png',
};

function parseArgs(argv) {
  const o = { folder: process.cwd(), port: 8000, bind: '0.0.0.0', allow: ['192.168.1.1'], exts: null };
  const rest = [];
  for (let i = 0; i < argv.length; i++) {
    const a = argv[i];
    if (a === '--port') o.port = parseInt(argv[++i], 10);
    else if (a === '--bind') o.bind = argv[++i];
    else if (a === '--allow') o.allow = String(argv[++i]).split(',').map((s) => s.trim()).filter(Boolean);
    else if (a === '--ext') o.exts = String(argv[++i]).split(',').map((s) => '.' + s.trim().replace(/^\./, '').toLowerCase());
    else if (a === '-h' || a === '--help') o.help = true;
    else rest.push(a);
  }
  if (rest.length) o.folder = rest[0];
  return o;
}

function makeServer(opts) {
  const exts = new Set(opts.exts || Object.keys(MIME));
  const sameCase = (s) => (process.platform === 'win32' ? s.toLowerCase() : s);
  const root = fs.realpathSync(path.resolve(opts.folder));
  const rootCmp = sameCase(root);
  const allow = new Set(opts.allow);

  const inside = (p) => {
    const c = sameCase(p);
    return c === rootCmp || c.startsWith(rootCmp.endsWith(path.sep) ? rootCmp : rootCmp + path.sep);
  };
  const hidden = (name) => name.startsWith('.') || /^(desktop\.ini|thumbs\.db)$/i.test(name);
  // Windows: no alternate data streams ("x:y.mp3"), no device names ("NUL.mp3", "CON.mp3")
  const winBad = (name) => process.platform === 'win32' &&
    (/[:*?"<>|]/.test(name) || /^(con|prn|aux|nul|com[0-9]|lpt[0-9])(\.|$)/i.test(name) || /[. ]$/.test(name));
  const servable = (name) => exts.has(path.extname(name).toLowerCase());
  const esc = (s) => s.replace(/[&<>"']/g, (c) => ({ '&': '&amp;', '<': '&lt;', '>': '&gt;', '"': '&quot;', "'": '&#39;' }[c]));

  function reply(res, code, text, extra) {
    res.writeHead(code, Object.assign({
      'Content-Type': 'text/plain; charset=utf-8', 'Content-Length': Buffer.byteLength(text),
      'X-Content-Type-Options': 'nosniff', 'Cache-Control': 'no-store',
    }, extra || {}));
    res.end(text);
  }

  function listing(res, head, urlPath, dir) {
    let names;
    try { names = fs.readdirSync(dir); } catch (e) { return reply(res, 404, 'not found'); }
    const rows = [];
    for (const name of names.sort((a, b) => a.localeCompare(b))) {
      if (hidden(name) || winBad(name)) continue;
      let st;
      try { st = fs.statSync(path.join(dir, name)); } catch (e) { continue; }
      const real = (() => { try { return fs.realpathSync(path.join(dir, name)); } catch (e) { return null; } })();
      if (!real || !inside(real)) continue;
      if (st.isDirectory()) rows.push('<li><a href="' + encodeURIComponent(name) + '/">' + esc(name) + '/</a></li>');
      else if (st.isFile() && servable(name)) {
        rows.push('<li><a href="' + encodeURIComponent(name) + '">' + esc(name) + '</a> <small>' +
                  (st.size / 1048576).toFixed(1) + ' MB</small></li>');
      }
    }
    const body = '<!doctype html><meta charset="utf-8"><meta name="viewport" content="width=device-width,initial-scale=1">' +
      '<title>' + esc(urlPath) + '</title><body style="font:16px sans-serif;margin:1em"><h3>' + esc(urlPath) + '</h3><ul>' +
      (urlPath !== '/' ? '<li><a href="../">..</a></li>' : '') + rows.join('') + '</ul>';
    res.writeHead(200, { 'Content-Type': 'text/html; charset=utf-8', 'Content-Length': Buffer.byteLength(body),
      'X-Content-Type-Options': 'nosniff', 'Cache-Control': 'no-store' });
    res.end(head ? undefined : body);
  }

  function sendFile(req, res, head, full, st) {
    const ext = path.extname(full).toLowerCase();
    const size = st.size;
    const h = {
      'Content-Type': MIME[ext] || 'application/octet-stream', 'Accept-Ranges': 'bytes',
      'Last-Modified': st.mtime.toUTCString(), 'X-Content-Type-Options': 'nosniff',
    };
    let start = 0, end = size - 1, code = 200;
    const range = req.headers.range;
    const m = range && /^bytes=(\d*)-(\d*)$/.exec(range.trim());
    if (m && (m[1] !== '' || m[2] !== '')) {
      if (m[1] === '') { start = Math.max(0, size - parseInt(m[2], 10)); }
      else { start = parseInt(m[1], 10); if (m[2] !== '') end = Math.min(end, parseInt(m[2], 10)); }
      if (start >= size || start > end) { return reply(res, 416, 'range not satisfiable', { 'Content-Range': 'bytes */' + size }); }
      code = 206;
      h['Content-Range'] = 'bytes ' + start + '-' + end + '/' + size;
    }
    h['Content-Length'] = size === 0 ? 0 : end - start + 1;
    res.writeHead(code, h);
    if (head || size === 0) return res.end();
    const rs = fs.createReadStream(full, { start, end });
    rs.on('error', () => res.destroy());
    res.on('close', () => rs.destroy());
    rs.pipe(res);
  }

  return http.createServer((req, res) => {
    const peer = String(req.socket.remoteAddress || '').replace(/^::ffff:/, '');
    const done = () => console.log(new Date().toISOString().slice(11, 19), peer, req.method, req.url, res.statusCode);
    res.on('finish', done);
    if (!allow.has(peer)) return reply(res, 403, 'forbidden');
    if (req.method !== 'GET' && req.method !== 'HEAD') return reply(res, 405, 'GET or HEAD', { Allow: 'GET, HEAD' });
    const head = req.method === 'HEAD';
    let rel;
    try { rel = decodeURIComponent(new URL(req.url, 'http://x').pathname); } catch (e) { return reply(res, 400, 'bad path'); }
    if (rel.indexOf('\0') >= 0 || rel.indexOf('\\') >= 0) return reply(res, 400, 'bad path');
    const segs = rel.split('/');
    if (segs[0] !== '' || segs.slice(1, -1).some((x) => x === '')) return reply(res, 404, 'not found');
    const parts = segs.filter((x) => x !== '');
    if (parts.some((s) => s === '..' || s === '.' || hidden(s) || winBad(s))) return reply(res, 404, 'not found');
    const full = path.join(root, ...parts);
    if (!inside(full)) return reply(res, 404, 'not found');
    let real, st;
    try { real = fs.realpathSync(full); st = fs.statSync(real); } catch (e) { return reply(res, 404, 'not found'); }
    if (!inside(real)) return reply(res, 404, 'not found');
    if (st.isDirectory()) {
      if (!rel.endsWith('/') && rel !== '') return reply(res, 301, '', { Location: rel + '/' });
      return listing(res, head, rel === '' ? '/' : rel, real);
    }
    if (!st.isFile() || rel.endsWith('/') || !servable(path.basename(real)) || !servable(parts[parts.length - 1])) return reply(res, 404, 'not found');
    return sendFile(req, res, head, real, st);
  });
}

module.exports = { makeServer, parseArgs };

if (require.main === module) {
  const o = parseArgs(process.argv.slice(2));
  if (o.help || !(o.port > 0 && o.port < 65536)) {
    console.log('usage: node adas-sim.js [folder] [--port 8000] [--allow 192.168.1.1[,addr...]] [--bind addr] [--ext mp3,flac,...]');
    process.exit(o.help ? 0 : 2);
  }
  let server;
  try { server = makeServer(o); } catch (e) { console.error('cannot use folder "' + o.folder + '": ' + e.message); process.exit(2); }
  server.on('error', (e) => { console.error('cannot listen on port ' + o.port + ': ' + e.message); process.exit(2); });
  server.listen(o.port, o.bind, () => {
    console.log('data folder   : ' + fs.realpathSync(path.resolve(o.folder)));
    console.log('listening on  : ' + o.bind + ':' + o.port + '   (read only, whitelisted file types only)');
    console.log('served to     : ' + o.allow.join(', ') + '   (everybody else gets 403)');
  });
}
