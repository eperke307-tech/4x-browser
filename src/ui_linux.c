#include "browser.h"
#include "home_html.h"
#include "shield_js.h"

#include <gtk/gtk.h>
#include <webkit2/webkit2.h>
#include <cairo.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <unistd.h>

XMutex g_tab_cs;
int g_adblock_enabled = 1;
int g_dark_mode = 1;
uint64_t g_exe_size_bytes = 0;

static uint32_t g_total_blocked = 0;

typedef struct {
    Tab       *core;
    GtkWidget *wv;
    GtkWidget *lite_scroll;
    GtkWidget *lite_da;
    int        full_mode;
    int        scroll_y;
    int        content_h;
    char       hovered_url[512];
} LinuxTab;

#define MAX_TABS 16
static LinuxTab *g_tabs[MAX_TABS];
static int g_tab_count = 0;
static int g_active_tab = -1;

static GtkWidget *g_win = NULL;
static GtkWidget *g_tab_box = NULL;
static GtkWidget *g_stack = NULL;
static GtkWidget *g_url_entry = NULL;
static GtkWidget *g_btn_mode = NULL;
static GtkWidget *g_btn_shield = NULL;
static GtkWidget *g_status_lbl = NULL;
static WebKitWebContext *g_ephemeral_ctx = NULL;
static guint g_clip_timer = 0;

static void refresh_ui(void);
static void navigate_active(const char *raw_input);
static void new_tab_and_load(const char *url, int full_mode);

int app_tab_is_alive(const Tab *t, uint32_t gen) {
    if (!t) return 0;
    for (int i = 0; i < g_tab_count; i++) {
        if (g_tabs[i] && g_tabs[i]->core == t && t->load_gen == gen) return 1;
    }
    return 0;
}

static gboolean on_idle_refresh(gpointer data) {
    (void)data;
    refresh_ui();
    return G_SOURCE_REMOVE;
}

void app_on_load_complete(XWnd wnd, uint32_t gen, Tab *t) {
    (void)wnd; (void)gen; (void)t;
    g_idle_add(on_idle_refresh, NULL);
}

static LinuxTab *active_ltab(void) {
    if (g_active_tab >= 0 && g_active_tab < g_tab_count) {
        return g_tabs[g_active_tab];
    }
    return NULL;
}

static void init_ephemeral_context(void) {
    if (g_ephemeral_ctx) {
        g_object_unref(g_ephemeral_ctx);
        g_ephemeral_ctx = NULL;
    }
    g_ephemeral_ctx = webkit_web_context_new_ephemeral();
    webkit_web_context_set_cache_model(g_ephemeral_ctx, WEBKIT_CACHE_MODEL_DOCUMENT_VIEWER);
    WebKitCookieManager *cm = webkit_web_context_get_cookie_manager(g_ephemeral_ctx);
    if (cm) {
        webkit_cookie_manager_set_accept_policy(cm, WEBKIT_COOKIE_POLICY_ACCEPT_NO_THIRD_PARTY);
    }
}

static void apply_shield_to_webview(WebKitWebView *wv) {
    WebKitUserContentManager *ucm = webkit_web_view_get_user_content_manager(wv);
    webkit_user_content_manager_remove_all_scripts(ucm);
    if (g_adblock_enabled) {
        WebKitUserScript *script = webkit_user_script_new(
            g_shield_js_body,
            WEBKIT_USER_CONTENT_INJECT_ALL_FRAMES,
            WEBKIT_USER_SCRIPT_INJECT_AT_DOCUMENT_START,
            NULL, NULL
        );
        webkit_user_content_manager_add_script(ucm, script);
        webkit_user_script_unref(script);
    }
}

static void load_home_in_webview(LinuxTab *lt) {
    char html[6144];
    build_home_html_u8(html, sizeof(html), g_dark_mode,
                       adblock_rule_count(), g_adblock_enabled, "Ctrl");
    x_strcpy(lt->core->url, "about:4x", sizeof(lt->core->url));
    x_strcpy(lt->core->title, "4x Start", sizeof(lt->core->title));
    webkit_web_view_load_html(WEBKIT_WEB_VIEW(lt->wv), html, "about:blank");
}

