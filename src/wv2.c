#define COBJMACROS
#define CINTERFACE
#define WIN32_LEAN_AND_MEAN
#include "browser.h"
#include "home_html.h"
#include "shield_js.h"
#include <bcrypt.h>
#include <objbase.h>
#include <stdio.h>
#include <string.h>

#pragma GCC diagnostic push
#pragma GCC diagnostic ignored "-Wattributes"
#include <WebView2.h>
#pragma GCC diagnostic pop

typedef HRESULT (STDAPICALLTYPE *PFN_CreateWV2Internal)(
    BOOL check,
    int runtimeType,
    PCWSTR userDataFolder,
    IUnknown *envOpts,
    ICoreWebView2CreateCoreWebView2EnvironmentCompletedHandler *handler
);

typedef struct {
    void *lpVtbl;
    const IID *iid;
    ULONG ref;
    Wv2Tab *owner;
} Wv2SubHandler;

struct Wv2Tab {
    LONG ref_count;
    Tab *tab;
    HWND parent;
    RECT bounds;
    int visible;
    int destroyed;
    int in_home;
    int in_blocked;
    int allow_internal_nav;
    char pending_url[512];

    ICoreWebView2Controller *ctrl;
    ICoreWebView2           *view;

    Wv2SubHandler h_ctrl_done;
    Wv2SubHandler h_nav_start;
    Wv2SubHandler h_src_chg;
    Wv2SubHandler h_title_chg;
    Wv2SubHandler h_nav_done;
    Wv2SubHandler h_hist_chg;
    Wv2SubHandler h_new_win;
    Wv2SubHandler h_res_req;
    Wv2SubHandler h_web_msg;
    Wv2SubHandler h_fullscr;
    Wv2SubHandler h_perm_req;

    EventRegistrationToken tok_nav_start;
    EventRegistrationToken tok_src_chg;
    EventRegistrationToken tok_title_chg;
    EventRegistrationToken tok_nav_done;
    EventRegistrationToken tok_hist_chg;
    EventRegistrationToken tok_new_win;
    EventRegistrationToken tok_res_req;
    EventRegistrationToken tok_web_msg;
    EventRegistrationToken tok_fullscr;
    EventRegistrationToken tok_perm_req;
};

static HMODULE                   g_wv2_mod = NULL;
static ICoreWebView2Environment *g_wv2_env = NULL;
static HWND                      g_wv2_hwnd = NULL;
static int                       g_wv2_state = 0; /* 0=initing, 1=ready, -1=unavailable */
static WCHAR                     g_session_dir[MAX_PATH] = {0};
static uint32_t                  g_fp_seed = 0x4E581793U;

typedef struct {
    ICoreWebView2CreateCoreWebView2EnvironmentCompletedHandlerVtbl *lpVtbl;
    ULONG ref;
} EnvHandler;

static ULONG STDMETHODCALLTYPE sub_add(void *This);
static ULONG STDMETHODCALLTYPE sub_rel(void *This);

static HRESULT STDMETHODCALLTYPE sub_qi(void *This, REFIID riid, void **ppv) {
    Wv2SubHandler *h = (Wv2SubHandler *)This;
    if (IsEqualIID(riid, &IID_IUnknown) || (h->iid && IsEqualIID(riid, h->iid))) {
        *ppv = This;
        sub_add(This);
        return S_OK;
    }
    *ppv = NULL;
    return E_NOINTERFACE;
}
static ULONG STDMETHODCALLTYPE sub_add(void *This) {
    Wv2SubHandler *h = (Wv2SubHandler *)This;
    if (h->owner) return (ULONG)InterlockedIncrement(&h->owner->ref_count);
    return ++h->ref;
}
static ULONG STDMETHODCALLTYPE sub_rel(void *This) {
    Wv2SubHandler *h = (Wv2SubHandler *)This;
    if (h->owner) {
        LONG r = InterlockedDecrement(&h->owner->ref_count);
        if (r == 0) {
            HeapFree(GetProcessHeap(), 0, h->owner);
        }
        return (ULONG)r;
    }
    if (h->ref > 0) h->ref--;
    return h->ref;
}

/* Arch-inspired 4X Home Page for Full Web Mode */
static void build_home_html_w(WCHAR *out, size_t out_chars) {
    char u8[6144];
    build_home_html_u8(u8, sizeof(u8), g_dark_mode, adblock_rule_count(), g_adblock_enabled, "Ctrl");
    MultiByteToWideChar(CP_UTF8, 0, u8, -1, out, (int)out_chars);
}

static void show_wv2_blocked_page(Wv2Tab *wt, const char *u8_url, const WCHAR *title_w, const WCHAR *detail_w) {
    wt->in_home = 0;
    wt->in_blocked = 1;
    wt->allow_internal_nav = 1;
    wt->tab->blocked_count++;
    wt->tab->loading = 0;
    lstrcpynA(wt->tab->url, u8_url, sizeof(wt->tab->url));
    lstrcpynA(wt->tab->title, "Blocked by 4x Security", sizeof(wt->tab->title));
    WCHAR msg[1024];
    _snwprintf(msg, 1024,
        L"<html><body style='background:#0d1117;color:#e6edf3;font-family:Segoe UI,sans-serif;padding:48px;text-align:center'>"
        L"<h2>%s</h2><p style='color:#8b949e'>%s</p>"
        L"<a href='about:blank' onclick='history.back();return false;' style='color:#58a6ff'>Go Back</a></body></html>",
        title_w, detail_w);
    msg[1023] = 0;
    wt->view->lpVtbl->NavigateToString(wt->view, msg);
    app_on_wv2_tab_updated(wt->tab, 1);
}

