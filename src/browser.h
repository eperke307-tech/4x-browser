#ifndef BROWSER_H
#define BROWSER_H

#include <stdint.h>
#include <stddef.h>
#include <string.h>

#ifdef _WIN32
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#ifndef UNICODE
#define UNICODE
#endif
#ifndef _UNICODE
#define _UNICODE
#endif
#include <windows.h>

typedef CRITICAL_SECTION XMutex;
typedef HWND             XWnd;
#define x_lock_init(m)   InitializeCriticalSection(m)
#define x_lock_destroy(m) DeleteCriticalSection(m)
#define x_lock(m)        EnterCriticalSection(m)
#define x_unlock(m)      LeaveCriticalSection(m)
#define x_stricmp        _stricmp
#define x_strnicmp       _strnicmp
#define x_strcpy(d,s,n)  lstrcpynA((d),(s),(int)(n))
#define x_alloc(n)       HeapAlloc(GetProcessHeap(), 0, (n))
#define x_zalloc(n)      HeapAlloc(GetProcessHeap(), HEAP_ZERO_MEMORY, (n))
#define x_realloc(p,n)   HeapReAlloc(GetProcessHeap(), 0, (p), (n))
#define x_free(p)        HeapFree(GetProcessHeap(), 0, (p))
#define x_secure_zero(p,n) SecureZeroMemory((p),(n))
#else
#include <stdlib.h>
#include <strings.h>
#include <pthread.h>

typedef pthread_mutex_t  XMutex;
typedef void            *XWnd;
#define x_lock_init(m)   pthread_mutex_init((m), NULL)
#define x_lock_destroy(m) pthread_mutex_destroy(m)
#define x_lock(m)        pthread_mutex_lock(m)
#define x_unlock(m)      pthread_mutex_unlock(m)
#define x_stricmp        strcasecmp
#define x_strnicmp       strncasecmp
#define x_alloc(n)       malloc(n)
#define x_zalloc(n)      calloc(1, (n))
#define x_realloc(p,n)   realloc((p), (n))
#define x_free(p)        free(p)
static inline void x_strcpy(char *dst, const char *src, size_t n) {
    if (!dst || !n) return;
    if (!src) { dst[0] = '\0'; return; }
    size_t i = 0;
    while (i + 1 < n && src[i]) { dst[i] = src[i]; i++; }
    dst[i] = '\0';
}
static inline void x_secure_zero(void *p, size_t n) {
    volatile uint8_t *vp = (volatile uint8_t *)p;
    while (n--) *vp++ = 0;
}
#endif

#define APP_NAME_A          "4x Browser"
#define APP_NAME_W          L"4x Browser"
#define APP_VERSION_A       "3.0.0"
#define HOME_URL            "about:4x"
#define IDI_APP_ICON        1

/* Hard per-tab RAM limit for 0.5 MB Lite Mode: strictly 512 KB = 524,288 bytes */
#define TAB_MAX_MEM_BYTES   (512U * 1024U)
#define TAB_STREAM_HARD_CAP (384U * 1024U)
#define TAB_MAX_HISTORY     12
#define TAB_HIST_URL_LEN    384
#define TAB_MAX_INPUTS      8
#define TAB_MAX_TABS        24

typedef enum {
    TAB_MODE_WEB  = 0,  /* Full Chromium/WebView2 engine (YouTube & all modern sites) */
    TAB_MODE_LITE = 1   /* Native C ultra-low-RAM engine (strictly <= 0.5 MB per tab) */
} TabMode;

/* Stream bytecode opcodes (control bytes 0x01..0x04 never appear in text) */
#define OP_STYLE            0x01
#define OP_LINK_START       0x02 /* followed by uint16_t url_len + url bytes */
#define OP_LINK_END         0x03
#define OP_INPUT            0x04 /* followed by uint8_t input_idx */

