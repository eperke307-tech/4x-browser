#ifndef HOME_HTML_H
#define HOME_HTML_H

#include <stdio.h>
#include <stddef.h>
#include <stdint.h>

static void build_home_html_u8(char *out, size_t out_sz, int dark, uint32_t rules, int adb_on, const char *mod_key) {
    const char *bg   = dark ? "#090d16" : "#f4f7fb";
    const char *bg2  = dark ? "#0f172a" : "#e8eff8";
    const char *card = dark ? "rgba(22,27,38,0.88)" : "rgba(255,255,255,0.92)";
    const char *fg   = dark ? "#f1f5f9" : "#0f172a";
    const char *dim  = dark ? "#94a3b8" : "#475569";
    const char *brd  = dark ? "rgba(56,189,248,0.22)" : "rgba(15,23,42,0.12)";
    const char *acc  = "#1793d1";
    const char *mk   = mod_key ? mod_key : "Ctrl";

    snprintf(out, out_sz,
        "<!DOCTYPE html><html><head><meta charset='utf-8'>"
        "<meta http-equiv='Content-Security-Policy' content=\"default-src 'none'; style-src 'unsafe-inline'; form-action https://duckduckgo.com;\">"
        "<title>4x Browser</title><style>"
        "*{box-sizing:border-box;margin:0;padding:0;font-family:-apple-system,'Segoe UI',system-ui,sans-serif;}"
        "body{background:radial-gradient(circle at 50%% 18%%,rgba(23,147,209,0.18),transparent 52%%),linear-gradient(180deg,%s,%s);color:%s;min-height:100vh;display:flex;align-items:center;justify-content:center;padding:24px;}"
        ".wrap{width:100%%;max-width:700px;text-align:center;}"
        ".logo-wrap{position:relative;display:inline-block;margin-bottom:10px;}"
        ".glow{position:absolute;inset:-10px;background:radial-gradient(circle,rgba(72,202,255,0.38),transparent 68%%);filter:blur(12px);z-index:0;}"
        ".logo{position:relative;z-index:1;width:96px;height:96px;animation:bob 3.4s ease-in-out infinite;filter:drop-shadow(0 8px 20px rgba(23,147,209,0.28));}"
        "@keyframes bob{0%%,100%%{transform:translateY(0)}50%%{transform:translateY(-4px)}}"
        "h1{font-size:30px;font-weight:800;letter-spacing:-0.6px;margin-bottom:4px;}"
        ".sub{color:%s;font-size:13px;margin-bottom:16px;}"
        ".pills{display:flex;flex-wrap:wrap;justify-content:center;gap:8px;margin-bottom:20px;}"
        ".pill{background:%s;border:1px solid %s;border-radius:999px;padding:5px 12px;font-size:11.5px;font-weight:600;color:%s;backdrop-filter:blur(8px);}"
        ".pill b{color:#38bdf8;}"
        ".search{display:flex;gap:8px;background:%s;border:1px solid %s;border-radius:16px;padding:7px 9px;margin-bottom:24px;box-shadow:0 8px 28px rgba(0,0,0,0.14);}"
        ".search:focus-within{border-color:#38bdf8;}"
        ".search input{flex:1;background:transparent;border:none;outline:none;color:%s;font-size:15px;padding:7px 10px;}"
        ".search button{background:linear-gradient(135deg,#38bdf8,%s);color:#fff;border:none;border-radius:11px;padding:9px 20px;font-weight:700;cursor:pointer;}"
        ".grid{display:grid;grid-template-columns:repeat(4,1fr);gap:10px;margin-bottom:18px;}"
        "@media(max-width:560px){.grid{grid-template-columns:repeat(2,1fr);}}"
        ".tile{display:flex;flex-direction:column;align-items:center;justify-content:center;gap:7px;background:%s;border:1px solid %s;border-radius:14px;padding:15px 8px;text-decoration:none;color:%s;font-size:13px;font-weight:600;transition:transform .14s,border-color .14s;}"
        ".tile:hover{transform:translateY(-2px);border-color:#38bdf8;}"
        ".dot{width:10px;height:10px;border-radius:50%%;}"
        ".keys{font-size:11.5px;color:%s;opacity:0.88;}"
        ".keys code{background:%s;border:1px solid %s;border-radius:5px;padding:2px 6px;font-size:11px;color:%s;}"
        "</style></head><body><div class='wrap'>"
        "<div class='logo-wrap'><div class='glow'></div>"
        "<svg class='logo' viewBox='0 0 256 256'>"
        "<defs><clipPath id='al'><polygon points='0,0 128,0 128,130 105,256 0,256'/></clipPath>"
        "<path id='ap' d='M128,20 C115,53 102,84 85,112 L121,127 L79,121 C59,158 43,190 29,219 C66,196 95,186 112,184 C108,148 115,124 128,124 C141,124 148,148 144,184 C161,186 190,196 227,219 C213,190 197,158 177,121 L137,127 L171,112 C154,84 141,53 128,20 Z'/></defs>"
        "<rect x='10' y='10' width='236' height='236' rx='56' fill='#0a0f1a' stroke='#1793d1' stroke-width='7'/>"
        "<use href='#ap' fill='#1793d1'/><use href='#ap' fill='#48caff' clip-path='url(#al)'/>"
        "<rect x='63' y='144' width='130' height='69' rx='18' fill='#0a0f1a' stroke='#48caff' stroke-width='5.5'/>"
        "<polygon points='106,157 117,157 117,200 106,200' fill='#f8faff'/>"
        "<polygon points='106,157 116,157 91,189 81,189' fill='#f8faff'/>"
        "<polygon points='81,181 122,181 122,190 81,190' fill='#f8faff'/>"
        "<polygon points='134,157 146,157 174,200 162,200' fill='#48caff'/>"
        "<polygon points='162,157 174,157 146,200 134,200' fill='#48caff'/>"
        "</svg></div>"
        "<h1>4x Browser</h1>"
        "<div class='sub'>Untraceable &bull; Hardened &bull; Full Web + 0.5 MB Lite Mode</div>"
        "<div class='pills'>"
        "<span class='pill'><b>InPrivate</b> Zero-Trace</span>"
        "<span class='pill'>Shield: <b>%u</b> (%s)</span>"
        "<span class='pill'><b>Anti-FP</b> Active</span>"
        "<span class='pill'><b>AES-256-GCM</b> Vault</span>"
        "</div>"
        "<form class='search' action='https://duckduckgo.com/' method='get'>"
        "<input name='q' placeholder='Search privately with DuckDuckGo or enter URL above...' autofocus>"
        "<button type='submit'>Search</button></form>"
        "<div class='grid'>"
        "<a class='tile' href='https://www.youtube.com/'><span class='dot' style='background:#ff4444'></span>YouTube</a>"
        "<a class='tile' href='https://www.google.com/'><span class='dot' style='background:#4285f4'></span>Google</a>"
        "<a class='tile' href='https://en.wikipedia.org/'><span class='dot' style='background:#94a3b8'></span>Wikipedia</a>"
        "<a class='tile' href='https://github.com/'><span class='dot' style='background:#4ade80'></span>GitHub</a>"
        "<a class='tile' href='https://www.reddit.com/'><span class='dot' style='background:#ff6314'></span>Reddit</a>"
        "<a class='tile' href='https://www.twitch.tv/'><span class='dot' style='background:#a855f7'></span>Twitch</a>"
        "<a class='tile' href='https://open.spotify.com/'><span class='dot' style='background:#22c55e'></span>Spotify</a>"
        "<a class='tile' href='https://news.ycombinator.com/'><span class='dot' style='background:#f59e0b'></span>Hacker News</a>"
        "</div>"
        "<div class='keys'><code>%s+L</code> URL &nbsp; <code>%s+T</code> New Tab &nbsp; <code>%s+Shift+V</code> Vault &nbsp; <code>%s+Shift+Del</code> Wipe</div>"
        "</div></body></html>",
        bg, bg2, fg, dim,
        card, brd, fg,
        card, brd, fg, acc,
        card, brd, fg,
        dim, card, brd, fg,
        (unsigned)rules, adb_on ? "ON" : "OFF",
        mk, mk, mk, mk
    );
    out[out_sz - 1] = '\0';
}

#endif /* HOME_HTML_H */