/* Event Handler Invoke Implementations */
static HRESULT STDMETHODCALLTYPE on_nav_start(
    ICoreWebView2NavigationStartingEventHandler *This,
    ICoreWebView2 *sender,
    ICoreWebView2NavigationStartingEventArgs *args)
{
    (void)sender;
    Wv2SubHandler *h = (Wv2SubHandler *)This;
    Wv2Tab *wt = h->owner;
    if (!wt || wt->destroyed || !wt->tab) return S_OK;

    LPWSTR wuri = NULL;
    if (SUCCEEDED(args->lpVtbl->get_Uri(args, &wuri)) && wuri) {
        char u8[512];
        WideCharToMultiByte(CP_UTF8, 0, wuri, -1, u8, sizeof(u8), NULL, NULL);
        CoTaskMemFree(wuri);

        if (wt->allow_internal_nav &&
            (_strnicmp(u8, "about:blank", 11) == 0 || _strnicmp(u8, "data:text/html", 14) == 0)) {
            wt->allow_internal_nav = 0;
            if (wt->in_home) {
                lstrcpynA(wt->tab->url, HOME_URL, sizeof(wt->tab->url));
            }
            if (wt->in_blocked) {
                return S_OK;
            }
        } else {
            wt->allow_internal_nav = 0;
            wt->in_home = 0;
            wt->in_blocked = 0;
            if (_strnicmp(u8, "http://", 7) != 0 && _strnicmp(u8, "https://", 8) != 0) {
                args->lpVtbl->put_Cancel(args, TRUE);
                show_wv2_blocked_page(wt, u8, L"Blocked Unsafe URL Scheme",
                    L"4x Browser blocks non-HTTP(S) navigation targets (file, javascript, data, or external handlers).");
                return S_OK;
            }
            if (g_adblock_enabled && adblock_is_blocked_url(u8)) {
                args->lpVtbl->put_Cancel(args, TRUE);
                show_wv2_blocked_page(wt, u8, L"Blocked by 4x AdBlock",
                    L"Prevented navigation to ad/tracker domain.");
                return S_OK;
            }
            if (g_adblock_enabled) {
                BOOL is_redir = FALSE;
                args->lpVtbl->get_IsRedirected(args, &is_redir);
                if (!is_redir && adblock_clean_url(u8) > 0) {
                    args->lpVtbl->put_Cancel(args, TRUE);
                    wt->tab->blocked_count++;
                    wv2_navigate(wt->tab, u8);
                    return S_OK;
                }
            }
            lstrcpynA(wt->tab->url, u8, sizeof(wt->tab->url));
        }
    }

    wt->tab->loading = 1;
    wt->tab->blocked_count = 0;
    wt->tab->status[0] = '\0';
    app_on_wv2_tab_updated(wt->tab, 1);
    return S_OK;
}

static HRESULT STDMETHODCALLTYPE on_src_changed(
    ICoreWebView2SourceChangedEventHandler *This,
    ICoreWebView2 *sender,
    ICoreWebView2SourceChangedEventArgs *args)
{
    (void)args;
    Wv2SubHandler *h = (Wv2SubHandler *)This;
    Wv2Tab *wt = h->owner;
    if (!wt || wt->destroyed || !wt->tab) return S_OK;

    LPWSTR wuri = NULL;
    if (SUCCEEDED(sender->lpVtbl->get_Source(sender, &wuri)) && wuri) {
        char u8[512];
        WideCharToMultiByte(CP_UTF8, 0, wuri, -1, u8, sizeof(u8), NULL, NULL);
        CoTaskMemFree(wuri);
        if (_strnicmp(u8, "about:blank", 11) == 0 || _strnicmp(u8, "data:text/html", 14) == 0) {
            if (wt->in_home) {
                lstrcpynA(wt->tab->url, HOME_URL, sizeof(wt->tab->url));
            }
        } else {
            wt->in_home = 0;
            wt->in_blocked = 0;
            lstrcpynA(wt->tab->url, u8, sizeof(wt->tab->url));
        }
        app_on_wv2_tab_updated(wt->tab, 1);
    }
    return S_OK;
}

static HRESULT STDMETHODCALLTYPE on_title_changed(
    ICoreWebView2DocumentTitleChangedEventHandler *This,
    ICoreWebView2 *sender,
    IUnknown *args)
{
    (void)args;
    Wv2SubHandler *h = (Wv2SubHandler *)This;
    Wv2Tab *wt = h->owner;
    if (!wt || wt->destroyed || !wt->tab) return S_OK;

    LPWSTR wt_str = NULL;
    if (SUCCEEDED(sender->lpVtbl->get_DocumentTitle(sender, &wt_str)) && wt_str) {
        WideCharToMultiByte(CP_UTF8, 0, wt_str, -1, wt->tab->title, sizeof(wt->tab->title), NULL, NULL);
        CoTaskMemFree(wt_str);
        app_on_wv2_tab_updated(wt->tab, 0);
    }
    return S_OK;
}

static HRESULT STDMETHODCALLTYPE on_nav_done(
    ICoreWebView2NavigationCompletedEventHandler *This,
    ICoreWebView2 *sender,
    ICoreWebView2NavigationCompletedEventArgs *args)
{
    (void)args;
    Wv2SubHandler *h = (Wv2SubHandler *)This;
    Wv2Tab *wt = h->owner;
    if (!wt || wt->destroyed || !wt->tab) return S_OK;

    wt->tab->loading = 0;
    BOOL back = FALSE, fwd = FALSE;
    sender->lpVtbl->get_CanGoBack(sender, &back);
    sender->lpVtbl->get_CanGoForward(sender, &fwd);
    wt->tab->wv_can_back = (uint8_t)(back ? 1 : 0);
    wt->tab->wv_can_fwd = (uint8_t)(fwd ? 1 : 0);

    sender->lpVtbl->ExecuteScript(
        sender,
        g_adblock_enabled ? L"if(window.__4xSetAdb)window.__4xSetAdb(true);" : L"if(window.__4xSetAdb)window.__4xSetAdb(false);",
        NULL
    );

    app_on_wv2_tab_updated(wt->tab, 0);
    return S_OK;
}

static HRESULT STDMETHODCALLTYPE on_history_changed(
    ICoreWebView2HistoryChangedEventHandler *This,
    ICoreWebView2 *sender,
    IUnknown *args)
{
    (void)args;
    Wv2SubHandler *h = (Wv2SubHandler *)This;
    Wv2Tab *wt = h->owner;
    if (!wt || wt->destroyed || !wt->tab) return S_OK;

    BOOL back = FALSE, fwd = FALSE;
    sender->lpVtbl->get_CanGoBack(sender, &back);
    sender->lpVtbl->get_CanGoForward(sender, &fwd);
    wt->tab->wv_can_back = (uint8_t)(back ? 1 : 0);
    wt->tab->wv_can_fwd = (uint8_t)(fwd ? 1 : 0);
    app_on_wv2_tab_updated(wt->tab, 0);
    return S_OK;
}

