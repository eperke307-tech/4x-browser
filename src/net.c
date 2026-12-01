#include "browser.h"
#include <string.h>
#include <stdio.h>

static void shrink_stream_to_fit(Tab *t) {
    if (!t || !t->stream || t->stream_len == 0) return;
    if (t->stream_cap > t->stream_len + 2048U) {
        uint8_t *p = (uint8_t *)x_realloc(t->stream, t->stream_len);
        if (p) {
            t->stream = p;
            t->stream_cap = t->stream_len;
        }
    }
}

#ifdef _WIN32

#include <winhttp.h>

#ifndef WINHTTP_ACCESS_TYPE_AUTOMATIC_PROXY
#define WINHTTP_ACCESS_TYPE_AUTOMATIC_PROXY 4
#endif

#ifndef WINHTTP_OPTION_DECOMPRESSION
#define WINHTTP_OPTION_DECOMPRESSION 118
#endif
#ifndef WINHTTP_DECOMPRESSION_FLAG_ALL
#define WINHTTP_DECOMPRESSION_FLAG_ALL 0x00000003
#endif

static HINTERNET g_session = NULL;

void net_init(void) {
    g_session = WinHttpOpen(
        L"Mozilla/5.0 (Windows NT 10.0; Win64; x64) AppleWebKit/537.36 (KHTML, like Gecko) Chrome/131.0.0.0 Safari/537.36",
        WINHTTP_ACCESS_TYPE_AUTOMATIC_PROXY,
        WINHTTP_NO_PROXY_NAME,
        WINHTTP_NO_PROXY_BYPASS,
        0
    );
    if (!g_session) {
        g_session = WinHttpOpen(
            L"Mozilla/5.0 (Windows NT 10.0; Win64; x64) AppleWebKit/537.36 (KHTML, like Gecko) Chrome/131.0.0.0 Safari/537.36",
            WINHTTP_ACCESS_TYPE_DEFAULT_PROXY,
            WINHTTP_NO_PROXY_NAME,
            WINHTTP_NO_PROXY_BYPASS,
            0
        );
    }
    if (g_session) {
        DWORD decomp = WINHTTP_DECOMPRESSION_FLAG_ALL;
        WinHttpSetOption(g_session, WINHTTP_OPTION_DECOMPRESSION, &decomp, sizeof(decomp));
        DWORD tls = WINHTTP_FLAG_SECURE_PROTOCOL_TLS1_2 | WINHTTP_FLAG_SECURE_PROTOCOL_TLS1_3;
        if (!WinHttpSetOption(g_session, WINHTTP_OPTION_SECURE_PROTOCOLS, &tls, sizeof(tls))) {
            tls = WINHTTP_FLAG_SECURE_PROTOCOL_TLS1_2;
            WinHttpSetOption(g_session, WINHTTP_OPTION_SECURE_PROTOCOLS, &tls, sizeof(tls));
        }
        WinHttpSetTimeouts(g_session, 6000, 8000, 8000, 15000);
    }
}

void net_shutdown(void) {
    if (g_session) {
        WinHttpCloseHandle(g_session);
        g_session = NULL;
    }
}