typedef enum {
    STY_NORMAL = 0,
    STY_H1     = 1,
    STY_H2     = 2,
    STY_H3     = 3,
    STY_BOLD   = 4,
    STY_ITALIC = 5,
    STY_CODE   = 6,
    STY_QUOTE  = 7,
    STY_DIM    = 8,
    STY_HR     = 9
} TextStyle;

#define LINE_FLAG_HR        0x01
#define LINE_FLAG_BULLET    0x02
#define LINE_FLAG_QUOTE     0x04
#define LINE_FLAG_CODE      0x08
#define LINE_FLAG_CENTER    0x10

typedef struct {
    uint32_t start_off;
    uint32_t end_off;
    uint32_t active_link_off;
    uint32_t y_px;
    uint8_t  base_style;
    uint8_t  line_style;
    uint8_t  height_px;
    uint8_t  flags;
} PageLine;

typedef struct {
    char    action[256];
    char    param_name[64];
    char    value[192];
    char    label[64];
    uint8_t is_post;
} TabInput;

typedef struct Wv2Tab Wv2Tab;

typedef struct {
    uint8_t  mode; /* TabMode */
    char     url[512];
    char     title[128];
    char     status[128];

    /* 0.5 MB Lite mode state */
    char     history[TAB_MAX_HISTORY][TAB_HIST_URL_LEN];
    int      hist_scroll[TAB_MAX_HISTORY];
    int      hist_count;
    int      hist_pos;

    TabInput inputs[TAB_MAX_INPUTS];
    int      input_count;

    uint8_t *stream;
    uint32_t stream_len;
    uint32_t stream_cap;

    PageLine *lines;
    uint32_t line_count;
    uint32_t line_cap;

    uint32_t content_height;
    int32_t  scroll_y;

    uint32_t blocked_count;
    uint32_t raw_bytes_read;
    uint8_t  truncated;
    uint8_t  loading;
    uint32_t load_gen;
    int      laid_out_width;

    /* WebView2 mode state */
    Wv2Tab  *wv;
    uint8_t  wv_can_back;
    uint8_t  wv_can_fwd;
    uint8_t  wv_fullscreen;
} Tab;

typedef struct {
    Tab     *tab;
    char     base_url[512];
    int      adblock_enabled;

    int      state;
    int      skip_depth;
    char     skip_tag[16];

    char     tag_buf[32];
    int      tag_len;
    int      tag_closing;

    char     attr_name[32];
    int      attr_name_len;
    char     attr_val[512];
    int      attr_val_len;
    char     attr_quote;

    char     cur_href[512];
    char     cur_id[128];
    char     cur_class[256];
    char     cur_alt[128];
    char     cur_type[32];
    char     cur_name[64];
    char     cur_val[192];
    char     cur_placeholder[64];
    char     cur_action[256];
    int      cur_width;
    int      cur_height;
    int      cur_method_post;

    char     form_action[256];
    int      form_is_post;
    int      in_form;

    int      in_title;
    int      title_len;
    int      in_pre;
    int      in_link;
    int      in_button;
    int      list_depth;
    int      quote_depth;
    int      heading_level;

    int      pending_space;
    int      newlines;
    uint8_t  cur_style;
    int      is_utf8;

    char     ent_buf[16];
    int      ent_len;

    char     comment_tail[4];
} HtmlParser;

/* tab.c */
Tab     *tab_create(void);
void     tab_destroy(Tab *t);
void     tab_reset_document(Tab *t);
uint32_t tab_mem_used(const Tab *t);
uint32_t tab_mem_allocated(const Tab *t);
int      tab_stream_append(Tab *t, const void *data, uint32_t len);
int      tab_stream_putc(Tab *t, uint8_t ch);
int      tab_stream_set_style(Tab *t, TextStyle sty);
int      tab_stream_begin_link(Tab *t, const char *url);
int      tab_stream_end_link(Tab *t);
int      tab_stream_add_input(Tab *t, const TabInput *inp);
PageLine *tab_push_line(Tab *t);
void     tab_history_push(Tab *t, const char *url);