static HRESULT STDMETHODCALLTYPE on_new_window(
    ICoreWebView2NewWindowRequestedEventHandler *This,
    ICoreWebView2 *sender,
    ICoreWebView2NewWindowRequestedEventArgs *args)
{
    (void)sender;
    Wv2SubHandler *h = (Wv2SubHandler *)This;
    Wv2Tab *wt = h->owner;
    if (!wt || wt->destroyed || !wt->tab) return S_OK;

    LPWSTR wuri = NULL;
    if (SUCCEEDED(args->lpVtbl->get_Uri(args, &wuri)) && wuri) {
        char u8[512];
        WideCharToMultiByte(CP_UTF8, 0, wuri, -1, u8, sizeof(u8), NULL, NULL);
        CoTaskMemFree(wuri);
        args->lpVtbl->put_Handled(args, TRUE);
        if ((_strnicmp(u8, "http://", 7) != 0 && _strnicmp(u8, "https://", 8) != 0) ||
            (g_adblock_enabled && adblock_is_blocked_url(u8))) {
            wt->tab->blocked_count++;
            app_on_wv2_tab_updated(wt->tab, 0);
        } else if (u8[0]) {
            app_on_wv2_new_tab(u8);
        }
    }
    return S_OK;
}

static void extract_host_ci(const char *url, char *out, size_t out_sz) {
    out[0] = '\0';
    const char *p = strstr(url, "://");
    p = p ? (p + 3) : url;
    const char *at = strchr(p, '@');
    const char *sl = strchr(p, '/');
    if (at && (!sl || at < sl)) p = at + 1;
    size_t i = 0;
    while (p[i] && p[i] != '/' && p[i] != ':' && p[i] != '?' && p[i] != '#' && i < out_sz - 1) {
        char c = p[i];
        out[i] = (c >= 'A' && c <= 'Z') ? (char)(c + 32) : c;
        i++;
    }
    out[i] = '\0';
}

static HRESULT STDMETHODCALLTYPE on_web_resource_req(
    ICoreWebView2WebResourceRequestedEventHandler *This,
    ICoreWebView2 *sender,
    ICoreWebView2WebResourceRequestedEventArgs *args)
{
    (void)sender;
    Wv2SubHandler *h = (Wv2SubHandler *)This;
    Wv2Tab *wt = h->owner;
    if (!wt || wt->destroyed || !wt->tab || !g_adblock_enabled || !g_wv2_env) return S_OK;

    COREWEBVIEW2_WEB_RESOURCE_CONTEXT ctx = COREWEBVIEW2_WEB_RESOURCE_CONTEXT_ALL;
    args->lpVtbl->get_ResourceContext(args, &ctx);

    if (ctx == COREWEBVIEW2_WEB_RESOURCE_CONTEXT_PING ||
        ctx == COREWEBVIEW2_WEB_RESOURCE_CONTEXT_CSP_VIOLATION_REPORT) {
        ICoreWebView2WebResourceResponse *resp = NULL;
        if (SUCCEEDED(g_wv2_env->lpVtbl->CreateWebResourceResponse(
                g_wv2_env, NULL, 403, L"Blocked by 4x Shield",
                L"Content-Type: text/plain\r\n", &resp)) && resp) {
            args->lpVtbl->put_Response(args, resp);
            resp->lpVtbl->Release(resp);
            wt->tab->blocked_count++;
            app_on_wv2_tab_updated(wt->tab, 0);
        }
        return S_OK;
    }

    ICoreWebView2WebResourceRequest *req = NULL;
    if (FAILED(args->lpVtbl->get_Request(args, &req)) || !req) return S_OK;

    LPWSTR wuri = NULL;
    if (SUCCEEDED(req->lpVtbl->get_Uri(req, &wuri)) && wuri) {
        char u8[1024];
        WideCharToMultiByte(CP_UTF8, 0, wuri, -1, u8, sizeof(u8), NULL, NULL);
        CoTaskMemFree(wuri);

        if (_strnicmp(u8, "http://", 7) == 0 || _strnicmp(u8, "https://", 8) == 0) {
            if (adblock_is_blocked_url(u8)) {
                ICoreWebView2WebResourceResponse *resp = NULL;
                if (SUCCEEDED(g_wv2_env->lpVtbl->CreateWebResourceResponse(
                        g_wv2_env, NULL, 403, L"Blocked by 4x AdBlock",
                        L"Content-Type: text/plain\r\n", &resp)) && resp) {
                    args->lpVtbl->put_Response(args, resp);
                    resp->lpVtbl->Release(resp);
                    wt->tab->blocked_count++;
                    app_on_wv2_tab_updated(wt->tab, 0);
                }
            } else {
                ICoreWebView2HttpRequestHeaders *hdrs = NULL;
                if (SUCCEEDED(req->lpVtbl->get_Headers(req, &hdrs)) && hdrs) {
                    hdrs->lpVtbl->RemoveHeader(hdrs, L"X-Client-Data");
                    char sub_h[128], top_h[128];
                    extract_host_ci(u8, sub_h, sizeof(sub_h));
                    extract_host_ci(wt->tab->url, top_h, sizeof(top_h));
                    if (sub_h[0] && top_h[0] && strcmp(sub_h, top_h) != 0) {
                        hdrs->lpVtbl->RemoveHeader(hdrs, L"Referer");
                    }
                    hdrs->lpVtbl->Release(hdrs);
                }
            }
        }
    }
    req->lpVtbl->Release(req);
    return S_OK;
}