static DWORD WINAPI load_worker(LPVOID param) {
    LoadRequest *req = (LoadRequest *)param;
    char cur_url[512];
    lstrcpynA(cur_url, req->url, sizeof(cur_url));

    int is_post = req->is_post;
    char post_data[512];
    lstrcpynA(post_data, req->post_data, sizeof(post_data));

    if (!g_session) {
        EnterCriticalSection(&g_tab_cs);
        if (app_tab_is_alive(req->tab, req->gen)) {
            html_render_error(req->tab, cur_url, "WinHTTP session failed to initialize.");
            req->tab->loading = 0;
        }
        LeaveCriticalSection(&g_tab_cs);
        PostMessageW(req->hwnd, WM_APP_LOAD_COMPLETE, (WPARAM)req->gen, (LPARAM)req->tab);
        HeapFree(GetProcessHeap(), 0, req);
        return 0;
    }

    int redirects = 0;
    int done = 0;
    int initial_local = -1;

    while (!done && redirects < 8) {
        if (!url_is_safe_scheme(cur_url) ||
            (_strnicmp(cur_url, "http://", 7) != 0 && _strnicmp(cur_url, "https://", 8) != 0)) {
            EnterCriticalSection(&g_tab_cs);
            if (app_tab_is_alive(req->tab, req->gen)) {
                html_render_error(req->tab, cur_url, "Blocked unsafe URL scheme.");
                req->tab->loading = 0;
            }
            LeaveCriticalSection(&g_tab_cs);
            done = 1;
            break;
        }

        if (req->adblock_enabled && !req->bypass_block_once && adblock_is_blocked_url(cur_url)) {
            EnterCriticalSection(&g_tab_cs);
            if (app_tab_is_alive(req->tab, req->gen)) {
                html_render_blocked(req->tab, cur_url, "Matched 4x AdBlock domain/URL rule");
                if (req->push_history) tab_history_push(req->tab, cur_url);
                req->tab->loading = 0;
            }
            LeaveCriticalSection(&g_tab_cs);
            done = 1;
            break;
        }

        if (req->adblock_enabled) {
            adblock_clean_url(cur_url);
        }

        WCHAR wurl[512];
        MultiByteToWideChar(CP_UTF8, 0, cur_url, -1, wurl, 512);

        URL_COMPONENTS uc;
        WCHAR host[256] = {0};
        WCHAR path[512] = {0};
        WCHAR user[64] = {0};
        WCHAR pass[64] = {0};
        memset(&uc, 0, sizeof(uc));
        uc.dwStructSize = sizeof(uc);
        uc.lpszHostName = host;
        uc.dwHostNameLength = 256;
        uc.lpszUrlPath = path;
        uc.dwUrlPathLength = 512;
        uc.lpszUserName = user;
        uc.dwUserNameLength = 64;
        uc.lpszPassword = pass;
        uc.dwPasswordLength = 64;

        if (!WinHttpCrackUrl(wurl, 0, 0, &uc) ||
            (uc.nScheme != INTERNET_SCHEME_HTTP && uc.nScheme != INTERNET_SCHEME_HTTPS) ||
            !host[0] || user[0] || pass[0]) {
            EnterCriticalSection(&g_tab_cs);
            if (app_tab_is_alive(req->tab, req->gen)) {
                html_render_error(req->tab, cur_url, "Invalid or unsafe URL syntax.");
                req->tab->loading = 0;
            }
            LeaveCriticalSection(&g_tab_cs);
            done = 1;
            break;
        }

        char host_u8[256] = {0};
        WideCharToMultiByte(CP_UTF8, 0, host, -1, host_u8, sizeof(host_u8), NULL, NULL);
        int is_local = url_is_local_host(host_u8);
        if (initial_local < 0) {
            initial_local = is_local;
        } else if (!initial_local && is_local) {
            EnterCriticalSection(&g_tab_cs);
            if (app_tab_is_alive(req->tab, req->gen)) {
                html_render_blocked(req->tab, cur_url, "Blocked external redirect to local network address");
                req->tab->loading = 0;
            }
            LeaveCriticalSection(&g_tab_cs);
            done = 1;
            break;
        }

        HINTERNET hConn = WinHttpConnect(g_session, host, uc.nPort, 0);
        if (!hConn) {
            EnterCriticalSection(&g_tab_cs);
            if (app_tab_is_alive(req->tab, req->gen)) {
                html_render_error(req->tab, cur_url, "Could not connect to host.");
                req->tab->loading = 0;
            }
            LeaveCriticalSection(&g_tab_cs);
            done = 1;
            break;
        }

        DWORD flags = (uc.nScheme == INTERNET_SCHEME_HTTPS) ? WINHTTP_FLAG_SECURE : 0;
        const WCHAR *verb = is_post ? L"POST" : L"GET";
        HINTERNET hReq = WinHttpOpenRequest(
            hConn, verb, path[0] ? path : L"/",
            NULL, WINHTTP_NO_REFERER, WINHTTP_DEFAULT_ACCEPT_TYPES, flags
        );

        if (!hReq) {
            WinHttpCloseHandle(hConn);
            EnterCriticalSection(&g_tab_cs);
            if (app_tab_is_alive(req->tab, req->gen)) {
                html_render_error(req->tab, cur_url, "Failed to open HTTP request.");
                req->tab->loading = 0;
            }
            LeaveCriticalSection(&g_tab_cs);
            done = 1;
            break;
        }

        /* Disable automatic redirects, cross-site cookies, and NTLM/Negotiate auth challenges */
        DWORD dis_policy = WINHTTP_DISABLE_REDIRECTS | WINHTTP_DISABLE_COOKIES | WINHTTP_DISABLE_AUTHENTICATION;
        WinHttpSetOption(hReq, WINHTTP_OPTION_DISABLE_FEATURE, &dis_policy, sizeof(dis_policy));

        const WCHAR *hdrs = is_post
            ? L"Accept: text/html,application/xhtml+xml,text/plain;q=0.9,*/*;q=0.5\r\nDNT: 1\r\nSec-GPC: 1\r\nContent-Type: application/x-www-form-urlencoded\r\n"
            : L"Accept: text/html,application/xhtml+xml,text/plain;q=0.9,*/*;q=0.5\r\nDNT: 1\r\nSec-GPC: 1\r\n";

        BOOL sent = WinHttpSendRequest(
            hReq, hdrs, (DWORD)-1L,
            is_post ? (LPVOID)post_data : WINHTTP_NO_REQUEST_DATA,
            is_post ? (DWORD)strlen(post_data) : 0,
            is_post ? (DWORD)strlen(post_data) : 0,
            0
        );

        if (!sent || !WinHttpReceiveResponse(hReq, NULL)) {
            DWORD err = GetLastError();
            char msg[128];
            snprintf(msg, sizeof(msg), "HTTP request failed (Windows error %lu).", (unsigned long)err);
            WinHttpCloseHandle(hReq);
            WinHttpCloseHandle(hConn);
            EnterCriticalSection(&g_tab_cs);
            if (app_tab_is_alive(req->tab, req->gen)) {
                html_render_error(req->tab, cur_url, msg);
                req->tab->loading = 0;
            }
            LeaveCriticalSection(&g_tab_cs);
            done = 1;
            break;
        }

        DWORD status_code = 0;
        DWORD sc_len = sizeof(status_code);
        WinHttpQueryHeaders(
            hReq, WINHTTP_QUERY_STATUS_CODE | WINHTTP_QUERY_FLAG_NUMBER,
            WINHTTP_HEADER_NAME_BY_INDEX, &status_code, &sc_len, WINHTTP_NO_HEADER_INDEX
        );

        if (status_code == 301 || status_code == 302 || status_code == 303 ||
            status_code == 307 || status_code == 308) {
            WCHAR wloc[512] = {0};
            DWORD wloc_sz = sizeof(wloc);
            if (WinHttpQueryHeaders(hReq, WINHTTP_QUERY_LOCATION,
                    WINHTTP_HEADER_NAME_BY_INDEX, wloc, &wloc_sz, WINHTTP_NO_HEADER_INDEX)) {
                char loc[512] = {0};
                char next_url[512] = {0};
                WideCharToMultiByte(CP_UTF8, 0, wloc, -1, loc, sizeof(loc), NULL, NULL);
                url_resolve(cur_url, loc, next_url, sizeof(next_url));
                WinHttpCloseHandle(hReq);
                WinHttpCloseHandle(hConn);
                if (next_url[0] && (_strnicmp(next_url, "http://", 7) == 0 || _strnicmp(next_url, "https://", 8) == 0)) {
                    if (status_code == 301 || status_code == 302 || status_code == 303 ||
                        (_strnicmp(cur_url, "https://", 8) == 0 && _strnicmp(next_url, "http://", 7) == 0)) {
                        is_post = 0;
                        post_data[0] = '\0';
                    }
                    lstrcpynA(cur_url, next_url, sizeof(cur_url));
                    redirects++;
                    continue;
                }
                EnterCriticalSection(&g_tab_cs);
                if (app_tab_is_alive(req->tab, req->gen)) {
                    html_render_error(req->tab, next_url[0] ? next_url : cur_url, "Blocked unsafe redirect target.");
                    req->tab->loading = 0;
                }
                LeaveCriticalSection(&g_tab_cs);
                done = 1;
                break;
            }
        }

        WCHAR wct[128] = {0};
        DWORD wct_sz = sizeof(wct);
        char ct[128] = {0};
        if (WinHttpQueryHeaders(hReq, WINHTTP_QUERY_CONTENT_TYPE,
                WINHTTP_HEADER_NAME_BY_INDEX, wct, &wct_sz, WINHTTP_NO_HEADER_INDEX)) {
            WideCharToMultiByte(CP_UTF8, 0, wct, -1, ct, sizeof(ct), NULL, NULL);
            for (int k = 0; ct[k]; k++) {
                if (ct[k] >= 'A' && ct[k] <= 'Z') ct[k] += 32;
            }
        }

        int is_utf8 = 1;
        if (strstr(ct, "iso-8859-1") || strstr(ct, "windows-1252") || strstr(ct, "latin1")) {
            is_utf8 = 0;
        }

        int is_plain = (strstr(ct, "text/plain") != NULL || strstr(ct, "application/json") != NULL);
        int is_binary = (ct[0] && !strstr(ct, "text/") && !strstr(ct, "html") &&
                         !strstr(ct, "xml") && !strstr(ct, "json"));

        if (is_binary) {
            char msg[256];
            snprintf(msg, sizeof(msg),
                "Unsupported non-text content (%s). Skipped to preserve the 0.5 MB tab RAM limit.",
                ct);
            WinHttpCloseHandle(hReq);
            WinHttpCloseHandle(hConn);
            EnterCriticalSection(&g_tab_cs);
            if (app_tab_is_alive(req->tab, req->gen)) {
                lstrcpynA(req->tab->url, cur_url, sizeof(req->tab->url));
                html_render_error(req->tab, cur_url, msg);
                req->tab->loading = 0;
            }
            LeaveCriticalSection(&g_tab_cs);
            done = 1;
            break;
        }

        /* Stream body into parser in 8 KB stack chunks */
        HtmlParser hp;
        EnterCriticalSection(&g_tab_cs);
        int alive = app_tab_is_alive(req->tab, req->gen);
        if (alive) {
            tab_reset_document(req->tab);
            lstrcpynA(req->tab->url, cur_url, sizeof(req->tab->url));
            html_parse_begin(&hp, req->tab, cur_url, req->adblock_enabled, is_utf8);
            if (is_plain) {
                tab_stream_set_style(req->tab, STY_CODE);
            }
        }
        LeaveCriticalSection(&g_tab_cs);

        if (!alive) {
            WinHttpCloseHandle(hReq);
            WinHttpCloseHandle(hConn);
            done = 1;
            break;
        }

        char buf[8192];
        DWORD bytes_read = 0;
        int aborted = 0;
        int binary_aborted = 0;
        int first_chunk = 1;

        while (WinHttpReadData(hReq, buf, sizeof(buf), &bytes_read) && bytes_read > 0) {
            if (first_chunk) {
                first_chunk = 0;
                if (!ct[0] && memchr(buf, '\0', bytes_read) != NULL) {
                    EnterCriticalSection(&g_tab_cs);
                    if (app_tab_is_alive(req->tab, req->gen)) {
                        html_render_error(req->tab, cur_url, "Binary content skipped to preserve safety and the 0.5 MB tab RAM limit.");
                        req->tab->loading = 0;
                    }
                    LeaveCriticalSection(&g_tab_cs);
                    binary_aborted = 1;
                    break;
                }
            }
            EnterCriticalSection(&g_tab_cs);
            if (!app_tab_is_alive(req->tab, req->gen)) {
                aborted = 1;
            } else {
                if (is_plain) {
                    req->tab->raw_bytes_read += bytes_read;
                    for (DWORD bi = 0; bi < bytes_read; bi++) {
                        if (buf[bi] != '\r') {
                            if (!tab_stream_putc(req->tab, (uint8_t)buf[bi])) break;
                        }
                    }
                } else {
                    html_parse_feed(&hp, buf, bytes_read);
                }
                if (req->tab->truncated) {
                    aborted = 1;
                }
            }
            LeaveCriticalSection(&g_tab_cs);

            if (aborted) break;
        }

        WinHttpCloseHandle(hReq);
        WinHttpCloseHandle(hConn);

        if (!binary_aborted) {
            EnterCriticalSection(&g_tab_cs);
            if (app_tab_is_alive(req->tab, req->gen)) {
                if (!is_plain) {
                    html_parse_end(&hp);
                } else if (!req->tab->title[0]) {
                    lstrcpynA(req->tab->title, cur_url, sizeof(req->tab->title));
                }
                shrink_stream_to_fit(req->tab);
                if (req->push_history) {
                    tab_history_push(req->tab, req->tab->url);
                }
                req->tab->loading = 0;
            }
            LeaveCriticalSection(&g_tab_cs);
        }
        done = 1;
    }

    if (!done) {
        EnterCriticalSection(&g_tab_cs);
        if (app_tab_is_alive(req->tab, req->gen)) {
            html_render_error(req->tab, cur_url, "Too many HTTP redirects.");
            req->tab->loading = 0;
        }
        LeaveCriticalSection(&g_tab_cs);
    }

    app_on_load_complete(req->hwnd, req->gen, req->tab);
    HeapFree(GetProcessHeap(), 0, req);
    return 0;
}

