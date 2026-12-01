#include "../src/browser.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <assert.h>
#ifndef _WIN32
#include <unistd.h>
#endif

XMutex g_tab_cs;
int g_adblock_enabled = 1;
static Tab *g_active_test_tab = NULL;
static volatile int g_done_flag = 0;

int app_tab_is_alive(const Tab *t, uint32_t gen) {
    return (t && t == g_active_test_tab && t->load_gen == gen);
}

void app_on_load_complete(XWnd wnd, uint32_t gen, Tab *t) {
    (void)gen; (void)t;
#ifdef _WIN32
    if (wnd) PostMessageW(wnd, WM_APP_LOAD_COMPLETE, (WPARAM)gen, (LPARAM)t);
#else
    (void)wnd;
#endif
    g_done_flag = 1;
}

static int stream_contains_text(const Tab *t, const char *needle) {
    if (!t || !t->stream || !needle) return 0;
    size_t nlen = strlen(needle);
    if (nlen == 0) return 1;
    char *plain = (char *)x_alloc(t->stream_len + 1);
    if (!plain) return 0;
    uint32_t j = 0;
    for (uint32_t i = 0; i < t->stream_len; ) {
        uint8_t b = t->stream[i];
        if (b == OP_STYLE && i + 1 < t->stream_len) { i += 2; continue; }
        if (b == OP_LINK_START && i + 2 < t->stream_len) {
            uint16_t ulen = (uint16_t)(t->stream[i + 1] | (t->stream[i + 2] << 8));
            i += 3U + ulen;
            continue;
        }
        if (b == OP_LINK_END) { i += 1; continue; }
        if (b == OP_INPUT && i + 1 < t->stream_len) { i += 2; continue; }
        plain[j++] = (char)b;
        i++;
    }
    plain[j] = '\0';
    int found = (strstr(plain, needle) != NULL);
    x_free(plain);
    return found;
}