static HRESULT STDMETHODCALLTYPE on_web_message(
    ICoreWebView2WebMessageReceivedEventHandler *This,
    ICoreWebView2 *sender,
    ICoreWebView2WebMessageReceivedEventArgs *args)
{
    (void)sender;
    Wv2SubHandler *h = (Wv2SubHandler *)This;
    Wv2Tab *wt = h->owner;
    if (!wt || wt->destroyed || !wt->tab) return S_OK;

    LPWSTR wmsg = NULL;
    if (SUCCEEDED(args->lpVtbl->TryGetWebMessageAsString(args, &wmsg)) && wmsg) {
        if (wcscmp(wmsg, L"4x_ad") == 0) {
            wt->tab->blocked_count++;
            app_on_wv2_tab_updated(wt->tab, 0);
        }
        CoTaskMemFree(wmsg);
    }
    return S_OK;
}

static HRESULT STDMETHODCALLTYPE on_fullscreen_changed(
    ICoreWebView2ContainsFullScreenElementChangedEventHandler *This,
    ICoreWebView2 *sender,
    IUnknown *args)
{
    (void)args;
    Wv2SubHandler *h = (Wv2SubHandler *)This;
    Wv2Tab *wt = h->owner;
    if (!wt || wt->destroyed || !wt->tab) return S_OK;

    BOOL fs = FALSE;
    sender->lpVtbl->get_ContainsFullScreenElement(sender, &fs);
    wt->tab->wv_fullscreen = (uint8_t)(fs ? 1 : 0);
    app_on_wv2_fullscreen(wt->tab, fs ? 1 : 0);
    return S_OK;
}

static HRESULT STDMETHODCALLTYPE on_permission_req(
    ICoreWebView2PermissionRequestedEventHandler *This,
    ICoreWebView2 *sender,
    ICoreWebView2PermissionRequestedEventArgs *args)
{
    (void)sender;
    Wv2SubHandler *h = (Wv2SubHandler *)This;
    Wv2Tab *wt = h->owner;
    if (!wt || wt->destroyed) return S_OK;

    BOOL user_init = FALSE;
    COREWEBVIEW2_PERMISSION_KIND kind = COREWEBVIEW2_PERMISSION_KIND_UNKNOWN_PERMISSION;
    args->lpVtbl->get_IsUserInitiated(args, &user_init);
    args->lpVtbl->get_PermissionKind(args, &kind);

    if (!user_init ||
        kind == COREWEBVIEW2_PERMISSION_KIND_UNKNOWN_PERMISSION ||
        kind == COREWEBVIEW2_PERMISSION_KIND_NOTIFICATIONS ||
        kind == COREWEBVIEW2_PERMISSION_KIND_OTHER_SENSORS ||
        kind == COREWEBVIEW2_PERMISSION_KIND_CLIPBOARD_READ ||
        kind == COREWEBVIEW2_PERMISSION_KIND_MULTIPLE_AUTOMATIC_DOWNLOADS ||
        kind == COREWEBVIEW2_PERMISSION_KIND_FILE_READ_WRITE ||
        kind == COREWEBVIEW2_PERMISSION_KIND_LOCAL_FONTS ||
        kind == COREWEBVIEW2_PERMISSION_KIND_MIDI_SYSTEM_EXCLUSIVE_MESSAGES) {
        args->lpVtbl->put_State(args, COREWEBVIEW2_PERMISSION_STATE_DENY);
    }
    return S_OK;
}

static ICoreWebView2NavigationStartingEventHandlerVtbl g_vt_nav_start = {
    (void *)sub_qi, (void *)sub_add, (void *)sub_rel, on_nav_start
};
static ICoreWebView2SourceChangedEventHandlerVtbl g_vt_src_chg = {
    (void *)sub_qi, (void *)sub_add, (void *)sub_rel, on_src_changed
};
static ICoreWebView2DocumentTitleChangedEventHandlerVtbl g_vt_title_chg = {
    (void *)sub_qi, (void *)sub_add, (void *)sub_rel, on_title_changed
};
static ICoreWebView2NavigationCompletedEventHandlerVtbl g_vt_nav_done = {
    (void *)sub_qi, (void *)sub_add, (void *)sub_rel, on_nav_done
};
static ICoreWebView2HistoryChangedEventHandlerVtbl g_vt_hist_chg = {
    (void *)sub_qi, (void *)sub_add, (void *)sub_rel, on_history_changed
};
static ICoreWebView2NewWindowRequestedEventHandlerVtbl g_vt_new_win = {
    (void *)sub_qi, (void *)sub_add, (void *)sub_rel, on_new_window
};
static ICoreWebView2WebResourceRequestedEventHandlerVtbl g_vt_res_req = {
    (void *)sub_qi, (void *)sub_add, (void *)sub_rel, on_web_resource_req
};
static ICoreWebView2WebMessageReceivedEventHandlerVtbl g_vt_web_msg = {
    (void *)sub_qi, (void *)sub_add, (void *)sub_rel, on_web_message
};
static ICoreWebView2ContainsFullScreenElementChangedEventHandlerVtbl g_vt_fullscr = {
    (void *)sub_qi, (void *)sub_add, (void *)sub_rel, on_fullscreen_changed
};
static ICoreWebView2PermissionRequestedEventHandlerVtbl g_vt_perm_req = {
    (void *)sub_qi, (void *)sub_add, (void *)sub_rel, on_permission_req
};