static gboolean on_wv_decide_policy(WebKitWebView *wv,
                                    WebKitPolicyDecision *decision,
                                    WebKitPolicyDecisionType type,
                                    gpointer user_data) {
    (void)wv; (void)user_data;
    if (type != WEBKIT_POLICY_DECISION_TYPE_NAVIGATION_ACTION &&
        type != WEBKIT_POLICY_DECISION_TYPE_NEW_WINDOW_ACTION) {
        return FALSE;
    }
    WebKitNavigationPolicyDecision *nav_dec = WEBKIT_NAVIGATION_POLICY_DECISION(decision);
    WebKitNavigationAction *action = webkit_navigation_policy_decision_get_navigation_action(nav_dec);
    WebKitURIRequest *req = webkit_navigation_action_get_request(action);
    const char *uri = req ? webkit_uri_request_get_uri(req) : NULL;
    if (!uri) return FALSE;

    if (strcmp(uri, "about:blank") == 0) {
        return FALSE;
    }
    if (strncmp(uri, "about:4x", 8) == 0 || strncmp(uri, "4x://home", 9) == 0) {
        webkit_policy_decision_ignore(decision);
        LinuxTab *lt = active_ltab();
        if (lt) load_home_in_webview(lt);
        return TRUE;
    }
    if (!url_is_safe_scheme(uri) || url_is_local_host(uri)) {
        webkit_policy_decision_ignore(decision);
        return TRUE;
    }
    if (g_adblock_enabled && adblock_is_blocked_url(uri)) {
        g_total_blocked++;
        webkit_policy_decision_ignore(decision);
        refresh_ui();
        return TRUE;
    }
    if (type == WEBKIT_POLICY_DECISION_TYPE_NEW_WINDOW_ACTION) {
        webkit_policy_decision_ignore(decision);
        new_tab_and_load(uri, 1);
        return TRUE;
    }
    return FALSE;
}

static gboolean on_wv_permission_request(WebKitWebView *wv,
                                         WebKitPermissionRequest *request,
                                         gpointer user_data) {
    (void)wv; (void)user_data;
    webkit_permission_request_deny(request);
    return TRUE;
}

static void on_wv_load_changed(WebKitWebView *wv, WebKitLoadEvent ev, gpointer user_data) {
    LinuxTab *lt = (LinuxTab *)user_data;
    if (!lt) return;
    if (ev == WEBKIT_LOAD_STARTED) {
        lt->core->loading = 1;
    } else if (ev == WEBKIT_LOAD_COMMITTED || ev == WEBKIT_LOAD_FINISHED) {
        const char *uri = webkit_web_view_get_uri(wv);
        const char *title = webkit_web_view_get_title(wv);
        if (uri && strcmp(uri, "about:blank") != 0) {
            x_strcpy(lt->core->url, uri, sizeof(lt->core->url));
        }
        if (title && title[0]) {
            x_strcpy(lt->core->title, title, sizeof(lt->core->title));
        }
        if (ev == WEBKIT_LOAD_FINISHED) lt->core->loading = 0;
    }
    refresh_ui();
}

static void on_wv_title_changed(GObject *obj, GParamSpec *pspec, gpointer user_data) {
    (void)pspec;
    LinuxTab *lt = (LinuxTab *)user_data;
    const char *title = webkit_web_view_get_title(WEBKIT_WEB_VIEW(obj));
    if (lt && title && title[0]) {
        x_strcpy(lt->core->title, title, sizeof(lt->core->title));
        refresh_ui();
    }
}

static gboolean on_lite_draw(GtkWidget *widget, cairo_t *cr, gpointer user_data) {
    LinuxTab *lt = (LinuxTab *)user_data;
    GtkAllocation alloc;
    gtk_widget_get_allocation(widget, &alloc);

    cairo_set_source_rgb(cr, 0.067, 0.082, 0.110);
    cairo_paint(cr);

    if (!lt || !lt->core || !lt->core->stream) return FALSE;

    x_lock(&g_tab_cs);
    const uint8_t *s = lt->core->stream;
    uint32_t slen = lt->core->stream_len;

    cairo_select_font_face(cr, "Sans", CAIRO_FONT_SLANT_NORMAL, CAIRO_FONT_WEIGHT_NORMAL);
    cairo_set_font_size(cr, 14.0);

    int x = 24, y = 28 - lt->scroll_y;
    int max_w = alloc.width - 48;
    if (max_w < 200) max_w = 200;
    int line_h = 22;
    uint8_t cur_style = 0;
    int in_link = 0;

    char word[256];
    uint32_t wi = 0;

    for (uint32_t i = 0; i <= slen; i++) {
        uint8_t b = (i < slen) ? s[i] : '\n';
        int is_ctrl = (i == slen || b == '\n' || b == ' ' || b == OP_STYLE ||
                       b == OP_LINK_START || b == OP_LINK_END || b == OP_INPUT);
        if (is_ctrl && wi > 0) {
            word[wi] = '\0';
            cairo_text_extents_t ext;
            cairo_text_extents(cr, word, &ext);
            if (x > 24 && x + (int)ext.x_advance > 24 + max_w) {
                x = 24;
                y += line_h;
            }
            if (y > -30 && y < alloc.height + 30) {
                if (cur_style == STY_H1 || cur_style == STY_H2 || cur_style == STY_H3) {
                    cairo_set_source_rgb(cr, 0.22, 0.74, 0.97);
                    cairo_set_font_size(cr, 18.0);
                } else if (in_link) {
                    cairo_set_source_rgb(cr, 0.38, 0.65, 0.98);
                    cairo_set_font_size(cr, 14.0);
                } else {
                    cairo_set_source_rgb(cr, 0.89, 0.91, 0.94);
                    cairo_set_font_size(cr, 14.0);
                }
                cairo_move_to(cr, x, y);
                cairo_show_text(cr, word);
            }
            x += (int)ext.x_advance + 5;
            wi = 0;
        }
        if (i == slen) break;

        if (b == OP_STYLE && i + 1 < slen) {
            cur_style = s[++i];
        } else if (b == OP_LINK_START && i + 2 < slen) {
            uint16_t ulen = (uint16_t)(s[i + 1] | (s[i + 2] << 8));
            in_link = 1;
            i += 2 + ulen;
        } else if (b == OP_LINK_END) {
            in_link = 0;
        } else if (b == OP_INPUT && i + 1 < slen) {
            i++;
        } else if (b == '\n') {
            x = 24;
            y += line_h;
        } else if (b != ' ' && wi < sizeof(word) - 1) {
            word[wi++] = (char)b;
        }
    }
    lt->content_h = y + lt->scroll_y + 40;
    x_unlock(&g_tab_cs);
    return FALSE;
}

