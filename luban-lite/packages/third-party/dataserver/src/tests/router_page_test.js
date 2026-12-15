"use strict";
/* The page /router loaded into jsdom and worked against the real server (host/dataserver_api): the forms are filled in, the buttons are
 * pressed, and each time the server is asked what the page did. Usage: node router_page_test.js http://127.0.0.1:PORT PASSWORD */
const crypto = require("crypto");
const { JSDOM, VirtualConsole } = require("jsdom");

const base = process.argv[2], password = process.argv[3];
let checks = 0, failed = 0;
function CHECK(cond, text) { checks++; if (!cond) { failed++; console.log("FAIL: " + text); } }
const md5 = (s) => crypto.createHash("md5").update(s).digest("hex");

/* fetch with the digest login, as a browser does after it has asked for the name and the password */
async function dfetch(path, opt, tamper) {
  opt = Object.assign({}, opt || {});
  const url = base + path;
  let r = await fetch(url, opt);
  if (r.status === 401 && r.headers.get("www-authenticate")) {
    const ch = {};
    r.headers.get("www-authenticate").replace(/(\w+)="?([^",]+)"?/g, (m, k, v) => { ch[k] = v; });
    const method = (opt.method || "GET").toUpperCase(), cn = "0a4f113b", nc = "00000001";
    const ha1 = md5("admin:" + ch.realm + ":" + password), ha2 = md5(method + ":" + path);
    const resp = md5([ha1, ch.nonce, nc, cn, "auth", ha2].join(":"));
    opt.headers = Object.assign({}, opt.headers, { Authorization: `Digest username="admin", realm="${ch.realm}", nonce="${ch.nonce}", uri="${path}", qop=auth, nc=${nc}, cnonce="${cn}", response="${resp}"` });
    r = await fetch(url, opt);
  }
  if (tamper) return tamper(path, r);
  return r;
}
async function jget(path) { return (await dfetch(path)).json(); }
const sleep = (ms) => new Promise((r) => setTimeout(r, ms));
async function until(fn, ms) {
  const end = Date.now() + (ms || 6000);
  while (Date.now() < end) { try { if (fn()) return true; } catch (e) { /* not there yet */ } await sleep(25); }
  try { return !!fn(); } catch (e) { return false; }
}

async function open(tamper) {
  const html = await (await dfetch("/router")).text();
  const vc = new VirtualConsole();
  vc.on("jsdomError", (e) => console.log("page error: " + e.message));
  const dom = new JSDOM(html, {
    virtualConsole: vc, runScripts: "dangerously", url: base + "/router", pretendToBeVisual: true,
    beforeParse(win) { win.fetch = (p, o) => dfetch(p, o, tamper); },
  });
  const win = dom.window;
  const ok = await until(() => win.document.body.getAttribute("data-ready") === "1", 10000);
  if (!ok) console.log("the page said: [" + (win.document.getElementById("msg") || {}).textContent + "]");
  return { dom, win, doc: win.document, ok };
}

const text = (d, id) => (d.getElementById(id) ? d.getElementById(id).textContent : "");
function fill(form, values) { for (const k in values) { const e = form.elements[k]; if (e.type === "checkbox") e.checked = !!values[k]; else e.value = values[k]; } }
/* the message of the last action must be gone before the next one starts, or an old "saved" is taken for the new one */
function clearMsg(doc) { doc.getElementById("msg").textContent = ""; doc.getElementById("msg").className = ""; }
function submit(win, form) { clearMsg(win.document); form.dispatchEvent(new win.Event("submit", { bubbles: true, cancelable: true })); }
function click(doc, button) { clearMsg(doc); button.click(); }
async function said(doc, re, ms) {
  const r = await until(() => re.test(text(doc, "msg")), ms);
  if (!r) console.log("   waited for " + re + ", the page says [" + text(doc, "msg") + "]");
  return r;
}
process.on("unhandledRejection", () => {}); /* a request that ends after its window was closed */