static HRESULT STDMETHODCALLTYPE on_ctrl_created(
    ICoreWebView2CreateCoreWebView2ControllerCompletedHandler *This,
    HRESULT res,
    ICoreWebView2Controller *ctrl)
{
    Wv2SubHandler *h = (Wv2SubHandler *)This;
    Wv2Tab *wt = h->owner;
    if (!wt || wt->destroyed || !wt->tab || FAILED(res) || !ctrl) {
        if (ctrl) ctrl->lpVtbl->Close(ctrl);
        return S_OK;
    }

    wt->ctrl = ctrl;
    ctrl->lpVtbl->AddRef(ctrl);
    ctrl->lpVtbl->get_CoreWebView2(ctrl, &wt->view);

    ctrl->lpVtbl->put_Bounds(ctrl, wt->bounds);
    ctrl->lpVtbl->put_IsVisible(ctrl, wt->visible ? TRUE : FALSE);

    if (wt->view) {
        ICoreWebView2Settings *set = NULL;
        if (SUCCEEDED(wt->view->lpVtbl->get_Settings(wt->view, &set)) && set) {
            set->lpVtbl->put_IsStatusBarEnabled(set, FALSE);
            set->lpVtbl->put_IsWebMessageEnabled(set, TRUE);
            set->lpVtbl->put_AreDefaultContextMenusEnabled(set, TRUE);
            set->lpVtbl->put_AreHostObjectsAllowed(set, FALSE);
            ICoreWebView2Settings4 *set4 = NULL;
            if (SUCCEEDED(set->lpVtbl->QueryInterface(set, &IID_ICoreWebView2Settings4, (void **)&set4)) && set4) {
                set4->lpVtbl->put_IsPasswordAutosaveEnabled(set4, FALSE);
                set4->lpVtbl->put_IsGeneralAutofillEnabled(set4, FALSE);
                set4->lpVtbl->Release(set4);
            }
            set->lpVtbl->Release(set);
        }

        ICoreWebView2_13 *v13 = NULL;
        if (SUCCEEDED(wt->view->lpVtbl->QueryInterface(wt->view, &IID_ICoreWebView2_13, (void **)&v13)) && v13) {
            ICoreWebView2Profile *prof = NULL;
            if (SUCCEEDED(v13->lpVtbl->get_Profile(v13, &prof)) && prof) {
                ICoreWebView2Profile3 *prof3 = NULL;
                if (SUCCEEDED(prof->lpVtbl->QueryInterface(prof, &IID_ICoreWebView2Profile3, (void **)&prof3)) && prof3) {
                    prof3->lpVtbl->put_PreferredTrackingPreventionLevel(prof3, COREWEBVIEW2_TRACKING_PREVENTION_LEVEL_STRICT);
                    prof3->lpVtbl->Release(prof3);
                }
                prof->lpVtbl->Release(prof);
            }
            v13->lpVtbl->Release(v13);
        }

        wt->view->lpVtbl->AddWebResourceRequestedFilter(
            wt->view, L"*", COREWEBVIEW2_WEB_RESOURCE_CONTEXT_ALL
        );
        WCHAR js_buf[4096];
        int hdr = _snwprintf(js_buf, 4096, L"(function(){var fps=%u;", (unsigned)(g_fp_seed & 0xFFFFU));
        if (hdr > 0 && hdr < 3900) {
            int n = MultiByteToWideChar(CP_UTF8, 0, g_shield_js_body, -1, js_buf + hdr, 4096 - hdr);
            if (n > 0) wt->view->lpVtbl->AddScriptToExecuteOnDocumentCreated(wt->view, js_buf, NULL);
        }

        wt->view->lpVtbl->add_NavigationStarting(wt->view,
            (ICoreWebView2NavigationStartingEventHandler *)&wt->h_nav_start, &wt->tok_nav_start);
        wt->view->lpVtbl->add_SourceChanged(wt->view,
            (ICoreWebView2SourceChangedEventHandler *)&wt->h_src_chg, &wt->tok_src_chg);
        wt->view->lpVtbl->add_DocumentTitleChanged(wt->view,
            (ICoreWebView2DocumentTitleChangedEventHandler *)&wt->h_title_chg, &wt->tok_title_chg);
        wt->view->lpVtbl->add_NavigationCompleted(wt->view,
            (ICoreWebView2NavigationCompletedEventHandler *)&wt->h_nav_done, &wt->tok_nav_done);
        wt->view->lpVtbl->add_HistoryChanged(wt->view,
            (ICoreWebView2HistoryChangedEventHandler *)&wt->h_hist_chg, &wt->tok_hist_chg);
        wt->view->lpVtbl->add_NewWindowRequested(wt->view,
            (ICoreWebView2NewWindowRequestedEventHandler *)&wt->h_new_win, &wt->tok_new_win);
        wt->view->lpVtbl->add_WebResourceRequested(wt->view,
            (ICoreWebView2WebResourceRequestedEventHandler *)&wt->h_res_req, &wt->tok_res_req);
        wt->view->lpVtbl->add_WebMessageReceived(wt->view,
            (ICoreWebView2WebMessageReceivedEventHandler *)&wt->h_web_msg, &wt->tok_web_msg);
        wt->view->lpVtbl->add_ContainsFullScreenElementChanged(wt->view,
            (ICoreWebView2ContainsFullScreenElementChangedEventHandler *)&wt->h_fullscr, &wt->tok_fullscr);
        wt->view->lpVtbl->add_PermissionRequested(wt->view,
            (ICoreWebView2PermissionRequestedEventHandler *)&wt->h_perm_req, &wt->tok_perm_req);

        if (wt->pending_url[0]) {
            wv2_navigate(wt->tab, wt->pending_url);
        }
    }
    return S_OK;
}

static ICoreWebView2CreateCoreWebView2ControllerCompletedHandlerVtbl g_vt_ctrl_done = {
    (void *)sub_qi, (void *)sub_add, (void *)sub_rel, on_ctrl_created
};

/* Global Environment Initialization */
static HRESULT STDMETHODCALLTYPE env_qi(ICoreWebView2CreateCoreWebView2EnvironmentCompletedHandler *This, REFIID riid, void **ppv) {
    if (IsEqualIID(riid, &IID_IUnknown) ||
        IsEqualIID(riid, &IID_ICoreWebView2CreateCoreWebView2EnvironmentCompletedHandler)) {
        *ppv = This;
        ((EnvHandler *)This)->ref++;
        return S_OK;
    }
    *ppv = NULL;
    return E_NOINTERFACE;
}
static ULONG STDMETHODCALLTYPE env_add(ICoreWebView2CreateCoreWebView2EnvironmentCompletedHandler *This) {
    return ++((EnvHandler *)This)->ref;
}
static ULONG STDMETHODCALLTYPE env_rel(ICoreWebView2CreateCoreWebView2EnvironmentCompletedHandler *This) {
    return --((EnvHandler *)This)->ref;
}
static HRESULT STDMETHODCALLTYPE env_invoke(
    ICoreWebView2CreateCoreWebView2EnvironmentCompletedHandler *This,
    HRESULT res,
    ICoreWebView2Environment *env)
{
    (void)This;
    if (SUCCEEDED(res) && env) {
        g_wv2_env = env;
        env->lpVtbl->AddRef(env);
        g_wv2_state = 1;
    } else {
        g_wv2_state = -1;
    }
    app_on_wv2_ready();
    return S_OK;
}

