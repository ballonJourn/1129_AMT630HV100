/* Tiny HTTP viewer for the PC simulator: serves the screen as RGB565 frames and receives key events.
 * No LVGL dependency here. Binds to 127.0.0.1 only (VS Code Remote forwards the port to your PC). */
#define _GNU_SOURCE
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <stdint.h>
#include <unistd.h>
#include <errno.h>
#include <time.h>
#include <pthread.h>
#include <sys/socket.h>
#include <netinet/in.h>
#include <arpa/inet.h>

/* 网页点击转发：浏览器里点画面 -> 坐标发给模拟器 -> 当触摸屏用（点屏幕虚拟按键，custom.c 的 TOUCH_SCREEN）。
 * 默认编进来；不要的话编译时关掉：WEB_POINTER=0 bash build.sh。用法见 README「网页模式」。 */
#ifndef SIM_WEB_POINTER
#define SIM_WEB_POINTER 1
#endif

#define FB_W 1024
#define FB_H 600
#define FB_BYTES (FB_W * FB_H * 2)

typedef struct { char name[32]; int down; int speed; } web_ev_t;
static pthread_mutex_t g_mu = PTHREAD_MUTEX_INITIALIZER;
static pthread_cond_t  g_cv = PTHREAD_COND_INITIALIZER;
static uint16_t g_fb[FB_W * FB_H];
static uint32_t g_seq = 0;
static char g_state[1100] = "";
static volatile long g_last_req_ms = -100000;
static web_ev_t g_q[128]; static int g_qh, g_qt;