int net_start_load(const LoadRequest *req_in) {
    if (!req_in) return 0;
    LoadRequest *req = (LoadRequest *)HeapAlloc(GetProcessHeap(), 0, sizeof(LoadRequest));
    if (!req) return 0;
    *req = *req_in;

    HANDLE th = CreateThread(NULL, 64 * 1024, load_worker, req, 0, NULL);
    if (!th) {
        HeapFree(GetProcessHeap(), 0, req);
        return 0;
    }
    CloseHandle(th);
    return 1;
}

#else /* POSIX (Linux / macOS) via libcurl + pthread */

#include <curl/curl.h>
#include <pthread.h>
#include <stdlib.h>

void net_init(void) {
    curl_global_init(CURL_GLOBAL_DEFAULT);
}

void net_shutdown(void) {
    curl_global_cleanup();
}

typedef struct {
    LoadRequest *req;
    HtmlParser   hp;
    char         cur_url[512];
    int          hp_inited;
    int          aborted;
    int          is_html;
    char         redirect_loc[512];
    int          status_code;
} CurlFetchCtx;

static size_t curl_header_cb(char *buffer, size_t size, size_t nitems, void *userdata) {
    size_t total = size * nitems;
    CurlFetchCtx *ctx = (CurlFetchCtx *)userdata;
    if (!ctx || total == 0) return total;

    if (total > 9 && x_strnicmp(buffer, "Location:", 9) == 0) {
        const char *p = buffer + 9;
        size_t rem = total - 9;
        while (rem > 0 && (*p == ' ' || *p == '\t')) { p++; rem--; }
        while (rem > 0 && (p[rem - 1] == '\r' || p[rem - 1] == '\n' || p[rem - 1] == ' ')) rem--;
        if (rem > 0) {
            if (rem >= sizeof(ctx->redirect_loc)) rem = sizeof(ctx->redirect_loc) - 1;
            memcpy(ctx->redirect_loc, p, rem);
            ctx->redirect_loc[rem] = '\0';
        }
    } else if (total > 13 && x_strnicmp(buffer, "Content-Type:", 13) == 0) {
        /* Check if text/html or xhtml */
        char tmp[128];
        size_t n = total - 13;
        if (n >= sizeof(tmp)) n = sizeof(tmp) - 1;
        memcpy(tmp, buffer + 13, n);
        tmp[n] = '\0';
        for (size_t i = 0; tmp[i]; i++) {
            if (tmp[i] >= 'A' && tmp[i] <= 'Z') tmp[i] += 'a' - 'A';
        }
        ctx->is_html = (strstr(tmp, "text/html") != NULL || strstr(tmp, "application/xhtml") != NULL);
    }
    return total;
}