static ICoreWebView2CreateCoreWebView2EnvironmentCompletedHandlerVtbl g_vt_env = {
    env_qi, env_add, env_rel, env_invoke
};
static EnvHandler g_env_handler = { &g_vt_env, 1 };

static int cmp_dotted_ver(const WCHAR *a, const WCHAR *b) {
    while (*a || *b) {
        unsigned long va = 0, vb = 0;
        while (*a >= L'0' && *a <= L'9') { va = va * 10UL + (unsigned long)(*a - L'0'); a++; }
        while (*b >= L'0' && *b <= L'9') { vb = vb * 10UL + (unsigned long)(*b - L'0'); b++; }
        if (va != vb) return (va > vb) ? 1 : -1;
        if (*a == L'.') a++;
        if (*b == L'.') b++;
    }
    return 0;
}

static int try_load_ebwebview_dir(const WCHAR *base_dir) {
    WCHAR pattern[MAX_PATH];
    _snwprintf(pattern, MAX_PATH, L"%s\\*", base_dir);
    pattern[MAX_PATH - 1] = 0;

    WIN32_FIND_DATAW fd;
    HANDLE hFind = FindFirstFileW(pattern, &fd);
    if (hFind == INVALID_HANDLE_VALUE) return 0;

    WCHAR best_dll[MAX_PATH] = {0};
    WCHAR best_ver[64] = {0};

    do {
        if ((fd.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY) && fd.cFileName[0] >= L'0' && fd.cFileName[0] <= L'9') {
            WCHAR cand[MAX_PATH];
#ifdef _WIN64
            _snwprintf(cand, MAX_PATH, L"%s\\%s\\EBWebView\\x64\\EmbeddedBrowserWebView.dll", base_dir, fd.cFileName);
#else
            _snwprintf(cand, MAX_PATH, L"%s\\%s\\EBWebView\\x86\\EmbeddedBrowserWebView.dll", base_dir, fd.cFileName);
#endif
            cand[MAX_PATH - 1] = 0;
            DWORD attr = GetFileAttributesW(cand);
            if (attr != INVALID_FILE_ATTRIBUTES && !(attr & FILE_ATTRIBUTE_DIRECTORY)) {
                if (!best_ver[0] || cmp_dotted_ver(fd.cFileName, best_ver) > 0) {
                    lstrcpynW(best_ver, fd.cFileName, 64);
                    lstrcpynW(best_dll, cand, MAX_PATH);
                }
            }
        }
    } while (FindNextFileW(hFind, &fd));
    FindClose(hFind);

    if (best_dll[0]) {
        g_wv2_mod = LoadLibraryW(best_dll);
        return g_wv2_mod != NULL;
    }
    return 0;
}

static int find_and_load_wv2_dll(void) {
    static const WCHAR *const dirs[] = {
        L"C:\\Program Files (x86)\\Microsoft\\EdgeWebView\\Application",
        L"C:\\Program Files\\Microsoft\\EdgeWebView\\Application"
    };
    for (size_t i = 0; i < sizeof(dirs) / sizeof(dirs[0]); i++) {
        if (try_load_ebwebview_dir(dirs[i])) return 1;
    }

    WCHAR local[MAX_PATH];
    if (GetEnvironmentVariableW(L"LOCALAPPDATA", local, MAX_PATH) > 0) {
        WCHAR p[MAX_PATH];
        _snwprintf(p, MAX_PATH, L"%s\\Microsoft\\EdgeWebView\\Application", local);
        p[MAX_PATH - 1] = 0;
        if (try_load_ebwebview_dir(p)) return 1;
    }

    /* Check Registry EBWebView path as fallback */
    HKEY roots[2] = { HKEY_LOCAL_MACHINE, HKEY_CURRENT_USER };
    static const WCHAR *const keys[] = {
        L"SOFTWARE\\WOW6432Node\\Microsoft\\EdgeUpdate\\Clients\\{F3017226-FE2A-4295-8BDF-00C3A9A7E4C5}",
        L"Software\\Microsoft\\EdgeUpdate\\Clients\\{F3017226-FE2A-4295-8BDF-00C3A9A7E4C5}"
    };
    for (int r = 0; r < 2; r++) {
        HKEY hk = NULL;
        if (RegOpenKeyExW(roots[r], keys[r], 0, KEY_READ, &hk) == ERROR_SUCCESS) {
            WCHAR val[MAX_PATH] = {0};
            DWORD sz = sizeof(val);
            if (RegQueryValueExW(hk, L"EBWebView", NULL, NULL, (LPBYTE)val, &sz) == ERROR_SUCCESS && val[0]) {
                WCHAR dll[MAX_PATH];
#ifdef _WIN64
                _snwprintf(dll, MAX_PATH, L"%s\\EBWebView\\x64\\EmbeddedBrowserWebView.dll", val);
#else
                _snwprintf(dll, MAX_PATH, L"%s\\EBWebView\\x86\\EmbeddedBrowserWebView.dll", val);
#endif
                dll[MAX_PATH - 1] = 0;
                g_wv2_mod = LoadLibraryW(dll);
            }
            RegCloseKey(hk);
            if (g_wv2_mod) return 1;
        }
    }
    return 0;
}

static void del_tree_w(const WCHAR *dir) {
    if (!dir || !dir[0]) return;
    WCHAR pat[MAX_PATH];
    _snwprintf(pat, MAX_PATH, L"%s\\*", dir);
    pat[MAX_PATH - 1] = 0;
    WIN32_FIND_DATAW fd;
    HANDLE hf = FindFirstFileW(pat, &fd);
    if (hf != INVALID_HANDLE_VALUE) {
        do {
            if (wcscmp(fd.cFileName, L".") == 0 || wcscmp(fd.cFileName, L"..") == 0) continue;
            WCHAR sub[MAX_PATH];
            _snwprintf(sub, MAX_PATH, L"%s\\%s", dir, fd.cFileName);
            sub[MAX_PATH - 1] = 0;
            if (fd.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY) {
                del_tree_w(sub);
            } else {
                SetFileAttributesW(sub, FILE_ATTRIBUTE_NORMAL);
                DeleteFileW(sub);
            }
        } while (FindNextFileW(hf, &fd));
        FindClose(hf);
    }
    RemoveDirectoryW(dir);
}