static const char INDEX_HTML[] =
"<!doctype html><html lang=\"zh\"><head><meta charset=\"utf-8\"><title>D211 UI (LVGL 9.1 PC sim)</title>\n"
"<meta name=\"viewport\" content=\"width=device-width,initial-scale=1\">\n"
"<style>\n"
"body{margin:0;background:#111;color:#ccc;font:14px system-ui,sans-serif;display:flex;flex-direction:column;align-items:center}\n"
"#wrap{margin-top:8px;width:min(100vw,1024px)}\n"
"canvas{width:100%;aspect-ratio:1024/600;background:#000;display:block;outline:1px solid #333}\n"
"#bar{display:flex;flex-wrap:wrap;gap:8px;align-items:center;justify-content:center;margin:10px 0}\n"
"button{background:#2a2f36;color:#eee;border:1px solid #555;border-radius:6px;padding:10px 16px;font-size:15px;cursor:pointer;user-select:none;-webkit-user-select:none}\n"
"button:active,button.on{background:#0a84ff}\n"
"#st{font:12px ui-monospace,monospace;color:#8a8;min-height:1.4em;text-align:center}\n"
"#help{font-size:12px;color:#888;text-align:center;max-width:900px;line-height:1.6}\n"
"input[type=range]{width:200px}\n"
"</style></head><body><div id=\"wrap\">\n"
"<canvas id=\"c\" width=\"1024\" height=\"600\"></canvas>\n"
"<div id=\"bar\">\n"
" <button data-k=\"UP\">▲ UP</button><button data-k=\"MODE\">▼ MODE(下)</button>\n"
" <button data-k=\"SET\">SET</button><button data-k=\"BACK\">BACK</button><button data-k=\"HOME\">HOME</button>\n"
" <span style=\"width:100%;text-align:center;color:#888;font-size:12px\">蓝牙演示（模拟器专用）：</span>\n"
" <button data-d=\"CALL_IN\">来电</button><button data-d=\"CALL_ANSWER\">接听</button><button data-d=\"CALL_HANGUP\">挂断</button>\n"
" <button data-d=\"MUSIC_PLAYPAUSE\">播放/暂停</button><button data-d=\"MUSIC_NEXT\">下一曲</button><button data-d=\"BT_TOGGLE\">蓝牙 连/断</button>\n"
" <label>跳到页面 <select id=\"pg\"><option value=\"\">（按键正常使用）</option><option value=\"home_comfort\">1.1 主页·舒适</option><option value=\"home_eco\">1.1 主页·经济</option><option value=\"home_sport\">1.1 主页·运动</option><option value=\"home_nolink\">1.1 主页·蓝牙未连接</option><option value=\"home_call\">1.1 主页·来电</option><option value=\"link_wait\">1.2 亿联未连接</option><option value=\"link_nav\">1.3 亿联已连接</option><option value=\"status\">1.4 车辆状态</option><option value=\"reverse\">1.5 倒车</option><option value=\"dvr\">1.6 行车记录仪</option><option value=\"set_lang\">2.1 语言</option><option value=\"set_volume\">2.2 音量</option><option value=\"set_bt\">2.3 蓝牙</option><option value=\"set_display\">2.4 显示</option><option value=\"set_time\">2.5 时间</option><option value=\"set_unit\">2.6 单位</option><option value=\"set_bright\">2.7 亮度</option><option value=\"set_system\">2.8 系统</option><option value=\"set_ota\">2.8 OTA</option><option value=\"set_fault\">2.8 故障信息</option><option value=\"ota_hmi\">2.8 OTA 升级中</option><option value=\"music\">3.1 音乐</option><option value=\"music_call\">3.2 来电提示</option><option value=\"music_hangup\">3.3 挂断提示</option></select></label>\n"
" <label>车速 <input id=\"sp\" type=\"range\" min=\"0\" max=\"150\" value=\"0\"> <b id=\"spv\">0</b> km/h</label>\n"
"</div>\n"
"<div id=\"st\">连接中…</div>\n"
"<div id=\"help\">键盘：↑=UP　↓=MODE(下)　Enter/空格=SET　Backspace/Esc=BACK　H=HOME　按住 SET/BACK 超过 0.6 秒 = 长按。<br>\n"
#if SIM_WEB_POINTER
"画面右边缘有屏幕虚拟按键（UP / DOWN / SET / BACK / HOME），直接用鼠标点画面；最上面的键盘钮收起 / 展开，按住 SET / BACK 约半秒 = 长按。<br>\n"
#endif
"「跳到页面」直接显示设计稿的任意一页（按任意键恢复按键导航）。设置页要车速为 0 才能停留（沿用的业务规则），请先把车速滑到 0；开机自检约 3 秒。</div></div>\n"
"<script>\n"
"const W=1024,H=600,cv=document.getElementById('c'),ctx=cv.getContext('2d'),img=ctx.createImageData(W,H),st=document.getElementById('st');\n"
"let seq=0,frames=0,t0=performance.now();\n"
"async function loop(){\n"
"  for(;;){\n"
"    try{\n"
"      const r=await fetch('/frame?seq='+seq,{cache:'no-store'});\n"
"      if(r.status===200){\n"
"        seq=+r.headers.get('X-Seq'); const state=r.headers.get('X-State')||'';\n"
"        const b=new Uint16Array(await r.arrayBuffer()), d=img.data;\n"
"        for(let i=0,j=0;i<b.length;i++,j+=4){const v=b[i];\n"
"          d[j]=((v>>8)&0xF8)|(v>>13); d[j+1]=((v>>3)&0xFC)|((v>>9)&3); d[j+2]=((v<<3)&0xF8)|((v>>2)&7); d[j+3]=255;}\n"
"        ctx.putImageData(img,0,0); frames++;\n"
"        const dt=(performance.now()-t0)/1000; st.textContent=state+'   |   '+(frames/dt).toFixed(1)+' fps';\n"
"        if(dt>5){frames=0;t0=performance.now();}\n"
"      }\n"
"    }catch(e){ st.textContent='与模拟器断开，重试中…'; await new Promise(r=>setTimeout(r,800)); }\n"
"  }\n"
"}\n"
"loop();\n"
"const KEYMAP={ArrowUp:'UP',ArrowDown:'MODE',Enter:'SET',' ':'SET',Backspace:'BACK',Escape:'BACK',h:'HOME',H:'HOME'};\n"
"const down=new Set();\n"
"function send(k,ev){fetch('/key?c='+k+'&ev='+ev,{cache:'no-store'}).catch(()=>{});}\n"
"addEventListener('keydown',e=>{const k=KEYMAP[e.key]; if(!k)return; e.preventDefault(); if(e.repeat||down.has(e.key))return; down.add(e.key); send(k,'down');});\n"
"addEventListener('keyup',e=>{const k=KEYMAP[e.key]; if(!k)return; e.preventDefault(); down.delete(e.key); send(k,'up');});\n"
"document.querySelectorAll('button[data-k]').forEach(b=>{\n"
"  const k=b.dataset.k; let on=false;\n"
"  const dn=e=>{e.preventDefault(); if(on)return; on=true; b.classList.add('on'); send(k,'down');};\n"
"  const up=e=>{e.preventDefault(); if(!on)return; on=false; b.classList.remove('on'); send(k,'up');};\n"
"  b.addEventListener('mousedown',dn); b.addEventListener('mouseup',up); b.addEventListener('mouseleave',up);\n"
"  b.addEventListener('touchstart',dn,{passive:false}); b.addEventListener('touchend',up,{passive:false});\n"
"});\n"
#if SIM_WEB_POINTER
"/* 点屏幕：画布上的鼠标 / 触摸坐标换成 1024x600 发给模拟器。请求排队按序发，免得松开比按下先到 */\n"
"let pq=Promise.resolve(),pmove=0;\n"
"function ptr(e,d){const r=cv.getBoundingClientRect();const x=Math.round((e.clientX-r.left)*W/r.width),y=Math.round((e.clientY-r.top)*H/r.height);\n"
"  pq=pq.then(()=>fetch('/ptr?x='+x+'&y='+y+'&d='+d,{cache:'no-store'})).catch(()=>{});}\n"
"cv.style.touchAction='none'; cv.style.cursor='pointer';\n"
"cv.addEventListener('pointerdown',e=>{e.preventDefault(); cv.setPointerCapture(e.pointerId); ptr(e,1);});\n"
"cv.addEventListener('pointermove',e=>{if(e.buttons&&performance.now()-pmove>50){pmove=performance.now(); ptr(e,1);}});\n"
"cv.addEventListener('pointerup',e=>{e.preventDefault(); ptr(e,0);});\n"
"cv.addEventListener('pointercancel',e=>{ptr(e,0);});\n"
#endif
"document.getElementById('pg').addEventListener('change',e=>{if(e.target.value)fetch('/demo?a=PAGE='+e.target.value,{cache:'no-store'}).catch(()=>{});});\n"
"document.querySelectorAll('button[data-d]').forEach(b=>b.addEventListener('click',()=>fetch('/demo?a='+b.dataset.d,{cache:'no-store'}).catch(()=>{})));\n"
"const sp=document.getElementById('sp'),spv=document.getElementById('spv');\n"
"sp.addEventListener('input',()=>{spv.textContent=sp.value; fetch('/speed?v='+sp.value,{cache:'no-store'}).catch(()=>{});});\n"
"</script></body></html>\n"
"\n"
;

