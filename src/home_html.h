#ifndef HOME_HTML_H
#define HOME_HTML_H

#include <stddef.h>
#include <stdint.h>
#include <stdio.h>

static void build_home_html_u8(char *out, size_t out_sz, int dark, uint32_t rules, int adb_on, const char *mod_key) {
    const char *bg   = dark ? "radial-gradient(circle at 50% 18%,rgba(168,85,247,.20),transparent 48%),radial-gradient(circle at 82% 82%,rgba(109,40,217,.14),transparent 45%),#050508" : "radial-gradient(circle at 50% 18%,rgba(168,85,247,.14),transparent 48%),#F4F4F8";
    const char *fg   = dark ? "#F8FAFC" : "#0F172A";
    const char *mut  = dark ? "rgba(226,232,240,.56)" : "rgba(15,23,42,.56)";
    const char *gls  = dark ? "rgba(14,12,22,.74)" : "rgba(255,255,255,.78)";
    const char *bdr  = dark ? "rgba(168,85,247,.26)" : "rgba(126,34,206,.18)";
    const char *pill = dark ? "rgba(255,255,255,.045)" : "rgba(255,255,255,.65)";
    const char *mk   = (mod_key && mod_key[0]) ? mod_key : "Ctrl";

    snprintf(out, out_sz,
        "<!doctype html><html><head><meta charset='utf-8'>"
        "<meta http-equiv='Content-Security-Policy' content=\"default-src 'none'; style-src 'unsafe-inline'; form-action https://duckduckgo.com;\">"
        "<title>4x</title><style>"
        "*{box-sizing:border-box;margin:0;padding:0}"
        "html,body{height:100%%;overflow:hidden}"
        "body{background:%s;color:%s;font-family:-apple-system,BlinkMacSystemFont,'Segoe UI',system-ui,sans-serif;"
        "display:flex;align-items:center;justify-content:center;padding:24px}"
        "@keyframes bar{0%%{width:0;opacity:1}70%%{width:100%%;opacity:1}100%%{width:100%%;opacity:0}}"
        "@keyframes pop{0%%{opacity:0;transform:scale(.88) translateY(14px)}100%%{opacity:1;transform:scale(1) translateY(0)}}"
        "@keyframes rise{0%%{opacity:0;transform:translateY(12px)}100%%{opacity:1;transform:translateY(0)}}"
        "@keyframes spin{0%%{transform:rotate(-8deg) scale(.92);opacity:0}100%%{transform:rotate(0deg) scale(1);opacity:1}}"
        "@keyframes glow{0%%,100%%{filter:drop-shadow(0 0 12px rgba(168,85,247,.45))}50%%{filter:drop-shadow(0 0 22px rgba(192,132,252,.8))}}"
        ".loader{position:fixed;top:0;left:0;height:2px;background:linear-gradient(90deg,#7E22CE,#C084FC,#E879F9);animation:bar .85s cubic-bezier(.16,1,.3,1) forwards}"
        ".card{width:min(580px,100%%);padding:38px 32px 30px;border-radius:26px;background:%s;"
        "border:1px solid %s;backdrop-filter:blur(28px) saturate(160%%);-webkit-backdrop-filter:blur(28px) saturate(160%%);"
        "box-shadow:0 28px 70px rgba(0,0,0,.55),inset 0 1px 0 rgba(255,255,255,.14);text-align:center;"
        "animation:pop .55s cubic-bezier(.16,1,.3,1) both}"
        ".brand{display:inline-flex;align-items:center;gap:14px;margin-bottom:24px;animation:spin .65s cubic-bezier(.16,1,.3,1) both}"
        ".brand svg{width:48px;height:48px;border-radius:13px;animation:glow 3.6s ease-in-out infinite}"
        ".brand span{font-size:28px;font-weight:700;letter-spacing:-.8px;background:linear-gradient(135deg,#fff,#C084FC);-webkit-background-clip:text;-webkit-text-fill-color:transparent}"
        ".search{display:flex;gap:8px;padding:6px 6px 6px 18px;border-radius:999px;background:%s;border:1px solid %s;"
        "animation:rise .55s .08s cubic-bezier(.16,1,.3,1) both;transition:border-color .2s,box-shadow .2s}"
        ".search:focus-within{border-color:#A855F7;box-shadow:0 0 0 3px rgba(168,85,247,.22)}"
        ".search input{flex:1;background:transparent;border:0;color:%s;font-size:15px;outline:none;min-width:0}"
        ".search input::placeholder{color:%s}"
        ".search button{padding:9px 22px;border-radius:999px;border:0;background:linear-gradient(135deg,#9333EA,#C084FC);"
        "color:#fff;font-size:13px;font-weight:600;cursor:pointer;transition:transform .12s,opacity .15s}"
        ".search button:hover{opacity:.92;transform:translateY(-1px)}"
        ".links{display:flex;justify-content:center;flex-wrap:wrap;gap:8px;margin-top:20px;animation:rise .55s .15s cubic-bezier(.16,1,.3,1) both}"
        ".links a{padding:7px 15px;border-radius:999px;background:%s;border:1px solid rgba(255,255,255,.11);color:%s;"
        "text-decoration:none;font-size:12.5px;font-weight:500;transition:background .15s,border-color .15s,transform .15s}"
        ".links a:hover{background:rgba(168,85,247,.18);border-color:rgba(192,132,252,.45);transform:translateY(-1px)}"
        ".meta{margin-top:22px;font-size:11.5px;color:%s;letter-spacing:.25px;animation:rise .55s .22s cubic-bezier(.16,1,.3,1) both}"
        "</style></head><body><div class='loader'></div><div class='card'>"
        "<div class='brand'><svg viewBox='0 0 64 64'>"
        "<defs><linearGradient id='g' x1='0' y1='0' x2='1' y2='1'><stop offset='0%%' stop-color='#F5F3FF'/><stop offset='50%%' stop-color='#A855F7'/><stop offset='100%%' stop-color='#6B21A8'/></linearGradient></defs>"
        "<rect width='64' height='64' rx='15' fill='#050508' stroke='rgba(192,132,252,.35)' stroke-width='2'/>"
        "<path d='M18 17H26L33 28L40 17H48L37 32L49 47H41L33 36L25 47H17L29 32Z' fill='url(#g)'/>"
        "<ellipse cx='33' cy='32' rx='24' ry='9' transform='rotate(-22 33 32)' fill='none' stroke='#C084FC' stroke-width='2.2' stroke-opacity='.85'/>"
        "</svg><span>4x</span></div>"
        "<form class='search' action='https://duckduckgo.com/' method='GET'>"
        "<input name='q' placeholder='Search DuckDuckGo or enter URL...' autofocus>"
        "<button type='submit'>Go</button></form>"
        "<div class='links'>"
        "<a href='https://duckduckgo.com'>DuckDuckGo</a>"
        "<a href='https://en.wikipedia.org'>Wikipedia</a>"
        "<a href='https://github.com'>GitHub</a>"
        "<a href='https://www.youtube.com'>YouTube</a>"
        "</div>"
        "<div class='meta'>Zero-Trace &middot; Shield %s (%u rules) &middot; %s+L / %s+T</div>"
        "</div></body></html>",
        bg, fg, gls, bdr, pill, bdr, fg, mut, pill, fg, mut,
        adb_on ? "ON" : "OFF", (unsigned)rules, mk, mk);
}

#endif /* HOME_HTML_H */