static void clean_old_sessions(const WCHAR *root_dir) {
    WCHAR pat[MAX_PATH];
    _snwprintf(pat, MAX_PATH, L"%s\\S_*", root_dir);
    pat[MAX_PATH - 1] = 0;
    WIN32_FIND_DATAW fd;
    HANDLE hf = FindFirstFileW(pat, &fd);
    if (hf != INVALID_HANDLE_VALUE) {
        do {
            if (fd.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY) {
                WCHAR sub[MAX_PATH];
                _snwprintf(sub, MAX_PATH, L"%s\\%s", root_dir, fd.cFileName);
                sub[MAX_PATH - 1] = 0;
                if (wcscmp(sub, g_session_dir) != 0) del_tree_w(sub);
            }
        } while (FindNextFileW(hf, &fd));
        FindClose(hf);
    }
}

void wv2_init(HWND hwnd) {
    g_wv2_hwnd = hwnd;
    CoInitializeEx(NULL, COINIT_APARTMENTTHREADED);
    BCryptGenRandom(NULL, (PUCHAR)&g_fp_seed, sizeof(g_fp_seed), BCRYPT_USE_SYSTEM_PREFERRED_RNG);

    if (!find_and_load_wv2_dll()) {
        g_wv2_state = -1;
        app_on_wv2_ready();
        return;
    }

    PFN_CreateWV2Internal fn = (PFN_CreateWV2Internal)(void *)GetProcAddress(
        g_wv2_mod, "CreateWebViewEnvironmentWithOptionsInternal"
    );
    if (!fn) {
        g_wv2_state = -1;
        app_on_wv2_ready();
        return;
    }

    WCHAR root_dir[MAX_PATH] = {0};
    WCHAR base_env[MAX_PATH] = {0};
    DWORD pid = GetCurrentProcessId();
    if (GetEnvironmentVariableW(L"LOCALAPPDATA", base_env, MAX_PATH) > 0) {
        _snwprintf(root_dir, MAX_PATH, L"%s\\4xBrowser", base_env);
        root_dir[MAX_PATH - 1] = 0;
        CreateDirectoryW(root_dir, NULL);
        _snwprintf(g_session_dir, MAX_PATH, L"%s\\S_%lu", root_dir, (unsigned long)pid);
        g_session_dir[MAX_PATH - 1] = 0;
        clean_old_sessions(root_dir);
        CreateDirectoryW(g_session_dir, NULL);
    } else if (GetTempPathW(MAX_PATH, base_env) > 0) {
        _snwprintf(g_session_dir, MAX_PATH, L"%s4xB_S_%lu", base_env, (unsigned long)pid);
        g_session_dir[MAX_PATH - 1] = 0;
        CreateDirectoryW(g_session_dir, NULL);
    }
    if (!g_session_dir[0]) {
        g_wv2_state = -1;
        app_on_wv2_ready();
        return;
    }

    HRESULT hr = fn(TRUE, 0, g_session_dir, NULL,
        (ICoreWebView2CreateCoreWebView2EnvironmentCompletedHandler *)&g_env_handler);
    if (FAILED(hr)) {
        g_wv2_state = -1;
        app_on_wv2_ready();
    }
}

void wv2_shutdown(void) {
    if (g_wv2_env) {
        g_wv2_env->lpVtbl->Release(g_wv2_env);
        g_wv2_env = NULL;
    }
    if (g_wv2_mod) {
        FreeLibrary(g_wv2_mod);
        g_wv2_mod = NULL;
    }
    CoUninitialize();
    if (g_session_dir[0]) {
        del_tree_w(g_session_dir);
    }
}

void wv2_clear_browsing_data(void) {
    if (g_session_dir[0]) {
        /* Session uses InPrivate + ephemeral dir; caller resets open tabs */
    }
}

int wv2_is_ready(void) { return g_wv2_state == 1; }
int wv2_is_unavailable(void) { return g_wv2_state == -1; }

static void init_sub(Wv2SubHandler *h, void *vtbl, const IID *iid, Wv2Tab *owner) {
    h->lpVtbl = vtbl;
    h->iid = iid;
    h->ref = 1;
    h->owner = owner;
}

void wv2_attach_tab(Tab *t, HWND parent, RECT bounds) {
    if (!t || t->wv || g_wv2_state != 1 || !g_wv2_env) return;

    Wv2Tab *wt = (Wv2Tab *)HeapAlloc(GetProcessHeap(), HEAP_ZERO_MEMORY, sizeof(Wv2Tab));
    if (!wt) return;

    wt->ref_count = 1;
    wt->tab = t;
    wt->parent = parent;
    wt->bounds = bounds;
    wt->visible = 1;
    lstrcpynA(wt->pending_url, t->url[0] ? t->url : HOME_URL, sizeof(wt->pending_url));

    init_sub(&wt->h_ctrl_done, &g_vt_ctrl_done, &IID_ICoreWebView2CreateCoreWebView2ControllerCompletedHandler, wt);
    init_sub(&wt->h_nav_start, &g_vt_nav_start, &IID_ICoreWebView2NavigationStartingEventHandler, wt);
    init_sub(&wt->h_src_chg,   &g_vt_src_chg,   &IID_ICoreWebView2SourceChangedEventHandler, wt);
    init_sub(&wt->h_title_chg, &g_vt_title_chg, &IID_ICoreWebView2DocumentTitleChangedEventHandler, wt);
    init_sub(&wt->h_nav_done,  &g_vt_nav_done,  &IID_ICoreWebView2NavigationCompletedEventHandler, wt);
    init_sub(&wt->h_hist_chg,  &g_vt_hist_chg,  &IID_ICoreWebView2HistoryChangedEventHandler, wt);
    init_sub(&wt->h_new_win,   &g_vt_new_win,   &IID_ICoreWebView2NewWindowRequestedEventHandler, wt);
    init_sub(&wt->h_res_req,   &g_vt_res_req,   &IID_ICoreWebView2WebResourceRequestedEventHandler, wt);
    init_sub(&wt->h_web_msg,   &g_vt_web_msg,   &IID_ICoreWebView2WebMessageReceivedEventHandler, wt);
    init_sub(&wt->h_fullscr,   &g_vt_fullscr,   &IID_ICoreWebView2ContainsFullScreenElementChangedEventHandler, wt);
    init_sub(&wt->h_perm_req,  &g_vt_perm_req,  &IID_ICoreWebView2PermissionRequestedEventHandler, wt);

    t->wv = wt;
    ICoreWebView2Environment10 *env10 = NULL;
    if (SUCCEEDED(g_wv2_env->lpVtbl->QueryInterface(g_wv2_env, &IID_ICoreWebView2Environment10, (void **)&env10)) && env10) {
        ICoreWebView2ControllerOptions *opts = NULL;
        if (SUCCEEDED(env10->lpVtbl->CreateCoreWebView2ControllerOptions(env10, &opts)) && opts) {
            opts->lpVtbl->put_IsInPrivateModeEnabled(opts, TRUE);
            HRESULT hr = env10->lpVtbl->CreateCoreWebView2ControllerWithOptions(
                env10, parent, opts,
                (ICoreWebView2CreateCoreWebView2ControllerCompletedHandler *)&wt->h_ctrl_done
            );
            opts->lpVtbl->Release(opts);
            env10->lpVtbl->Release(env10);
            if (SUCCEEDED(hr)) return;
        } else {
            env10->lpVtbl->Release(env10);
        }
    }
    g_wv2_env->lpVtbl->CreateCoreWebView2Controller(
        g_wv2_env, parent,
        (ICoreWebView2CreateCoreWebView2ControllerCompletedHandler *)&wt->h_ctrl_done
    );
}

