#ifndef HOME_HTML_H
#define HOME_HTML_H

#include <stddef.h>
#include <stdint.h>
#include <stdio.h>

static void build_home_html_u8(char *out, size_t out_sz, int dark, uint32_t rules, int adb_on, const char *mod_key) {
    const char *bg   = dark ? "radial-gradient(circle at 20% 15%,rgba(56,189,248,.14),transparent 42%),radial-gradient(circle at 80% 85%,rgba(99,102,241,.12),transparent 45%),rgba(11,14,20,.84)" : "radial-gradient(circle at 20% 15%,rgba(14,165,233,.12),transparent 42%),rgba(241,245,249,.88)";
    const char *fg   = dark ? "#F1F5F9" : "#0F172A";
    const char *mut  = dark ? "rgba(226,232,240,.58)" : "rgba(15,23,42,.56)";
    const char *gls  = dark ? "rgba(255,255,255,.065)" : "rgba(255,255,255,.68)";
    const char *bdr  = dark ? "rgba(255,255,255,.15)" : "rgba(15,23,42,.12)";
    const char *pill = dark ? "rgba(255,255,255,.05)" : "rgba(255,255,255,.55)";
    const char *mk   = (mod_key && mod_key[0]) ? mod_key : "Ctrl";

    snprintf(out, out_sz,
        "<!doctype html><html><head><meta charset='utf-8'>"
        "<meta http-equiv='Content-Security-Policy' content=\"default-src 'none'; style-src 'unsafe-inline'; form-action https://duckduckgo.com;\">"
        "<title>4x</title><style>"
        "*{box-sizing:border-box;margin:0;padding:0}"
        "html,body{height:100%%}"
        "body{background:%s;color:%s;font-family:-apple-system,BlinkMacSystemFont,'Segoe UI',system-ui,sans-serif;"
        "display:flex;align-items:center;justify-content:center;padding:24px}"
        ".glass{width:min(600px,100%%);padding:36px 32px 28px;border-radius:26px;background:%s;"
        "border:1px solid %s;backdrop-filter:blur(28px) saturate(160%%);-webkit-backdrop-filter:blur(28px) saturate(160%%);"
        "box-shadow:0 24px 60px rgba(0,0,0,.32),inset 0 1px 0 rgba(255,255,255,.22);text-align:center}"
        ".brand{display:inline-flex;align-items:center;gap:12px;margin-bottom:22px}"
        ".brand svg{width:38px;height:38px;border-radius:10px}"
        ".brand span{font-size:26px;font-weight:700;letter-spacing:-.6px}"
        ".search{display:flex;gap:8px;padding:6px 6px 6px 18px;border-radius:999px;background:%s;border:1px solid %s}"
        ".search:focus-within{border-color:rgba(125,211,252,.6)}"
        ".search input{flex:1;background:transparent;border:0;color:%s;font-size:15px;outline:none;min-width:0}"
        ".search input::placeholder{color:%s}"
        ".search button{padding:9px 20px;border-radius:999px;border:0;background:rgba(125,211,252,.22);"
        "color:%s;font-size:13px;font-weight:600;cursor:pointer;border:1px solid rgba(125,211,252,.35)}"
        ".search button:hover{background:rgba(125,211,252,.34)}"
        ".links{display:flex;justify-content:center;flex-wrap:wrap;gap:8px;margin-top:20px}"
        ".links a{padding:7px 14px;border-radius:999px;background:%s;border:1px solid %s;color:%s;"
        "text-decoration:none;font-size:12.5px;font-weight:500;transition:background .15s}"
        ".links a:hover{background:rgba(255,255,255,.12)}"
        ".meta{margin-top:22px;font-size:11.5px;color:%s;letter-spacing:.2px}"
        "</style></head><body><div class='glass'>"
        "<div class='brand'><svg viewBox='0 0 64 64'>"
        "<rect width='64' height='64' rx='15' fill='#0E121C' stroke='rgba(255,255,255,.22)' stroke-width='2'/>"
        "<path d='M28 18H32V46H28ZM28 18H31.5L17 37H13.5ZM13.5 34H34V38H13.5Z' fill='#F4F7FC'/>"
        "<path d='M36 24H40.5L51 46H46.5ZM46.5 24H51L40.5 46H36Z' fill='#7DD3FC'/>"
        "</svg><span>4x</span></div>"
        "<form class='search' action='https://duckduckgo.com/' method='GET'>"
        "<input name='q' placeholder='Search DuckDuckGo or enter address...' autofocus>"
        "<button type='submit'>Go</button></form>"
        "<div class='links'>"
        "<a href='https://duckduckgo.com'>DuckDuckGo</a>"
        "<a href='https://en.wikipedia.org'>Wikipedia</a>"
        "<a href='https://github.com'>GitHub</a>"
        "<a href='https://www.youtube.com'>YouTube</a>"
        "</div>"
        "<div class='meta'>Zero-Trace &middot; Shield %s (%u rules) &middot; %s+L / %s+T</div>"
        "</div></body></html>",
        bg, fg, gls, bdr, pill, bdr, fg, mut, fg, pill, bdr, fg, mut,
        adb_on ? "ON" : "OFF", (unsigned)rules, mk, mk);
}

#endif /* HOME_HTML_H */