static gboolean on_lite_scroll(GtkWidget *w, GdkEventScroll *ev, gpointer user_data) {
    LinuxTab *lt = (LinuxTab *)user_data;
    if (!lt) return FALSE;
    if (ev->direction == GDK_SCROLL_UP) lt->scroll_y -= 48;
    else if (ev->direction == GDK_SCROLL_DOWN) lt->scroll_y += 48;
    else if (ev->direction == GDK_SCROLL_SMOOTH) lt->scroll_y += (int)(ev->delta_y * 40.0);
    if (lt->scroll_y < 0) lt->scroll_y = 0;
    gtk_widget_queue_draw(w);
    return TRUE;
}

static void switch_to_tab(int idx) {
    if (idx < 0 || idx >= g_tab_count) return;
    g_active_tab = idx;
    LinuxTab *lt = g_tabs[idx];
    if (lt->full_mode) {
        gtk_stack_set_visible_child(GTK_STACK(g_stack), lt->wv);
    } else {
        gtk_stack_set_visible_child(GTK_STACK(g_stack), lt->lite_scroll);
        gtk_widget_queue_draw(lt->lite_da);
    }
    refresh_ui();
}

static void close_tab_idx(int idx) {
    if (idx < 0 || idx >= g_tab_count) return;
    LinuxTab *lt = g_tabs[idx];
    x_lock(&g_tab_cs);
    tab_destroy(lt->core);
    x_unlock(&g_tab_cs);
    gtk_container_remove(GTK_CONTAINER(g_stack), lt->wv);
    gtk_container_remove(GTK_CONTAINER(g_stack), lt->lite_scroll);
    x_free(lt);

    for (int i = idx; i < g_tab_count - 1; i++) g_tabs[i] = g_tabs[i + 1];
    g_tab_count--;

    if (g_tab_count == 0) {
        new_tab_and_load("about:4x", 1);
        return;
    }
    if (g_active_tab >= g_tab_count) g_active_tab = g_tab_count - 1;
    switch_to_tab(g_active_tab);
}

static void on_tab_btn_clicked(GtkButton *b, gpointer data) {
    (void)b;
    int idx = GPOINTER_TO_INT(data);
    switch_to_tab(idx);
}

static void on_tab_close_clicked(GtkButton *b, gpointer data) {
    (void)b;
    int idx = GPOINTER_TO_INT(data);
    close_tab_idx(idx);
}