static long now_ms(void) { struct timespec t; clock_gettime(CLOCK_MONOTONIC, &t); return t.tv_sec * 1000L + t.tv_nsec / 1000000L; }

static int send_all(int fd, const void *buf, size_t n)
{
    const char *p = (const char *)buf;
    while (n) { ssize_t w = send(fd, p, n, MSG_NOSIGNAL); if (w <= 0) return -1; p += w; n -= (size_t)w; }
    return 0;
}

static int qget(const char *path, const char *key, char *out, size_t n)
{
    const char *q = strchr(path, '?'); if (!q) return 0;
    size_t kl = strlen(key);
    for (q++; *q; ) {
        if (!strncmp(q, key, kl) && q[kl] == '=') {
            q += kl + 1; size_t i = 0;
            while (*q && *q != '&' && i + 1 < n) out[i++] = *q++;
            out[i] = 0; return 1;
        }
        const char *a = strchr(q, '&'); if (!a) break; q = a + 1;
    }
    return 0;
}

static void push_ev(const char *name, int down, int speed)
{
    pthread_mutex_lock(&g_mu);
    int nt = (g_qt + 1) % 128;
    if (nt != g_qh) { snprintf(g_q[g_qt].name, sizeof g_q[g_qt].name, "%s", name); g_q[g_qt].down = down; g_q[g_qt].speed = speed; g_qt = nt; }
    pthread_mutex_unlock(&g_mu);
}