/* adblock.c */
uint32_t adblock_rule_count(void);
int      adblock_is_blocked_host(const char *host);
int      adblock_is_blocked_url(const char *url);
int      adblock_clean_url(char *url);
int      adblock_is_cosmetic_ad(const char *attr_val);

/* html.c */
void     html_parse_begin(HtmlParser *hp, Tab *t, const char *base_url, int adblock_enabled, int is_utf8);
void     html_parse_feed(HtmlParser *hp, const char *chunk, uint32_t len);
void     html_parse_end(HtmlParser *hp);
void     html_render_home(Tab *t, uint64_t exe_size_bytes);
void     html_render_blocked(Tab *t, const char *url, const char *reason);
void     html_render_error(Tab *t, const char *url, const char *msg);
int      url_is_safe_scheme(const char *url);
int      url_is_local_host(const char *host);
void     url_resolve(const char *base, const char *rel, char *out, size_t out_sz);

/* net.c */
typedef struct {
    XWnd     hwnd;
    Tab     *tab;
    uint32_t gen;
    char     url[512];
    char     post_data[512];
    int      is_post;
    int      adblock_enabled;
    int      bypass_block_once;
    uint8_t  push_history;
} LoadRequest;

void     net_init(void);
void     net_shutdown(void);
int      net_start_load(const LoadRequest *req);

/* wv2.c (Windows) / native WebKit callbacks */
#ifdef _WIN32
void     wv2_init(HWND hwnd);
void     wv2_shutdown(void);
int      wv2_is_ready(void);
int      wv2_is_unavailable(void);
void     wv2_attach_tab(Tab *t, HWND parent, RECT bounds);
void     wv2_detach_tab(Tab *t);
void     wv2_set_visible(Tab *t, int visible);
void     wv2_set_bounds(Tab *t, RECT bounds);
void     wv2_navigate(Tab *t, const char *url);
void     wv2_go_back(Tab *t);
void     wv2_go_forward(Tab *t);
void     wv2_reload(Tab *t);
void     wv2_stop(Tab *t);
void     wv2_focus(Tab *t);
void     wv2_clear_browsing_data(void);
#endif

/* vault.c */
#define VAULT_MAX_ENTRIES   64
#define VAULT_MIN_PW_LEN    8

typedef struct {
    char site[96];
    char user[96];
    char pass[96];
} VaultEntry;

void     vault_get_default_path(char *out, size_t out_chars);
int      vault_exists_at(const char *path);
int      vault_exists(void);
int      vault_is_unlocked(void);
int      vault_create_at(const char *path, const char *master_pw);
int      vault_create(const char *master_pw);
int      vault_unlock_at(const char *path, const char *master_pw);
int      vault_unlock(const char *master_pw);
int      vault_save_at(const char *path);
int      vault_save(void);
void     vault_lock(void);
int      vault_count(void);
const VaultEntry *vault_get(int idx);
int      vault_set_entry(int idx, const char *site, const char *user, const char *pass);
int      vault_delete_entry(int idx);
void     vault_gen_password(char *out, size_t out_sz);

/* Shared UI callbacks */
extern XMutex   g_tab_cs;
extern int      g_adblock_enabled;
extern int      g_dark_mode;
extern uint64_t g_exe_size_bytes;

int      app_tab_is_alive(const Tab *t, uint32_t gen);
void     app_on_load_complete(XWnd wnd, uint32_t gen, Tab *t);
#ifdef _WIN32
void     app_on_wv2_ready(void);
void     app_on_wv2_tab_updated(Tab *t, int nav_changed);
void     app_on_wv2_new_tab(const char *url);
void     app_on_wv2_fullscreen(Tab *t, int is_fs);

#define WM_APP_LOAD_COMPLETE   (WM_APP + 1)
#define WM_APP_LOAD_PROGRESS   (WM_APP + 2)
#define WM_APP_FIRST_RUN_VAULT (WM_APP + 3)
#endif

#endif /* BROWSER_H */