(async () => {
  /* ---------- the page and what it shows ---------- */
  const p = await open();
  const { win, doc } = p;
  CHECK(p.ok, "the page loads and every section is drawn");
  for (const id of ["status", "clients", "acl", "portmap", "dhcp", "pcap", "syslog", "log"])
    CHECK(doc.getElementById(id) !== null, "section " + id);
  CHECK(/d211-adas gateway/.test(text(doc, "prod")), "the product is named");
  CHECK(/192\.168\.169\.1/.test(text(doc, "status")) && /the gateway forwards TCP port maps itself/.test(text(doc, "status")), "status: the hotspot address, and that the gateway forwards TCP maps");
  CHECK(doc.querySelectorAll("script").length === 1, "one script in the page");

  /* ---------- clients ---------- */
  CHECK(/02:00:00:00:00:41/.test(text(doc, "clients")) && /-40 dBm/.test(text(doc, "clients")) && /-71 dBm/.test(text(doc, "clients")), "clients of the hotspot with their signal");
  click(doc, doc.getElementById("stats-toggle"));
  CHECK(await said(doc, /Counters on/, 4000), "counters are switched on");
  CHECK((await jget("/api/router/clients")).stats_enabled === true, "and the server says so");
  CHECK(await until(() => doc.getElementById("stats-toggle").textContent === "Switch counters off"), "the button changes its name");
  click(doc, doc.getElementById("stats-reset"));
  CHECK(await said(doc, /Counters reset/, 4000), "counters reset");
  click(doc, doc.getElementById("stats-toggle"));
  await said(doc, /Counters off/, 4000);

  /* ---------- firewall ---------- */
  let f = doc.getElementById("acl-form");
  fill(f, { list: "to_ap", proto: "TCP", src: "192.168.169.0/24", dst: "192.168.1.2/32", dport: "80", action: "deny" });
  submit(win, f);
  CHECK(await said(doc, /Rule added/, 4000), "a rule is added");
  let acl = (await jget("/api/router/acl")).lists.find((l) => l.name === "to_ap").rules;
  CHECK(acl.length === 1 && acl[0].dst === "192.168.1.2" && acl[0].dport === 80 && acl[0].sport === 0 && acl[0].src === "192.168.169.0/24" && acl[0].action === "deny", "the server has the rule as it was typed");
  CHECK(await until(() => /192\.168\.1\.2/.test(text(doc, "acl")) && /deny/.test(text(doc, "acl"))), "and the page shows it");
  f = doc.getElementById("acl-form");
  fill(f, { list: "to_ap", proto: "TCP", src: "any", dst: "any", dport: "99999", action: "deny" });
  submit(win, f);
  CHECK(await said(doc, /dport/, 4000) && doc.getElementById("msg").className === "bad", "a port that does not exist is refused, the reason is shown in red");
  CHECK((await jget("/api/router/acl")).lists.find((l) => l.name === "to_ap").rules.length === 1, "and nothing was added");
  f = doc.getElementById("acl-form");
  fill(f, { list: "from_ap", proto: "UDP", src: "any", sport: "", dst: "any", dport: "53", action: "allow_monitor" });
  submit(win, f);
  CHECK(await said(doc, /Rule added/, 4000), "a rule with the capture mark");
  CHECK(await until(() => /allow \+ capture/.test(text(doc, "acl"))), "the page says 'allow + capture'");
  click(doc, doc.querySelector('button[data-list="to_ap"][data-index="0"]'));
  CHECK(await said(doc, /Rule deleted/, 4000), "a rule is deleted by its button");
  CHECK((await jget("/api/router/acl")).lists.find((l) => l.name === "to_ap").rules.length === 0, "and is gone on the server");
  const clear = doc.querySelector('button[data-clear="from_ap"]');
  click(doc, clear);
  CHECK(/Really clear/.test(clear.textContent) && (await jget("/api/router/acl")).lists.find((l) => l.name === "from_ap").rules.length === 1, "clearing a list takes a second press: the first only asks");
  click(doc, clear);
  CHECK(await said(doc, /List cleared/, 4000) && (await jget("/api/router/acl")).lists.find((l) => l.name === "from_ap").rules.length === 0, "the second press clears it");

  /* ---------- port maps ---------- */
  f = doc.getElementById("portmap-form");
  fill(f, { proto: "TCP", ext_port: "8080", int_ip: "192.168.169.5", int_port: "80" });
  submit(win, f);
  CHECK(await said(doc, /Map added/, 4000) && (await jget("/api/router/portmap")).maps.length === 1, "a port map is added");
  CHECK(await until(() => /192\.168\.169\.5/.test(text(doc, "portmap")) && /A UDP map is only stored/.test(text(doc, "portmap")) && /no\s*$|Forwarding/.test(text(doc, "portmap"))), "shown, with what becomes of a TCP and of a UDP map");
  f = doc.getElementById("portmap-form");
  fill(f, { proto: "TCP", ext_port: "9090", int_ip: "10.9.9.9", int_port: "80" });
  submit(win, f);
  CHECK(await said(doc, /network of the hotspot/, 4000), "an address outside the hotspot network is refused with the reason");
  click(doc, doc.querySelector('button[data-ext="8080"]'));
  CHECK(await said(doc, /Map deleted/, 4000) && (await jget("/api/router/portmap")).maps.length === 0, "a map is deleted");

  /* ---------- DHCP ---------- */
  f = doc.getElementById("dhcp-form");
  fill(f, { mac: "02:00:00:00:00:51", ip: "192.168.169.60", name: "dashcam" });
  submit(win, f);
  CHECK(await said(doc, /Entry saved/, 4000), "a fixed address is saved");
  CHECK(await until(() => /02:00:00:00:00:51/.test(text(doc, "dhcp")) && /dashcam/.test(text(doc, "dhcp")) && /fixed/.test(text(doc, "dhcp"))), "and shown");
  f = doc.getElementById("dhcp-form");
  fill(f, { mac: "02:00:00:00:00:52", name: "intruder", blocked: true });
  submit(win, f);
  CHECK(await said(doc, /Entry saved/, 4000), "a client is blocked");
  CHECK(await until(() => /blocked/.test(text(doc, "dhcp"))), "and shown as blocked");
  CHECK((await jget("/api/router/dhcp/reservations")).reservations.length === 2, "the server has both");
  f = doc.getElementById("dhcp-form");
  fill(f, { mac: "02:00:00:00:00:53", ip: "192.168.169.60", name: "twin" });
  submit(win, f);
  CHECK(await said(doc, /kept for another client/, 4000), "an address that is kept for another is refused with the reason");
  click(doc, doc.getElementById("known-toggle"));
  CHECK(await said(doc, /Setting saved/, 4000) && (await jget("/api/router/dhcp")).known_only === true, "only known clients may join: switched on");
  CHECK(await until(() => doc.getElementById("known-toggle").textContent === "Let every client join"), "the button changes its name");
  click(doc, doc.getElementById("known-toggle"));
  await said(doc, /Setting saved/, 4000);
  click(doc, doc.querySelector('button[data-mac="02:00:00:00:00:51"]'));
  CHECK(await said(doc, /Entry deleted/, 4000) && (await jget("/api/router/dhcp/reservations")).reservations.length === 1, "an entry is deleted");

  /* ---------- capture, syslog, log ---------- */
  f = doc.getElementById("pcap-form");
  fill(f, { mode: "acl", snaplen: "128" });
  submit(win, f);
  CHECK(await said(doc, /Capture set/, 4000), "the capture is set");
  const pc = await jget("/api/router/pcap");
  CHECK(pc.mode === "acl-monitor" && pc.snaplen === 128, "the server has mode and snap length");
  CHECK(await until(() => /acl-monitor/.test(text(doc, "pcap")) && /128/.test(text(doc, "pcap"))), "the page shows them");
  CHECK(/nc <board address> 19000/.test(text(doc, "pcap")), "and how to look at it");
  f = doc.getElementById("pcap-form");
  fill(f, { mode: "off", snaplen: "10" });
  submit(win, f);
  CHECK(await said(doc, /snaplen/, 4000) && (await jget("/api/router/pcap")).mode === "acl-monitor", "a snap length that is too short is refused and the mode is not changed either");
  f = doc.getElementById("pcap-form");
  fill(f, { mode: "off", snaplen: "128" });
  submit(win, f);
  await said(doc, /Capture set/, 4000);

  f = doc.getElementById("syslog-form");
  fill(f, { enabled: true, server: "192.168.1.5", port: "5514" });
  submit(win, f);
  CHECK(await said(doc, /Syslog set/, 4000), "syslog is set");
  const sl = await jget("/api/router/syslog");
  CHECK(sl.enabled === true && sl.server === "192.168.1.5" && sl.port === 5514, "the server has it");
  f = doc.getElementById("syslog-form");
  fill(f, { enabled: false });
  submit(win, f);
  CHECK(await said(doc, /Syslog set/, 4000) && (await jget("/api/router/syslog")).enabled === false, "and switched off");
  f = doc.getElementById("syslog-form");
  fill(f, { enabled: true, server: "bad server", port: "514" });
  submit(win, f);
  CHECK(await said(doc, /server/, 4000) && doc.getElementById("msg").className === "bad", "a server name with a blank is refused");

  f = doc.getElementById("log-form");
  fill(f, { level: "debug", tag: "" });
  submit(win, f);
  CHECK(await said(doc, /Level set/, 4000) && (await jget("/api/router/log")).default === "debug", "the log level is set");
  CHECK(await until(() => /All tags: debug/.test(text(doc, "log"))), "and shown");
  f = doc.getElementById("log-form");
  fill(f, { level: "info", tag: "" });
  submit(win, f);
  await said(doc, /Level set/, 4000);
  await sleep(300);
  win.close();

  /* ---------- what comes from clients is text, never markup ---------- */
  const evil = '<img src=x onerror="window.__xss=1"><script>window.__xss=2<\/script>';
  const q = await open(async (path, r) => {
    if (path === "/api/router/dhcp") {
      const j = await r.json();
      j.leases = [{ mac: "02:00:00:00:00:99", ip: "192.168.1.150", hostname: evil, remaining_s: 30 }];
      return new Response(JSON.stringify(j), { status: 200, headers: { "Content-Type": "application/json" } });
    }
    if (path === "/api/router/clients") {
      const j = await r.json();
      j.clients.push({ mac: "02:00:00:00:00:98", ip: null, name: evil, rssi: -50 });
      return new Response(JSON.stringify(j), { status: 200, headers: { "Content-Type": "application/json" } });
    }
    return r;
  });
  CHECK(q.ok, "the page loads with made-up answers");
  CHECK(q.doc.querySelector("img") === null && q.win.__xss === undefined, "a host name with markup in it makes no element and runs nothing");
  CHECK(q.doc.getElementById("dhcp").textContent.includes(evil) && q.doc.getElementById("clients").textContent.includes(evil), "it is shown as the text it is");
  CHECK(q.doc.querySelectorAll("script").length === 1, "no script came in");
  await sleep(300);
  q.win.close();

  console.log("router_page: " + checks + " checks, FAILED: " + failed);
  process.exit(failed ? 1 : 0);
})().catch((e) => { console.log("router_page: crashed: " + (e && e.stack || e)); process.exit(2); });