static void refresh_ui(void) {
    if (!g_win) return;
    LinuxTab *lt = active_ltab();
    if (lt) {
        if (!gtk_widget_has_focus(g_url_entry)) {
            gtk_entry_set_text(GTK_ENTRY(g_url_entry), lt->core->url);
        }
        gtk_button_set_label(GTK_BUTTON(g_btn_mode), lt->full_mode ? "Mode: Web" : "Mode: 0.5MB");
        char st[256];
        snprintf(st, sizeof(st), "4x Browser v%s | %s | Shield: %s (%u blocked) | Lite RAM: %u KB / 512 KB",
                 APP_VERSION_A,
                 lt->full_mode ? "WebKit2GTK Ephemeral" : "0.5MB Lite Engine",
                 g_adblock_enabled ? "ON" : "OFF",
                 (unsigned)g_total_blocked,
                 (unsigned)(tab_mem_allocated(lt->core) / 1024U));
        gtk_label_set_text(GTK_LABEL(g_status_lbl), st);
    }
    gtk_button_set_label(GTK_BUTTON(g_btn_shield), g_adblock_enabled ? "Shield: ON" : "Shield: OFF");

    GList *children = gtk_container_get_children(GTK_CONTAINER(g_tab_box));
    for (GList *l = children; l != NULL; l = l->next) {
        gtk_widget_destroy(GTK_WIDGET(l->data));
    }
    g_list_free(children);

    for (int i = 0; i < g_tab_count; i++) {
        GtkWidget *hb = gtk_box_new(GTK_ORIENTATION_HORIZONTAL, 2);
        char lbl[36];
        const char *t = g_tabs[i]->core->title[0] ? g_tabs[i]->core->title : "New Tab";
        snprintf(lbl, sizeof(lbl), "%.24s", t);
        GtkWidget *b = gtk_button_new_with_label(lbl);
        if (i == g_active_tab) {
            gtk_style_context_add_class(gtk_widget_get_style_context(b), "suggested-action");
        }
        g_signal_connect(b, "clicked", G_CALLBACK(on_tab_btn_clicked), GINT_TO_POINTER(i));
        GtkWidget *xb = gtk_button_new_with_label("x");
        g_signal_connect(xb, "clicked", G_CALLBACK(on_tab_close_clicked), GINT_TO_POINTER(i));
        gtk_box_pack_start(GTK_BOX(hb), b, FALSE, FALSE, 0);
        gtk_box_pack_start(GTK_BOX(hb), xb, FALSE, FALSE, 0);
        gtk_box_pack_start(GTK_BOX(g_tab_box), hb, FALSE, FALSE, 2);
    }
    gtk_widget_show_all(g_tab_box);
}

static void navigate_active(const char *raw_input) {
    LinuxTab *lt = active_ltab();
    if (!lt || !raw_input) return;

    char url[512];
    const char *s = raw_input;
    while (*s == ' ') s++;
    if (!*s || strcmp(s, "about:4x") == 0 || strcmp(s, "4x://home") == 0) {
        if (lt->full_mode) {
            load_home_in_webview(lt);
        } else {
            x_lock(&g_tab_cs);
            html_render_home(lt->core, g_exe_size_bytes);
            x_unlock(&g_tab_cs);
            gtk_widget_queue_draw(lt->lite_da);
        }
        refresh_ui();
        return;
    }

    if (strstr(s, "://") != NULL) {
        x_strcpy(url, s, sizeof(url));
    } else if (strchr(s, '.') != NULL && strchr(s, ' ') == NULL) {
        snprintf(url, sizeof(url), "https://%s", s);
    } else {
        char q[384];
        size_t qi = 0;
        for (size_t i = 0; s[i] && qi + 4 < sizeof(q); i++) {
            if (s[i] == ' ') q[qi++] = '+';
            else q[qi++] = s[i];
        }
        q[qi] = '\0';
        snprintf(url, sizeof(url), "https://duckduckgo.com/?q=%s", q);
    }

    if (!url_is_safe_scheme(url) || url_is_local_host(url)) {
        x_lock(&g_tab_cs);
        html_render_blocked(lt->core, url, "Blocked unsafe scheme or local/private network access.");
        x_unlock(&g_tab_cs);
        if (!lt->full_mode) gtk_widget_queue_draw(lt->lite_da);
        refresh_ui();
        return;
    }

    if (g_adblock_enabled) adblock_clean_url(url);
    x_strcpy(lt->core->url, url, sizeof(lt->core->url));

    if (lt->full_mode) {
        webkit_web_view_load_uri(WEBKIT_WEB_VIEW(lt->wv), url);
    } else {
        x_lock(&g_tab_cs);
        lt->core->load_gen++;
        uint32_t gen = lt->core->load_gen;
        lt->core->loading = 1;
        x_unlock(&g_tab_cs);
        LoadRequest req;
        memset(&req, 0, sizeof(req));
        req.hwnd = g_win;
        req.tab = lt->core;
        req.gen = gen;
        x_strcpy(req.url, url, sizeof(req.url));
        req.adblock_enabled = g_adblock_enabled;
        req.push_history = 1;
        net_start_load(&req);
    }
    refresh_ui();
}