static void test_adblock(void) {
    printf("[test] AdBlock rules: %u\n", (unsigned)adblock_rule_count());
    assert(adblock_rule_count() >= 80000U);

    const char *blocked_hosts[] = {
        "doubleclick.net", "ad.doubleclick.net", "stats.g.doubleclick.net",
        "googlesyndication.com", "pagead2.googlesyndication.com",
        "googleadservices.com", "google-analytics.com",
        "connect.facebook.net", "taboola.com", "cdn.taboola.com",
        "outbrain.com", "adnxs.com", "criteo.com", "scorecardresearch.com",
        "fingerprintjs.com", "fpjs.io", "fullstory.com", "clarity.ms",
        "vortex.data.microsoft.com", "ads.youtube.com", "ads.google.com", "adservice.google.com"
    };
    for (size_t i = 0; i < sizeof(blocked_hosts) / sizeof(blocked_hosts[0]); i++) {
        assert(adblock_is_blocked_host(blocked_hosts[i]) == 1);
    }

    const char *safe_hosts[] = {
        "example.com", "en.wikipedia.org", "hu.wikipedia.org",
        "github.com", "duckduckgo.com", "lite.duckduckgo.com",
        "news.ycombinator.com", "text.npr.org", "telex.hu", "google.com",
        "www.youtube.com", "www.google.com", "www.reddit.com"
    };
    for (size_t i = 0; i < sizeof(safe_hosts) / sizeof(safe_hosts[0]); i++) {
        assert(adblock_is_blocked_host(safe_hosts[i]) == 0);
    }

    assert(adblock_is_blocked_url("https://example.com/pagead/js/adsbygoogle.js") == 1);
    assert(adblock_is_blocked_url("https://example.com/gtag/js?id=G-123") == 1);
    assert(adblock_is_blocked_url("https://example.com/g/collect?v=2") == 1);
    assert(adblock_is_blocked_url("https://example.com/fp.js") == 1);
    assert(adblock_is_blocked_url("https://example.com/articles/hello") == 0);
    assert(adblock_is_blocked_url("https://en.wikipedia.org/wiki/Collection") == 0);

    /* YouTube & Google CDN safety + ad endpoint blocking */
    assert(adblock_is_blocked_url("https://www.youtube.com/watch?v=dQw4w9WgXcQ") == 0);
    assert(adblock_is_blocked_url("https://rr3---sn-4g5e6nze.googlevideo.com/videoplayback?expire=999&mime=video/mp4") == 0);
    assert(adblock_is_blocked_url("https://i.ytimg.com/vi/dQw4w9WgXcQ/hqdefault.jpg") == 0);
    assert(adblock_is_blocked_url("https://www.youtube.com/api/stats/ads?ad_type=video") == 1);
    assert(adblock_is_blocked_url("https://www.youtube.com/pagead/viewthroughconversion/123/") == 1);
    assert(adblock_is_blocked_url("https://www.youtube.com/youtubei/v1/player/ad_break") == 1);
    assert(adblock_is_blocked_url("https://www.youtube.com/youtubei/v1/log_event") == 1);
    assert(adblock_is_blocked_url("https://rr3---sn-4g5e6nze.googlevideo.com/videoplayback?expire=999&oad=1") == 1);

    char url[512] = "https://example.com/post?id=42&utm_source=twitter&fbclid=XYZ123&gclid=999&_ga=1.2#comments";
    int stripped = adblock_clean_url(url);
    assert(stripped == 4);
    assert(strcmp(url, "https://example.com/post?id=42#comments") == 0);

    char yt_share[512] = "https://youtu.be/dQw4w9WgXcQ?si=track123&t=10";
    assert(adblock_clean_url(yt_share) == 1);
    assert(strcmp(yt_share, "https://youtu.be/dQw4w9WgXcQ?t=10") == 0);

    assert(adblock_is_cosmetic_ad("ad-banner") == 1);
    assert(adblock_is_cosmetic_ad("wrapper onetrust-banner-sdk") == 1);
    assert(adblock_is_cosmetic_ad("taboola-below-article") == 1);
    assert(adblock_is_cosmetic_ad("qc-cmp2-container") == 1);
    assert(adblock_is_cosmetic_ad("cc-window") == 1);
    assert(adblock_is_cosmetic_ad("header thread-reader shadow-box breadcrumb") == 0);
    printf("[PASS] AdBlock tests\n");
}

static void test_tab_ram_cap(void) {
    Tab *t = tab_create();
    assert(t != NULL);
    assert(tab_mem_allocated(t) <= TAB_MAX_MEM_BYTES);

    const char *chunk =
        "<p>Hello world from <b>4x Browser</b>! "
        "<a href=\"https://example.com/article/12345\">Read more here</a> "
        "with some extra text to grow the stream buffer toward the 512 KB cap.</p>\n";
    uint32_t clen = (uint32_t)strlen(chunk);

    HtmlParser hp;
    html_parse_begin(&hp, t, "https://example.com/", 1, 1);
    /* Feed ~5 MB of HTML */
    for (int i = 0; i < 30000; i++) {
        html_parse_feed(&hp, chunk, clen);
        assert(tab_mem_allocated(t) <= TAB_MAX_MEM_BYTES);
        assert(tab_mem_used(t) <= TAB_MAX_MEM_BYTES);
        if (t->truncated) break;
    }
    html_parse_end(&hp);
    assert(t->truncated == 1);
    assert(tab_mem_allocated(t) <= TAB_MAX_MEM_BYTES);

    /* Push lines up to absolute arena exhaustion and verify cap is NEVER breached */
    for (int i = 0; i < 30000; i++) {
        PageLine *pl = tab_push_line(t);
        assert(tab_mem_allocated(t) <= TAB_MAX_MEM_BYTES);
        if (!pl) break;
    }
    printf("[test] Stress-capped tab mem_allocated=%u bytes (limit=%u)\n",
           (unsigned)tab_mem_allocated(t), (unsigned)TAB_MAX_MEM_BYTES);
    assert(tab_mem_allocated(t) <= TAB_MAX_MEM_BYTES);

    tab_reset_document(t);
    assert(tab_stream_append(t, "x", 0xFFFFFFFFU) == 0);
    assert(tab_mem_allocated(t) <= TAB_MAX_MEM_BYTES);
    tab_reset_document(t);
    assert(tab_mem_allocated(t) == sizeof(Tab));
    tab_destroy(t);
    printf("[PASS] Tab 0.5 MB RAM cap tests\n");
}