static void reply(int fd, const char *status, const char *ctype, const void *body, size_t n, const char *extra)
{
    char h[1800];
    int hl = snprintf(h, sizeof h, "HTTP/1.1 %s\r\nContent-Type: %s\r\nContent-Length: %zu\r\nCache-Control: no-store\r\nConnection: close\r\n%s\r\n",
                      status, ctype, n, extra ? extra : "");
    if (send_all(fd, h, (size_t)hl) == 0 && n) send_all(fd, body, n);
}

static void *client(void *arg)
{
    int fd = (int)(intptr_t)arg;
    char buf[2048]; int n = 0;
    struct timeval tv = { 5, 0 }; setsockopt(fd, SOL_SOCKET, SO_RCVTIMEO, &tv, sizeof tv);
    while (n < (int)sizeof buf - 1) { int r = (int)recv(fd, buf + n, sizeof buf - 1 - n, 0); if (r <= 0) break; n += r; buf[n] = 0; if (strstr(buf, "\r\n\r\n")) break; }
    if (n <= 0) { close(fd); return NULL; }
    char method[8] = "", path[512] = "";
    sscanf(buf, "%7s %511s", method, path);
    char v[32];
    g_last_req_ms = now_ms();

    if (!strncmp(path, "/frame", 6)) {
        uint32_t cs = 0; if (qget(path, "seq", v, sizeof v)) cs = (uint32_t)strtoul(v, NULL, 10);
        uint16_t *copy = (uint16_t *)malloc(FB_BYTES); char state[1100]; uint32_t seq;
        struct timespec dl; clock_gettime(CLOCK_REALTIME, &dl); dl.tv_sec += 2;
        pthread_mutex_lock(&g_mu);
        if (cs > g_seq) cs = 0;                                   /* simulator restarted */
        while (g_seq == 0 || g_seq <= cs) { if (pthread_cond_timedwait(&g_cv, &g_mu, &dl) == ETIMEDOUT) break; }
        int have = (g_seq != 0 && g_seq > cs);
        if (have) { memcpy(copy, g_fb, FB_BYTES); snprintf(state, sizeof state, "%s", g_state); }
        seq = g_seq;
        pthread_mutex_unlock(&g_mu);
        if (have && copy) {
            char ex[1400]; snprintf(ex, sizeof ex, "X-Seq: %u\r\nX-State: %s\r\n", seq, state);
            reply(fd, "200 OK", "application/octet-stream", copy, FB_BYTES, ex);
        } else {
            char ex[64]; snprintf(ex, sizeof ex, "X-Seq: %u\r\n", seq);
            reply(fd, "204 No Content", "text/plain", "", 0, ex);
        }
        free(copy);
    } else if (!strncmp(path, "/key", 4)) {
        char c[16] = "", e[8] = "";
        if (qget(path, "c", c, sizeof c) && qget(path, "ev", e, sizeof e)) push_ev(c, !strcmp(e, "down"), 0);
        reply(fd, "200 OK", "text/plain", "ok", 2, NULL);
#if SIM_WEB_POINTER
    } else if (!strncmp(path, "/ptr", 4)) {              /* /ptr?x=<0..1023>&y=<0..599>&d=<1 按下 | 0 松开> */
        char xs[12] = "", ys[12] = "", ds[4] = "";
        if (qget(path, "x", xs, sizeof xs) && qget(path, "y", ys, sizeof ys) && qget(path, "d", ds, sizeof ds)) {
            int x = atoi(xs), y = atoi(ys);
            if (x < 0) x = 0;
            if (x > 4095) x = 4095;
            if (y < 0) y = 0;
            if (y > 4095) y = 4095;
            push_ev("PTR", atoi(ds) != 0, (y << 16) | x);   /* 队列里的 speed 字段借来放坐标：(y << 16) | x */
        }
        reply(fd, "200 OK", "text/plain", "ok", 2, NULL);
#endif
    } else if (!strncmp(path, "/demo", 5)) {
        char a[24] = "";
        if (qget(path, "a", a, sizeof a)) { char nm[32]; snprintf(nm, sizeof nm, "D:%s", a); push_ev(nm, 0, 0); }
        reply(fd, "200 OK", "text/plain", "ok", 2, NULL);
    } else if (!strncmp(path, "/speed", 6)) {
        if (qget(path, "v", v, sizeof v)) push_ev("SPEED", 0, atoi(v));
        reply(fd, "200 OK", "text/plain", "ok", 2, NULL);
    } else if (!strcmp(path, "/") || !strncmp(path, "/index", 6) || !strncmp(path, "/?", 2)) {
        reply(fd, "200 OK", "text/html; charset=utf-8", INDEX_HTML, sizeof INDEX_HTML - 1, NULL);
    } else {
        reply(fd, "404 Not Found", "text/plain", "not found", 9, NULL);
    }
    close(fd);
    return NULL;
}