static size_t curl_write_cb(char *ptr, size_t size, size_t nmemb, void *userdata) {
    size_t n = size * nmemb;
    CurlFetchCtx *ctx = (CurlFetchCtx *)userdata;
    if (!ctx || n == 0) return n;
    if (ctx->status_code >= 300 && ctx->status_code < 400) return n;

    x_lock(&g_tab_cs);
    if (!app_tab_is_alive(ctx->req->tab, ctx->req->gen)) {
        x_unlock(&g_tab_cs);
        ctx->aborted = 1;
        return 0;
    }
    if (ctx->is_html) {
        if (!ctx->hp_inited) {
            html_parse_begin(&ctx->hp, ctx->req->tab);
            ctx->hp_inited = 1;
        }
        html_parse_chunk(&ctx->hp, (const uint8_t *)ptr, n);
    } else {
        /* Plain text / non-HTML fallback: render lines cleanly */
        char line[140];
        size_t li = 0;
        for (size_t i = 0; i < n; i++) {
            char c = ptr[i];
            if (c == '\n' || li >= sizeof(line) - 1) {
                line[li] = '\0';
                tab_push_line(ctx->req->tab, line, 0, -1, 0, 0);
                li = 0;
            } else if (c != '\r') {
                line[li++] = c;
            }
        }
        if (li > 0) {
            line[li] = '\0';
            tab_push_line(ctx->req->tab, line, 0, -1, 0, 0);
        }
    }
    if (tab_mem_allocated(ctx->req->tab) >= TAB_MEM_CAP - 4096U) {
        ctx->aborted = 1;
        x_unlock(&g_tab_cs);
        return 0;
    }
    x_unlock(&g_tab_cs);
    return n;
}