static void new_tab_and_load(const char *url, int full_mode) {
    if (g_tab_count >= MAX_TABS) return;
    LinuxTab *lt = (LinuxTab *)x_zalloc(sizeof(LinuxTab));
    if (!lt) return;
    lt->core = tab_create();
    if (!lt->core) { x_free(lt); return; }
    lt->full_mode = full_mode;

    lt->wv = webkit_web_view_new_with_context(g_ephemeral_ctx);
    WebKitSettings *st = webkit_web_view_get_settings(WEBKIT_WEB_VIEW(lt->wv));
    webkit_settings_set_enable_page_cache(st, FALSE);
    webkit_settings_set_enable_webgl(st, FALSE);
    webkit_settings_set_enable_media_stream(st, FALSE);
    apply_shield_to_webview(WEBKIT_WEB_VIEW(lt->wv));

    g_signal_connect(lt->wv, "decide-policy", G_CALLBACK(on_wv_decide_policy), lt);
    g_signal_connect(lt->wv, "permission-request", G_CALLBACK(on_wv_permission_request), lt);
    g_signal_connect(lt->wv, "load-changed", G_CALLBACK(on_wv_load_changed), lt);
    g_signal_connect(lt->wv, "notify::title", G_CALLBACK(on_wv_title_changed), lt);

    lt->lite_da = gtk_drawing_area_new();
    gtk_widget_add_events(lt->lite_da, GDK_SCROLL_MASK | GDK_SMOOTH_SCROLL_MASK);
    g_signal_connect(lt->lite_da, "draw", G_CALLBACK(on_lite_draw), lt);
    g_signal_connect(lt->lite_da, "scroll-event", G_CALLBACK(on_lite_scroll), lt);

    lt->lite_scroll = gtk_scrolled_window_new(NULL, NULL);
    gtk_container_add(GTK_CONTAINER(lt->lite_scroll), lt->lite_da);

    gtk_stack_add_named(GTK_STACK(g_stack), lt->wv, NULL);
    gtk_stack_add_named(GTK_STACK(g_stack), lt->lite_scroll, NULL);
    gtk_widget_show_all(g_stack);

    g_tabs[g_tab_count] = lt;
    int idx = g_tab_count++;
    switch_to_tab(idx);
    navigate_active(url ? url : "about:4x");
}

static gboolean draw_logo_cb(GtkWidget *w, cairo_t *cr, gpointer data) {
    (void)w; (void)data;
    cairo_set_source_rgba(cr, 0.055, 0.071, 0.110, 0.92);
    cairo_rectangle(cr, 2, 2, 24, 24);
    cairo_fill(cr);

    cairo_set_source_rgba(cr, 1.0, 1.0, 1.0, 0.22);
    cairo_set_line_width(cr, 1.0);
    cairo_rectangle(cr, 2.5, 2.5, 23, 23);
    cairo_stroke(cr);

    cairo_select_font_face(cr, "Sans", CAIRO_FONT_SLANT_NORMAL, CAIRO_FONT_WEIGHT_BOLD);
    cairo_set_font_size(cr, 11.5);
    cairo_set_source_rgb(cr, 0.96, 0.97, 0.99);
    cairo_move_to(cr, 5.5, 18.5);
    cairo_show_text(cr, "4");
    cairo_set_source_rgb(cr, 0.49, 0.83, 0.99);
    cairo_move_to(cr, 14.0, 18.5);
    cairo_show_text(cr, "x");
    return FALSE;
}

static void on_back(GtkButton *b, gpointer d) {
    (void)b; (void)d;
    LinuxTab *lt = active_ltab();
    if (lt && lt->full_mode && webkit_web_view_can_go_back(WEBKIT_WEB_VIEW(lt->wv))) {
        webkit_web_view_go_back(WEBKIT_WEB_VIEW(lt->wv));
    }
}
static void on_fwd(GtkButton *b, gpointer d) {
    (void)b; (void)d;
    LinuxTab *lt = active_ltab();
    if (lt && lt->full_mode && webkit_web_view_can_go_forward(WEBKIT_WEB_VIEW(lt->wv))) {
        webkit_web_view_go_forward(WEBKIT_WEB_VIEW(lt->wv));
    }
}
static void on_reload(GtkButton *b, gpointer d) {
    (void)b; (void)d;
    LinuxTab *lt = active_ltab();
    if (lt && lt->full_mode) webkit_web_view_reload(WEBKIT_WEB_VIEW(lt->wv));
    else if (lt) navigate_active(lt->core->url);
}
static void on_home(GtkButton *b, gpointer d) {
    (void)b; (void)d;
    navigate_active("about:4x");
}
static void on_new_tab(GtkButton *b, gpointer d) {
    (void)b; (void)d;
    new_tab_and_load("about:4x", 1);
}
static void on_url_activate(GtkEntry *e, gpointer d) {
    (void)d;
    navigate_active(gtk_entry_get_text(e));
}
static void on_toggle_mode(GtkButton *b, gpointer d) {
    (void)b; (void)d;
    LinuxTab *lt = active_ltab();
    if (!lt) return;
    lt->full_mode = !lt->full_mode;
    switch_to_tab(g_active_tab);
    navigate_active(lt->core->url);
}
static void on_toggle_shield(GtkButton *b, gpointer d) {
    (void)b; (void)d;
    g_adblock_enabled = !g_adblock_enabled;
    for (int i = 0; i < g_tab_count; i++) {
        apply_shield_to_webview(WEBKIT_WEB_VIEW(g_tabs[i]->wv));
    }
    refresh_ui();
}
static void on_wipe(GtkButton *b, gpointer d) {
    (void)b; (void)d;
    vault_lock();
    while (g_tab_count > 0) {
        LinuxTab *lt = g_tabs[g_tab_count - 1];
        tab_destroy(lt->core);
        gtk_container_remove(GTK_CONTAINER(g_stack), lt->wv);
        gtk_container_remove(GTK_CONTAINER(g_stack), lt->lite_scroll);
        x_free(lt);
        g_tab_count--;
    }
    g_active_tab = -1;
    g_total_blocked = 0;
    init_ephemeral_context();
    new_tab_and_load("about:4x", 1);
}