static void test_html_parser_and_urls(void) {
    char out[512];
    url_resolve("https://en.wikipedia.org/wiki/Main_Page", "/wiki/Hungary", out, sizeof(out));
    assert(strcmp(out, "https://en.wikipedia.org/wiki/Hungary") == 0);
    url_resolve("https://example.com/a/b/page.html", "../c.html", out, sizeof(out));
    assert(strcmp(out, "https://example.com/a/c.html") == 0);
    url_resolve("https://example.com/a", "//cdn.example.org/x", out, sizeof(out));
    assert(strcmp(out, "https://cdn.example.org/x") == 0);

    Tab *t = tab_create();
    const char *doc =
        "<html><head><title>Test &amp; Demo</title>"
        "<style>body { color: red; }</style>"
        "<script>if (1 < 2 && 3 > 0) { console.log('ad'); }</script>"
        "</head><body>"
        "<h1>\xC3\x81rv\xC3\xADzt\xC5\xB1r\xC5\x91</h1>"
        "<div class=\"ad-banner\"><div>FAKE SPONSORED AD</div></div>"
        "<div id=\"onetrust-consent-sdk\">Accept Cookies</div>"
        "<div class=\"header thread-reader\"><p>Real &mdash; Content &aacute;!</p></div>"
        "<a href=\"https://doubleclick.net/click\">Ad Link</a>"
        "<a href=\"https://example.com/clean?utm_source=x&id=7\">Clean Link</a>"
        "<img src=\"https://google-analytics.com/collect\" width=\"1\" height=\"1\" alt=\"px\">"
        "</body></html>";

    HtmlParser hp;
    html_parse_begin(&hp, t, "https://example.com/", 1, 1);
    html_parse_feed(&hp, doc, (uint32_t)strlen(doc));
    html_parse_end(&hp);

    assert(strcmp(t->title, "Test & Demo") == 0);
    assert(t->blocked_count >= 4);
    assert(stream_contains_text(t, "\xC3\x81rv\xC3\xADzt\xC5\xB1r\xC5\x91"));
    assert(stream_contains_text(t, "Real \xE2\x80\x94 Content \xC3\xA1!"));
    assert(!stream_contains_text(t, "FAKE SPONSORED AD"));
    assert(!stream_contains_text(t, "Accept Cookies"));
    assert(!stream_contains_text(t, "Ad Link"));
    assert(!stream_contains_text(t, "console.log"));
    assert(stream_contains_text(t, "Clean Link"));

    tab_destroy(t);
    printf("[PASS] HTML parser, UTF-8, rawtext & cosmetic adblock tests\n");
}