static void *load_worker(void *param) {
    LoadRequest *req = (LoadRequest *)param;
    char cur_url[512];
    x_strcpy(cur_url, req->url, sizeof(cur_url));

    int is_post = req->is_post;
    char post_data[512];
    x_strcpy(post_data, req->post_data, sizeof(post_data));

    int done = 0;
    for (int hop = 0; hop < 6 && !done; hop++) {
        if (!url_is_safe_scheme(cur_url)) {
            x_lock(&g_tab_cs);
            if (app_tab_is_alive(req->tab, req->gen)) {
                html_render_error(req->tab, cur_url, "Blocked unsafe URL scheme.");
                req->tab->loading = 0;
            }
            x_unlock(&g_tab_cs);
            done = 1;
            break;
        }
        if (url_is_local_host(cur_url)) {
            x_lock(&g_tab_cs);
            if (app_tab_is_alive(req->tab, req->gen)) {
                html_render_blocked(req->tab, cur_url, "Blocked local/private network access (SSRF protection).");
                req->tab->loading = 0;
            }
            x_unlock(&g_tab_cs);
            done = 1;
            break;
        }
        if (g_adblock_enabled && adblock_is_blocked_url(cur_url)) {
            x_lock(&g_tab_cs);
            if (app_tab_is_alive(req->tab, req->gen)) {
                html_render_blocked(req->tab, cur_url, "Blocked by 4x Shield (Ad/Tracker Filter).");
                req->tab->loading = 0;
            }
            x_unlock(&g_tab_cs);
            done = 1;
            break;
        }
        if (g_adblock_enabled) {
            adblock_clean_url(cur_url);
        }

        CURL *curl = curl_easy_init();
        if (!curl) {
            x_lock(&g_tab_cs);
            if (app_tab_is_alive(req->tab, req->gen)) {
                html_render_error(req->tab, cur_url, "libcurl initialization failed.");
                req->tab->loading = 0;
            }
            x_unlock(&g_tab_cs);
            done = 1;
            break;
        }

        CurlFetchCtx ctx;
        memset(&ctx, 0, sizeof(ctx));
        ctx.req = req;
        x_strcpy(ctx.cur_url, cur_url, sizeof(ctx.cur_url));
        ctx.is_html = 1;

        x_lock(&g_tab_cs);
        if (!app_tab_is_alive(req->tab, req->gen)) {
            x_unlock(&g_tab_cs);
            curl_easy_cleanup(curl);
            done = 1;
            break;
        }
        tab_reset_document(req->tab);
        x_strcpy(req->tab->url, cur_url, sizeof(req->tab->url));
        x_unlock(&g_tab_cs);

        struct curl_slist *hdrs = NULL;
        hdrs = curl_slist_append(hdrs, "DNT: 1");
        hdrs = curl_slist_append(hdrs, "Sec-GPC: 1");
        if (is_post) {
            hdrs = curl_slist_append(hdrs, "Content-Type: application/x-www-form-urlencoded");
        }

        curl_easy_setopt(curl, CURLOPT_URL, cur_url);
        curl_easy_setopt(curl, CURLOPT_HTTPHEADER, hdrs);
        curl_easy_setopt(curl, CURLOPT_USERAGENT,
            "Mozilla/5.0 (X11; Linux x86_64) AppleWebKit/537.36 (KHTML, like Gecko) Chrome/131.0.0.0 Safari/537.36");
        curl_easy_setopt(curl, CURLOPT_FOLLOWLOCATION, 0L);
        curl_easy_setopt(curl, CURLOPT_SSL_VERIFYPEER, 1L);
        curl_easy_setopt(curl, CURLOPT_SSL_VERIFYHOST, 2L);
        curl_easy_setopt(curl, CURLOPT_SSLVERSION, CURL_SSLVERSION_TLSv1_2);
#ifdef CURLOPT_PROTOCOLS_STR
        curl_easy_setopt(curl, CURLOPT_PROTOCOLS_STR, "http,https");
#else
        curl_easy_setopt(curl, CURLOPT_PROTOCOLS, CURLPROTO_HTTP | CURLPROTO_HTTPS);
#endif
        curl_easy_setopt(curl, CURLOPT_ACCEPT_ENCODING, "");
        curl_easy_setopt(curl, CURLOPT_CONNECTTIMEOUT, 8L);
        curl_easy_setopt(curl, CURLOPT_TIMEOUT, 20L);
        curl_easy_setopt(curl, CURLOPT_NOSIGNAL, 1L);
        curl_easy_setopt(curl, CURLOPT_HEADERFUNCTION, curl_header_cb);
        curl_easy_setopt(curl, CURLOPT_HEADERDATA, &ctx);
        curl_easy_setopt(curl, CURLOPT_WRITEFUNCTION, curl_write_cb);
        curl_easy_setopt(curl, CURLOPT_WRITEDATA, &ctx);

        if (is_post) {
            curl_easy_setopt(curl, CURLOPT_POST, 1L);
            curl_easy_setopt(curl, CURLOPT_POSTFIELDS, post_data);
        }

        CURLcode res = curl_easy_perform(curl);
        long http_code = 0;
        curl_easy_getinfo(curl, CURLINFO_RESPONSE_CODE, &http_code);
        ctx.status_code = (int)http_code;

        curl_slist_free_all(hdrs);
        curl_easy_cleanup(curl);

        if (res != CURLE_OK && !ctx.aborted) {
            x_lock(&g_tab_cs);
            if (app_tab_is_alive(req->tab, req->gen)) {
                char msg[256];
                snprintf(msg, sizeof(msg), "Network error: %s", curl_easy_strerror(res));
                html_render_error(req->tab, cur_url, msg);
                req->tab->loading = 0;
            }
            x_unlock(&g_tab_cs);
            done = 1;
            break;
        }

        if (http_code >= 300 && http_code < 400 && ctx.redirect_loc[0]) {
            char next_url[512];
            url_resolve(cur_url, ctx.redirect_loc, next_url, sizeof(next_url));
            x_strcpy(cur_url, next_url, sizeof(cur_url));
            if (http_code == 302 || http_code == 303) {
                is_post = 0;
                post_data[0] = '\0';
            }
            continue;
        }

        x_lock(&g_tab_cs);
        if (app_tab_is_alive(req->tab, req->gen)) {
            if (ctx.hp_inited) {
                html_parse_end(&ctx.hp);
            } else if (!req->tab->title[0]) {
                x_strcpy(req->tab->title, cur_url, sizeof(req->tab->title));
            }
            shrink_stream_to_fit(req->tab);
            if (req->push_history) {
                tab_history_push(req->tab, req->tab->url);
            }
            req->tab->loading = 0;
        }
        x_unlock(&g_tab_cs);
        done = 1;
    }

    if (!done) {
        x_lock(&g_tab_cs);
        if (app_tab_is_alive(req->tab, req->gen)) {
            html_render_error(req->tab, cur_url, "Too many HTTP redirects.");
            req->tab->loading = 0;
        }
        x_unlock(&g_tab_cs);
    }

    app_on_load_complete(req->hwnd, req->gen, req->tab);
    x_free(req);
    return NULL;
}

int net_start_load(const LoadRequest *req_in) {
    if (!req_in) return 0;
    LoadRequest *req = (LoadRequest *)x_alloc(sizeof(LoadRequest));
    if (!req) return 0;
    *req = *req_in;

    pthread_t th;
    pthread_attr_t attr;
    pthread_attr_init(&attr);
    pthread_attr_setdetachstate(&attr, PTHREAD_CREATE_DETACHED);
    int rc = pthread_create(&th, &attr, load_worker, req);
    pthread_attr_destroy(&attr);
    if (rc != 0) {
        x_free(req);
        return 0;
    }
    return 1;
}

#endif /* _WIN32 */