static void *acceptor(void *arg)
{
    int ls = (int)(intptr_t)arg;
    for (;;) {
        int fd = accept(ls, NULL, NULL);
        if (fd < 0) { if (errno == EINTR) continue; usleep(100000); continue; }
        pthread_t t; if (pthread_create(&t, NULL, client, (void *)(intptr_t)fd) == 0) pthread_detach(t); else close(fd);
    }
    return NULL;
}

int sim_web_start(int port)
{
    int ls = socket(AF_INET, SOCK_STREAM, 0); if (ls < 0) { perror("socket"); return -1; }
    int one = 1; setsockopt(ls, SOL_SOCKET, SO_REUSEADDR, &one, sizeof one);
    struct sockaddr_in a; memset(&a, 0, sizeof a); a.sin_family = AF_INET; a.sin_port = htons((uint16_t)port); a.sin_addr.s_addr = htonl(INADDR_LOOPBACK);
    if (bind(ls, (struct sockaddr *)&a, sizeof a) < 0) { perror("bind"); close(ls); return -1; }
    if (listen(ls, 16) < 0) { perror("listen"); close(ls); return -1; }
    pthread_t t; pthread_create(&t, NULL, acceptor, (void *)(intptr_t)ls); pthread_detach(t);
    fprintf(stderr, "[sim] web viewer: http://localhost:%d\n", port);
    return 0;
}

int sim_web_wants_frame(void) { return now_ms() - g_last_req_ms < 3000; }

/* returns 1 and fills one event, or 0. speed events: name="SPEED", *speed=value */
int sim_web_pop(char *name, int *down, int *speed)   /* name 缓冲至少 32 字节 */
{
    int r = 0;
    pthread_mutex_lock(&g_mu);
    if (g_qh != g_qt) { snprintf(name, 32, "%s", g_q[g_qh].name); *down = g_q[g_qh].down; *speed = g_q[g_qh].speed; g_qh = (g_qh + 1) % 128; r = 1; }
    pthread_mutex_unlock(&g_mu);
    return r;
}

/* fb: FB_W*FB_H RGB565. Only bumps the sequence if the image changed or the state text changed. */
void sim_web_publish(const uint16_t *fb, const char *state)
{
    pthread_mutex_lock(&g_mu);
    int changed = (g_seq == 0) || memcmp(g_fb, fb, FB_BYTES) != 0 || strcmp(g_state, state) != 0;
    if (changed) { memcpy(g_fb, fb, FB_BYTES); snprintf(g_state, sizeof g_state, "%s", state); g_seq++; pthread_cond_broadcast(&g_cv); }
    pthread_mutex_unlock(&g_mu);
}