static void test_security_and_vault(void) {
    char out[512];
    assert(url_is_safe_scheme("https://example.com/") == 1);
    assert(url_is_safe_scheme("http://localhost:8080/test") == 1);
    assert(url_is_safe_scheme("about:4x") == 1);
    assert(url_is_safe_scheme("javascript:alert(1)") == 0);
    assert(url_is_safe_scheme("file:///C:/Windows/win.ini") == 0);
    assert(url_is_safe_scheme("data:text/html,<script>alert(1)</script>") == 0);
    assert(url_is_safe_scheme("ms-msdt:/id") == 0);
    assert(url_is_safe_scheme("https://evil.com/\r\nX") == 0);

    url_resolve("https://example.com/", "javascript:alert(1)", out, sizeof(out));
    assert(out[0] == '\0');
    url_resolve("https://example.com/", "java\tscript:alert(1)", out, sizeof(out));
    assert(out[0] == '\0');
    url_resolve("https://example.com/", "file:///C:/secret.txt", out, sizeof(out));
    assert(out[0] == '\0');
    url_resolve("https://example.com/", "vbscript:msgbox(1)", out, sizeof(out));
    assert(out[0] == '\0');
    url_resolve("https://example.com/", "ms-msdt:/id", out, sizeof(out));
    assert(out[0] == '\0');

    assert(url_is_local_host("localhost") == 1);
    assert(url_is_local_host("api.localhost") == 1);
    assert(url_is_local_host("127.0.0.1") == 1);
    assert(url_is_local_host("169.254.169.254") == 1);
    assert(url_is_local_host("[::1]") == 1);
    assert(url_is_local_host("[fd00::1]") == 1);
    assert(url_is_local_host("fdroid.org") == 0);
    assert(url_is_local_host("example.com") == 0);

    Tab *t = tab_create();
    html_render_error(t, "https://bad.test/<a href='x'>INJECT</a>", "<b>Err</b>");
    assert(stream_contains_text(t, "<a href='x'>INJECT</a>"));
    int has_link_op = 0;
    for (uint32_t i = 0; i < t->stream_len; i++) {
        if (t->stream[i] == OP_LINK_START && i + 4 < t->stream_len && t->stream[i + 3] == 'x') {
            has_link_op = 1;
        }
    }
    assert(has_link_op == 0);
    tab_destroy(t);

    /* Encrypted AES-256-GCM + PBKDF2-SHA256 Safe Vault tests */
    char vpath[512];
#ifdef _WIN32
    char tmpd[260];
    assert(GetTempPathA(sizeof(tmpd), tmpd) > 0);
    snprintf(vpath, sizeof(vpath), "%s4x_test_vault_%lu.v1", tmpd, (unsigned long)GetCurrentProcessId());
#else
    snprintf(vpath, sizeof(vpath), "/tmp/4x_test_vault_%lu.v1", (unsigned long)getpid());
#endif
    remove(vpath);

    assert(vault_exists_at(vpath) == 0);
    assert(vault_create_at(vpath, "short") == 0); /* Enforce min 8 chars */
    assert(vault_create_at(vpath, "CorrectHorse!2026") == 1);
    assert(vault_exists_at(vpath) == 1);
    assert(vault_is_unlocked() == 1);

    char gen[32];
    vault_gen_password(gen, sizeof(gen));
    assert(strlen(gen) == 20);
    assert(vault_set_entry(-1, "github.com", "eperke", gen) == 1);
    assert(vault_save_at(vpath) == 1);
    vault_lock();
    assert(vault_is_unlocked() == 0);
    assert(vault_count() == 0);

    assert(vault_unlock_at(vpath, "WrongPassword123") == -2);
    assert(vault_is_unlocked() == 0);
    assert(vault_unlock_at(vpath, "CorrectHorse!2026") == 1);
    assert(vault_count() == 1);
    const VaultEntry *e = vault_get(0);
    assert(e != NULL && strcmp(e->site, "github.com") == 0 && strcmp(e->pass, gen) == 0);
    vault_lock();

    /* Tamper last byte on disk and verify AES-GCM tag rejects modification */
    FILE *fp = fopen(vpath, "r+b");
    assert(fp != NULL);
    assert(fseek(fp, -1, SEEK_END) == 0);
    long fsz = ftell(fp);
    assert(fsz > 10);
    uint8_t b = 0;
    assert(fread(&b, 1, 1, fp) == 1);
    b ^= 0x55;
    assert(fseek(fp, -1, SEEK_END) == 0);
    assert(fwrite(&b, 1, 1, fp) == 1);
    fclose(fp);
    assert(vault_unlock_at(vpath, "CorrectHorse!2026") != 1);

    remove(vpath);
    printf("[PASS] URL security, XSS escaping & AES-256-GCM Vault tests\n");
}

#if !defined(TEST_OFFLINE_ONLY) && defined(_WIN32)