static gboolean clear_clip_cb(gpointer data) {
    (void)data;
    GtkClipboard *cb = gtk_clipboard_get(GDK_SELECTION_CLIPBOARD);
    gtk_clipboard_set_text(cb, "", 0);
    g_clip_timer = 0;
    return G_SOURCE_REMOVE;
}

typedef struct {
    GtkWidget *lb;
    GtkWidget *e_site;
    GtkWidget *e_user;
    GtkWidget *e_pass;
} VaultDlgCtx;

static void refresh_vault_list(GtkWidget *lb) {
    GList *children = gtk_container_get_children(GTK_CONTAINER(lb));
    for (GList *l = children; l != NULL; l = l->next) gtk_widget_destroy(GTK_WIDGET(l->data));
    g_list_free(children);
    for (int i = 0; i < vault_count(); i++) {
        const VaultEntry *e = vault_get(i);
        if (!e) continue;
        char row_txt[200];
        snprintf(row_txt, sizeof(row_txt), "%s  (%s)", e->site, e->user);
        gtk_list_box_insert(GTK_LIST_BOX(lb), gtk_label_new(row_txt), -1);
    }
    gtk_widget_show_all(lb);
}

static void on_vault_gen(GtkButton *b, gpointer data) {
    (void)b;
    VaultDlgCtx *ctx = (VaultDlgCtx *)data;
    char pw[32];
    vault_gen_password(pw, sizeof(pw));
    gtk_entry_set_text(GTK_ENTRY(ctx->e_pass), pw);
}

static void on_vault_add(GtkButton *b, gpointer data) {
    (void)b;
    VaultDlgCtx *ctx = (VaultDlgCtx *)data;
    const char *site = gtk_entry_get_text(GTK_ENTRY(ctx->e_site));
    const char *user = gtk_entry_get_text(GTK_ENTRY(ctx->e_user));
    const char *pass = gtk_entry_get_text(GTK_ENTRY(ctx->e_pass));
    if (site && site[0] && pass && pass[0]) {
        if (vault_set_entry(-1, site, user ? user : "", pass)) {
            vault_save();
            refresh_vault_list(ctx->lb);
        }
    }
}

static void on_vault_copy(GtkButton *b, gpointer data) {
    (void)b;
    VaultDlgCtx *ctx = (VaultDlgCtx *)data;
    GtkListBoxRow *row = gtk_list_box_get_selected_row(GTK_LIST_BOX(ctx->lb));
    if (!row) return;
    int idx = gtk_list_box_row_get_index(row);
    const VaultEntry *e = vault_get(idx);
    if (!e) return;
    GtkClipboard *cb = gtk_clipboard_get(GDK_SELECTION_CLIPBOARD);
    gtk_clipboard_set_text(cb, e->pass, -1);
    if (g_clip_timer) g_source_remove(g_clip_timer);
    g_clip_timer = g_timeout_add_seconds(20, clear_clip_cb, NULL);
}