void wv2_detach_tab(Tab *t) {
    if (!t || !t->wv) return;
    Wv2Tab *wt = t->wv;
    t->wv = NULL;
    wt->destroyed = 1;
    wt->tab = NULL;

    if (wt->view) {
        wt->view->lpVtbl->remove_NavigationStarting(wt->view, wt->tok_nav_start);
        wt->view->lpVtbl->remove_SourceChanged(wt->view, wt->tok_src_chg);
        wt->view->lpVtbl->remove_DocumentTitleChanged(wt->view, wt->tok_title_chg);
        wt->view->lpVtbl->remove_NavigationCompleted(wt->view, wt->tok_nav_done);
        wt->view->lpVtbl->remove_HistoryChanged(wt->view, wt->tok_hist_chg);
        wt->view->lpVtbl->remove_NewWindowRequested(wt->view, wt->tok_new_win);
        wt->view->lpVtbl->remove_WebResourceRequested(wt->view, wt->tok_res_req);
        wt->view->lpVtbl->remove_WebMessageReceived(wt->view, wt->tok_web_msg);
        wt->view->lpVtbl->remove_ContainsFullScreenElementChanged(wt->view, wt->tok_fullscr);
        wt->view->lpVtbl->remove_PermissionRequested(wt->view, wt->tok_perm_req);
        wt->view->lpVtbl->Release(wt->view);
        wt->view = NULL;
    }
    if (wt->ctrl) {
        wt->ctrl->lpVtbl->Close(wt->ctrl);
        wt->ctrl->lpVtbl->Release(wt->ctrl);
        wt->ctrl = NULL;
    }
    if (InterlockedDecrement(&wt->ref_count) == 0) {
        HeapFree(GetProcessHeap(), 0, wt);
    }
}

void wv2_set_visible(Tab *t, int visible) {
    if (!t || !t->wv) return;
    t->wv->visible = visible;
    if (t->wv->ctrl) {
        t->wv->ctrl->lpVtbl->put_IsVisible(t->wv->ctrl, visible ? TRUE : FALSE);
    }
}

void wv2_set_bounds(Tab *t, RECT bounds) {
    if (!t || !t->wv) return;
    t->wv->bounds = bounds;
    if (t->wv->ctrl) {
        t->wv->ctrl->lpVtbl->put_Bounds(t->wv->ctrl, bounds);
    }
}

void wv2_navigate(Tab *t, const char *url) {
    if (!t || !url) return;
    lstrcpynA(t->url, url, sizeof(t->url));
    if (!t->wv) return;

    lstrcpynA(t->wv->pending_url, url, sizeof(t->wv->pending_url));
    if (!t->wv->view) return;

    if (_stricmp(url, HOME_URL) == 0) {
        t->wv->in_home = 1;
        t->wv->in_blocked = 0;
        t->wv->allow_internal_nav = 1;
        lstrcpynA(t->title, "4x Browser", sizeof(t->title));
        WCHAR html[6144];
        build_home_html_w(html, 6144);
        t->wv->view->lpVtbl->NavigateToString(t->wv->view, html);
    } else {
        t->wv->in_home = 0;
        t->wv->in_blocked = 0;
        t->wv->allow_internal_nav = 0;
        WCHAR wurl[512];
        MultiByteToWideChar(CP_UTF8, 0, url, -1, wurl, 512);
        t->wv->view->lpVtbl->Navigate(t->wv->view, wurl);
    }
}

void wv2_go_back(Tab *t) {
    if (t && t->wv && t->wv->view) t->wv->view->lpVtbl->GoBack(t->wv->view);
}

void wv2_go_forward(Tab *t) {
    if (t && t->wv && t->wv->view) t->wv->view->lpVtbl->GoForward(t->wv->view);
}

void wv2_reload(Tab *t) {
    if (!t || !t->wv || !t->wv->view) return;
    if (_stricmp(t->url, HOME_URL) == 0) {
        wv2_navigate(t, HOME_URL);
    } else {
        t->wv->view->lpVtbl->Reload(t->wv->view);
    }
}

void wv2_stop(Tab *t) {
    if (t && t->wv && t->wv->view) t->wv->view->lpVtbl->Stop(t->wv->view);
}

void wv2_focus(Tab *t) {
    if (t && t->wv && t->wv->ctrl) {
        t->wv->ctrl->lpVtbl->MoveFocus(t->wv->ctrl, COREWEBVIEW2_MOVE_FOCUS_REASON_PROGRAMMATIC);
    }
}