static LRESULT CALLBACK msg_proc(HWND h, UINT m, WPARAM w, LPARAM l) {
    if (m == WM_APP_LOAD_COMPLETE) {
        g_done_flag = 1;
        return 0;
    }
    return DefWindowProcW(h, m, w, l);
}

static void run_load_and_wait(HWND hw, Tab *t, const char *url) {
    g_done_flag = 0;
    EnterCriticalSection(&g_tab_cs);
    t->load_gen++;
    uint32_t gen = t->load_gen;
    t->loading = 1;
    LeaveCriticalSection(&g_tab_cs);

    LoadRequest req;
    memset(&req, 0, sizeof(req));
    req.hwnd = hw;
    req.tab = t;
    req.gen = gen;
    lstrcpynA(req.url, url, sizeof(req.url));
    req.adblock_enabled = 1;
    req.push_history = 1;
    assert(net_start_load(&req) == 1);

    DWORD start = GetTickCount();
    MSG msg;
    while (!g_done_flag && (GetTickCount() - start) < 15000) {
        while (PeekMessageW(&msg, NULL, 0, 0, PM_REMOVE)) {
            TranslateMessage(&msg);
            DispatchMessageW(&msg);
        }
        Sleep(20);
    }
    assert(g_done_flag == 1);
}

static void test_live_network(void) {
    WNDCLASSW wc = {0};
    wc.lpfnWndProc = msg_proc;
    wc.hInstance = GetModuleHandleW(NULL);
    wc.lpszClassName = L"4xTestMsg";
    RegisterClassW(&wc);
    HWND hw = CreateWindowExW(0, wc.lpszClassName, L"", 0, 0, 0, 0, 0, HWND_MESSAGE, NULL, wc.hInstance, NULL);
    assert(hw != NULL);

    net_init();
    Tab *t = tab_create();
    g_active_test_tab = t;

    /* 1. Blocked ad domain */
    run_load_and_wait(hw, t, "https://doubleclick.net/");
    assert(strcmp(t->title, "Blocked by 4x AdBlock") == 0);
    assert(t->blocked_count == 1);
    assert(tab_mem_allocated(t) <= TAB_MAX_MEM_BYTES);
    printf("[PASS] Live AdBlock intercept (doubleclick.net) -> mem=%u bytes\n", (unsigned)tab_mem_allocated(t));

    /* 2. Real HTTPS website: example.com */
    run_load_and_wait(hw, t, "https://example.com/");
    assert(strstr(t->title, "Example Domain") != NULL);
    assert(stream_contains_text(t, "documentation examples"));
    assert(tab_mem_allocated(t) <= TAB_MAX_MEM_BYTES);
    printf("[PASS] Live HTTPS fetch (example.com) -> title='%s', mem=%u bytes\n",
           t->title, (unsigned)tab_mem_allocated(t));

    /* 3. Larger real HTTPS page: hu.wikipedia.org */
    run_load_and_wait(hw, t, "https://hu.wikipedia.org/wiki/Kezd%C5%91lap");
    printf("[PASS] Live HTTPS fetch (hu.wikipedia.org) -> title='%s', raw=%u bytes, stream=%u bytes, mem_alloc=%u bytes (limit=%u), blocked=%u\n",
           t->title, (unsigned)t->raw_bytes_read, (unsigned)t->stream_len,
           (unsigned)tab_mem_allocated(t), (unsigned)TAB_MAX_MEM_BYTES, (unsigned)t->blocked_count);
    assert(tab_mem_allocated(t) <= TAB_MAX_MEM_BYTES);
    assert(t->stream_len > 200);

    g_active_test_tab = NULL;
    tab_destroy(t);
    net_shutdown();
    DestroyWindow(hw);
}
#endif

int main(void) {
    x_lock_init(&g_tab_cs);
    test_adblock();
    test_tab_ram_cap();
    test_html_parser_and_urls();
    test_security_and_vault();
#if !defined(TEST_OFFLINE_ONLY) && defined(_WIN32)
    test_live_network();
#endif
    x_lock_destroy(&g_tab_cs);
    printf("ALL TESTS PASSED!\n");
    return 0;
}