static void on_vault(GtkButton *b, gpointer d) {
    (void)b; (void)d;
    if (!vault_exists() || !vault_is_unlocked()) {
        int first_run = !vault_exists();
        GtkWidget *dlg = gtk_dialog_new_with_buttons(
            first_run ? "4x Vault - Set Master Password" : "4x Vault - Unlock",
            GTK_WINDOW(g_win), GTK_DIALOG_MODAL,
            "Cancel", GTK_RESPONSE_CANCEL,
            first_run ? "Create Vault" : "Unlock", GTK_RESPONSE_ACCEPT,
            NULL
        );
        GtkWidget *ca = gtk_dialog_get_content_area(GTK_DIALOG(dlg));
        GtkWidget *lbl = gtk_label_new(first_run
            ? "Create a Master Password (min 8 chars, AES-256-GCM + PBKDF2-SHA256):"
            : "Enter Master Password to unlock 4x Safe Vault:");
        GtkWidget *p1 = gtk_entry_new();
        gtk_entry_set_visibility(GTK_ENTRY(p1), FALSE);
        GtkWidget *p2 = gtk_entry_new();
        gtk_entry_set_visibility(GTK_ENTRY(p2), FALSE);
        gtk_box_pack_start(GTK_BOX(ca), lbl, FALSE, FALSE, 6);
        gtk_box_pack_start(GTK_BOX(ca), p1, FALSE, FALSE, 4);
        if (first_run) gtk_box_pack_start(GTK_BOX(ca), p2, FALSE, FALSE, 4);
        gtk_widget_show_all(dlg);

        if (gtk_dialog_run(GTK_DIALOG(dlg)) == GTK_RESPONSE_ACCEPT) {
            const char *s1 = gtk_entry_get_text(GTK_ENTRY(p1));
            const char *s2 = gtk_entry_get_text(GTK_ENTRY(p2));
            if (first_run) {
                if (strcmp(s1, s2) == 0 && strlen(s1) >= 8) {
                    vault_create(s1);
                }
            } else {
                vault_unlock(s1);
            }
        }
        gtk_widget_destroy(dlg);
        if (!vault_is_unlocked()) return;
    }

    GtkWidget *dlg = gtk_dialog_new_with_buttons(
        "4x Safe Password Vault (AES-256-GCM)",
        GTK_WINDOW(g_win), GTK_DIALOG_MODAL,
        "Lock & Close", GTK_RESPONSE_CLOSE, NULL
    );
    gtk_window_set_default_size(GTK_WINDOW(dlg), 480, 360);
    GtkWidget *ca = gtk_dialog_get_content_area(GTK_DIALOG(dlg));
    GtkWidget *lb = gtk_list_box_new();
    refresh_vault_list(lb);

    GtkWidget *e_site = gtk_entry_new(); gtk_entry_set_placeholder_text(GTK_ENTRY(e_site), "Site (e.g. github.com)");
    GtkWidget *e_user = gtk_entry_new(); gtk_entry_set_placeholder_text(GTK_ENTRY(e_user), "Username / Email");
    GtkWidget *e_pass = gtk_entry_new(); gtk_entry_set_placeholder_text(GTK_ENTRY(e_pass), "Password");
    GtkWidget *b_gen = gtk_button_new_with_label("Gen 20c");
    GtkWidget *b_add = gtk_button_new_with_label("Save Entry");
    GtkWidget *b_cp  = gtk_button_new_with_label("Copy Selected Password (20s clear)");

    VaultDlgCtx ctx = { lb, e_site, e_user, e_pass };
    g_signal_connect(b_gen, "clicked", G_CALLBACK(on_vault_gen), &ctx);
    g_signal_connect(b_add, "clicked", G_CALLBACK(on_vault_add), &ctx);
    g_signal_connect(b_cp,  "clicked", G_CALLBACK(on_vault_copy), &ctx);

    gtk_box_pack_start(GTK_BOX(ca), lb, TRUE, TRUE, 4);
    gtk_box_pack_start(GTK_BOX(ca), e_site, FALSE, FALSE, 2);
    gtk_box_pack_start(GTK_BOX(ca), e_user, FALSE, FALSE, 2);
    gtk_box_pack_start(GTK_BOX(ca), e_pass, FALSE, FALSE, 2);
    gtk_box_pack_start(GTK_BOX(ca), b_gen, FALSE, FALSE, 2);
    gtk_box_pack_start(GTK_BOX(ca), b_add, FALSE, FALSE, 2);
    gtk_box_pack_start(GTK_BOX(ca), b_cp, FALSE, FALSE, 2);
    gtk_widget_show_all(dlg);

    while (1) {
        gint resp = gtk_dialog_run(GTK_DIALOG(dlg));
        if (resp == GTK_RESPONSE_CLOSE || resp == GTK_RESPONSE_DELETE_EVENT) break;
    }
    gtk_widget_destroy(dlg);
}

int main(int argc, char **argv) {
    struct stat st;
    if (argv[0] && stat(argv[0], &st) == 0) {
        g_exe_size_bytes = (uint64_t)st.st_size;
    }

    x_lock_init(&g_tab_cs);
    net_init();
    gtk_init(&argc, &argv);
    init_ephemeral_context();

    g_win = gtk_window_new(GTK_WINDOW_TOPLEVEL);
    gtk_window_set_title(GTK_WINDOW(g_win), "4x Browser");
    gtk_window_set_default_size(GTK_WINDOW(g_win), 1180, 760);
    g_signal_connect(g_win, "destroy", G_CALLBACK(gtk_main_quit), NULL);

    GdkScreen *scr = gtk_widget_get_screen(g_win);
    GdkVisual *vis = scr ? gdk_screen_get_rgba_visual(scr) : NULL;
    if (vis) gtk_widget_set_visual(g_win, vis);

    GtkCssProvider *css = gtk_css_provider_new();
    gtk_css_provider_load_from_data(css,
        "window { background-color: rgba(14, 18, 28, 0.86); color: #F1F5F9; }\n"
        "button { background: rgba(255,255,255,0.06); color: #E2E8F0; border: 1px solid rgba(255,255,255,0.12); border-radius: 10px; padding: 3px 9px; }\n"
        "button:hover { background: rgba(255,255,255,0.14); }\n"
        "button.suggested-action { background: rgba(125,211,252,0.22); border-color: rgba(125,211,252,0.42); }\n"
        "entry { background: rgba(255,255,255,0.07); color: #F8FAFC; border: 1px solid rgba(255,255,255,0.14); border-radius: 14px; padding: 4px 12px; }\n"
        "label { color: rgba(226,232,240,0.68); font-size: 11px; }\n",
        -1, NULL);
    gtk_style_context_add_provider_for_screen(scr, GTK_STYLE_PROVIDER(css), GTK_STYLE_PROVIDER_PRIORITY_APPLICATION);
    g_object_unref(css);

    GtkWidget *vbox = gtk_box_new(GTK_ORIENTATION_VERTICAL, 0);
    gtk_container_add(GTK_CONTAINER(g_win), vbox);

    g_tab_box = gtk_box_new(GTK_ORIENTATION_HORIZONTAL, 2);
    gtk_box_pack_start(GTK_BOX(vbox), g_tab_box, FALSE, FALSE, 2);

    GtkWidget *tb = gtk_box_new(GTK_ORIENTATION_HORIZONTAL, 4);
    GtkWidget *logo = gtk_drawing_area_new();
    gtk_widget_set_size_request(logo, 28, 28);
    g_signal_connect(logo, "draw", G_CALLBACK(draw_logo_cb), NULL);

    GtkWidget *b_back = gtk_button_new_with_label("<");
    GtkWidget *b_fwd  = gtk_button_new_with_label(">");
    GtkWidget *b_rel  = gtk_button_new_with_label("R");
    GtkWidget *b_home = gtk_button_new_with_label("Home");
    GtkWidget *b_new  = gtk_button_new_with_label("+");
    g_url_entry = gtk_entry_new();
    g_btn_mode   = gtk_button_new_with_label("Mode: Web");
    g_btn_shield = gtk_button_new_with_label("Shield: ON");
    GtkWidget *b_vault = gtk_button_new_with_label("Vault");
    GtkWidget *b_wipe  = gtk_button_new_with_label("Wipe");

    g_signal_connect(b_back, "clicked", G_CALLBACK(on_back), NULL);
    g_signal_connect(b_fwd,  "clicked", G_CALLBACK(on_fwd), NULL);
    g_signal_connect(b_rel,  "clicked", G_CALLBACK(on_reload), NULL);
    g_signal_connect(b_home, "clicked", G_CALLBACK(on_home), NULL);
    g_signal_connect(b_new,  "clicked", G_CALLBACK(on_new_tab), NULL);
    g_signal_connect(g_url_entry, "activate", G_CALLBACK(on_url_activate), NULL);
    g_signal_connect(g_btn_mode,   "clicked", G_CALLBACK(on_toggle_mode), NULL);
    g_signal_connect(g_btn_shield, "clicked", G_CALLBACK(on_toggle_shield), NULL);
    g_signal_connect(b_vault, "clicked", G_CALLBACK(on_vault), NULL);
    g_signal_connect(b_wipe,  "clicked", G_CALLBACK(on_wipe), NULL);

    gtk_box_pack_start(GTK_BOX(tb), logo, FALSE, FALSE, 4);
    gtk_box_pack_start(GTK_BOX(tb), b_back, FALSE, FALSE, 0);
    gtk_box_pack_start(GTK_BOX(tb), b_fwd, FALSE, FALSE, 0);
    gtk_box_pack_start(GTK_BOX(tb), b_rel, FALSE, FALSE, 0);
    gtk_box_pack_start(GTK_BOX(tb), b_home, FALSE, FALSE, 0);
    gtk_box_pack_start(GTK_BOX(tb), b_new, FALSE, FALSE, 0);
    gtk_box_pack_start(GTK_BOX(tb), g_url_entry, TRUE, TRUE, 4);
    gtk_box_pack_start(GTK_BOX(tb), g_btn_mode, FALSE, FALSE, 0);
    gtk_box_pack_start(GTK_BOX(tb), g_btn_shield, FALSE, FALSE, 0);
    gtk_box_pack_start(GTK_BOX(tb), b_vault, FALSE, FALSE, 0);
    gtk_box_pack_start(GTK_BOX(tb), b_wipe, FALSE, FALSE, 0);
    gtk_box_pack_start(GTK_BOX(vbox), tb, FALSE, FALSE, 4);

    g_stack = gtk_stack_new();
    gtk_box_pack_start(GTK_BOX(vbox), g_stack, TRUE, TRUE, 0);

    g_status_lbl = gtk_label_new("");
    gtk_widget_set_halign(g_status_lbl, GTK_ALIGN_START);
    gtk_box_pack_start(GTK_BOX(vbox), g_status_lbl, FALSE, FALSE, 4);

    gtk_widget_show_all(g_win);
    new_tab_and_load("about:4x", 1);

    gtk_main();

    if (g_clip_timer) g_source_remove(g_clip_timer);
    vault_lock();
    if (g_ephemeral_ctx) g_object_unref(g_ephemeral_ctx);
    net_shutdown();
    x_lock_destroy(&g_tab_cs);
    return 0;
}
