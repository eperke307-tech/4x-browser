#include "browser.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#define ID_URL_EDIT     101
#define ID_INLINE_EDIT  102

typedef enum {
    FNT_UI = 0,
    FNT_UI_BOLD,
    FNT_BODY,
    FNT_BOLD,
    FNT_ITALIC,
    FNT_H1,
    FNT_H2,
    FNT_H3,
    FNT_CODE,
    FNT_LINK,
    FNT_COUNT
} FontId;

typedef struct {
    RECT     rc;
    uint32_t link_off;
} VisLink;

typedef struct {
    RECT rc;
    int  input_idx;
} VisInput;

typedef enum {
    HIT_NONE = 0,
    HIT_LOGO,
    HIT_TAB,
    HIT_TAB_CLOSE,
    HIT_TAB_NEW,
    HIT_BACK,
    HIT_FWD,
    HIT_RELOAD,
    HIT_HOME,
    HIT_MODE,
    HIT_ADBLOCK,
    HIT_THEME,
    HIT_LINK,
    HIT_INPUT
} HitKind;

typedef struct {
    HitKind  kind;
    int      index;
    uint32_t link_off;
} HitResult;

CRITICAL_SECTION g_tab_cs;

int      g_adblock_enabled = 1;
int      g_dark_mode = 1;
uint64_t g_exe_size_bytes = 0;

static Tab     *g_tabs[TAB_MAX_TABS];
static int      g_tab_count = 0;
static int      g_active_tab = 0;

static HWND     g_hwnd = NULL;
static HWND     g_url_edit = NULL;
static HWND     g_inline_edit = NULL;
static WNDPROC  g_orig_url_proc = NULL;
static WNDPROC  g_orig_inline_proc = NULL;
static int      g_active_input_idx = -1;

static HFONT    g_fonts[FNT_COUNT];
static int      g_font_h[FNT_COUNT];
static int      g_ascii_w[FNT_COUNT][128];
static float    g_dpi_scale = 1.0f;

static HDC      g_memdc = NULL;
static HBITMAP  g_membmp = NULL;
static HBITMAP  g_oldbmp = NULL;
static int      g_mem_w = 0;
static int      g_mem_h = 0;

static HBRUSH   g_url_bg_brush = NULL;
static HCURSOR  g_cur_arrow = NULL;
static HCURSOR  g_cur_hand = NULL;

static RECT     g_rc_logo, g_rc_back, g_rc_fwd, g_rc_reload, g_rc_home;
static RECT     g_rc_mode, g_rc_adblock, g_rc_theme;
static RECT     g_rc_tab[TAB_MAX_TABS], g_rc_tab_close[TAB_MAX_TABS], g_rc_tab_new;
static RECT     g_rc_view, g_rc_status;

static VisLink  g_vis_links[512];
static int      g_vis_link_count = 0;
static VisInput g_vis_inputs[TAB_MAX_INPUTS];
static int      g_vis_input_count = 0;

static HitResult g_hover = { HIT_NONE, 0, 0xFFFFFFFFU };
static char      g_hover_url[512] = {0};

static int             g_is_fullscreen = 0;
static WINDOWPLACEMENT g_prev_wp = {0};
static LONG_PTR        g_prev_style = 0;

static int S(int px) {
    int v = (int)(px * g_dpi_scale + 0.5f);
    return v < 1 ? 1 : v;
}

int app_tab_is_alive(const Tab *t, uint32_t gen) {
    if (!t) return 0;
    for (int i = 0; i < g_tab_count; i++) {
        if (g_tabs[i] == t && t->load_gen == gen) return 1;
    }
    return 0;
}

static Tab *active_tab(void) {
    if (g_active_tab >= 0 && g_active_tab < g_tab_count) {
        return g_tabs[g_active_tab];
    }
    return NULL;
}

typedef struct {
    COLORREF bg;
    COLORREF chrome;
    COLORREF tab_active;
    COLORREF tab_idle;
    COLORREF border;
    COLORREF text;
    COLORREF heading;
    COLORREF dim;
    COLORREF link;
    COLORREF link_hover;
    COLORREF code_bg;
    COLORREF code_fg;
    COLORREF badge_on;
    COLORREF badge_off;
    COLORREF mode_web;
    COLORREF mode_lite;
    COLORREF btn_hover;
    COLORREF input_bg;
} Palette;

static Palette get_palette(void) {
    if (g_dark_mode) {
        Palette p = {
            RGB(13, 17, 23),    /* bg */
            RGB(22, 27, 34),    /* chrome */
            RGB(33, 38, 45),    /* tab_active */
            RGB(22, 27, 34),    /* tab_idle */
            RGB(48, 54, 61),    /* border */
            RGB(230, 237, 243), /* text */
            RGB(255, 255, 255), /* heading */
            RGB(139, 148, 158), /* dim */
            RGB(88, 166, 255),  /* link */
            RGB(121, 192, 255), /* link_hover */
            RGB(24, 30, 38),    /* code_bg */
            RGB(126, 231, 135), /* code_fg */
            RGB(35, 134, 54),   /* badge_on */
            RGB(158, 106, 3),   /* badge_off */
            RGB(56, 114, 210),  /* mode_web */
            RGB(31, 128, 128),  /* mode_lite */
            RGB(48, 54, 61),    /* btn_hover */
            RGB(13, 17, 23)     /* input_bg */
        };
        return p;
    } else {
        Palette p = {
            RGB(255, 255, 255), /* bg */
            RGB(243, 246, 249), /* chrome */
            RGB(255, 255, 255), /* tab_active */
            RGB(232, 236, 241), /* tab_idle */
            RGB(208, 215, 222), /* border */
            RGB(31, 35, 40),    /* text */
            RGB(15, 20, 25),    /* heading */
            RGB(101, 109, 118), /* dim */
            RGB(9, 105, 218),   /* link */
            RGB(5, 80, 174),    /* link_hover */
            RGB(246, 248, 250), /* code_bg */
            RGB(17, 99, 41),    /* code_fg */
            RGB(26, 127, 55),   /* badge_on */
            RGB(154, 103, 0),   /* badge_off */
            RGB(9, 105, 218),   /* mode_web */
            RGB(13, 148, 136),  /* mode_lite */
            RGB(220, 226, 232), /* btn_hover */
            RGB(255, 255, 255)  /* input_bg */
        };
        return p;
    }
}

static void init_fonts(HWND hwnd) {
    HDC hdc = GetDC(hwnd);
    int dpi = GetDeviceCaps(hdc, LOGPIXELSY);
    if (dpi <= 0) dpi = 96;
    g_dpi_scale = (float)dpi / 96.0f;

    struct { const WCHAR *face; int pt; int weight; BYTE italic; BYTE underline; } spec[FNT_COUNT] = {
        { L"Segoe UI", 13, FW_NORMAL, 0, 0 },
        { L"Segoe UI", 13, FW_SEMIBOLD, 0, 0 },
        { L"Segoe UI", 15, FW_NORMAL, 0, 0 },
        { L"Segoe UI", 15, FW_BOLD, 0, 0 },
        { L"Segoe UI", 15, FW_NORMAL, 1, 0 },
        { L"Segoe UI", 24, FW_BOLD, 0, 0 },
        { L"Segoe UI", 19, FW_BOLD, 0, 0 },
        { L"Segoe UI", 16, FW_BOLD, 0, 0 },
        { L"Consolas", 14, FW_NORMAL, 0, 0 },
        { L"Segoe UI", 15, FW_NORMAL, 0, 1 }
    };

    for (int f = 0; f < FNT_COUNT; f++) {
        if (g_fonts[f]) DeleteObject(g_fonts[f]);
        g_fonts[f] = CreateFontW(
            -S(spec[f].pt), 0, 0, 0, spec[f].weight,
            spec[f].italic, spec[f].underline, 0,
            DEFAULT_CHARSET, OUT_DEFAULT_PRECIS, CLIP_DEFAULT_PRECIS,
            CLEARTYPE_QUALITY, DEFAULT_PITCH | FF_DONTCARE, spec[f].face
        );
        HFONT old = (HFONT)SelectObject(hdc, g_fonts[f]);
        TEXTMETRICW tm;
        GetTextMetricsW(hdc, &tm);
        g_font_h[f] = tm.tmHeight;
        for (int c = 0; c < 128; c++) {
            if (c < 32) {
                g_ascii_w[f][c] = 0;
            } else {
                WCHAR wc = (WCHAR)c;
                SIZE sz = {0};
                GetTextExtentPoint32W(hdc, &wc, 1, &sz);
                g_ascii_w[f][c] = sz.cx;
            }
        }
        SelectObject(hdc, old);
    }
    ReleaseDC(hwnd, hdc);
}

static FontId style_to_font(uint8_t sty, int is_link) {
    if (is_link && sty != STY_H1 && sty != STY_H2 && sty != STY_H3 && sty != STY_CODE) {
        return FNT_LINK;
    }
    switch (sty) {
    case STY_H1:     return FNT_H1;
    case STY_H2:     return FNT_H2;
    case STY_H3:     return FNT_H3;
    case STY_BOLD:   return FNT_BOLD;
    case STY_ITALIC: return FNT_ITALIC;
    case STY_CODE:   return FNT_CODE;
    default:         return FNT_BODY;
    }
}

static int utf8_char_len(uint8_t c) {
    if (c < 0x80) return 1;
    if ((c & 0xE0) == 0xC0) return 2;
    if ((c & 0xF0) == 0xE0) return 3;
    if ((c & 0xF8) == 0xF0) return 4;
    return 1;
}

static int measure_utf8_glyph(HDC hdc, FontId fid, const uint8_t *p, int avail, int *clen) {
    *clen = utf8_char_len(p[0]);
    if (*clen > avail) *clen = avail;
    if (*clen == 1 && p[0] < 128) {
        return g_ascii_w[fid][p[0]];
    }
    WCHAR wbuf[4];
    int wlen = MultiByteToWideChar(CP_UTF8, 0, (const char *)p, *clen, wbuf, 4);
    if (wlen <= 0) return g_ascii_w[fid]['?'];
    HFONT old = (HFONT)SelectObject(hdc, g_fonts[fid]);
    SIZE sz = {0};
    GetTextExtentPoint32W(hdc, wbuf, wlen, &sz);
    SelectObject(hdc, old);
    return sz.cx;
}

static void layout_tab(Tab *t, HDC hdc, int view_w) {
    if (!t) return;
    t->line_count = 0;
    t->content_height = 0;
    t->laid_out_width = view_w;
    if (!t->stream || t->stream_len == 0) return;

    int max_col = S(780);
    int pad_x = (view_w > max_col + S(64)) ? (view_w - max_col) / 2 : S(24);
    int max_w = view_w - 2 * pad_x;
    if (max_w < S(180)) max_w = S(180);

    uint32_t y_px = (uint32_t)S(16);
    uint8_t cur_sty = STY_NORMAL;
    uint32_t cur_link = 0xFFFFFFFFU;

    uint32_t line_start = 0;
    uint8_t line_base_sty = STY_NORMAL;
    uint32_t line_base_link = 0xFFFFFFFFU;
    uint8_t line_dom_sty = STY_NORMAL;
    int line_x = 0;
    int has_text = 0;

    uint32_t break_end = 0;
    uint32_t break_off = 0xFFFFFFFFU;
    uint8_t break_sty = STY_NORMAL;
    uint32_t break_link = 0xFFFFFFFFU;

    uint32_t i = 0;
    while (i < t->stream_len) {
        uint8_t b = t->stream[i];

        if (b == OP_STYLE && i + 1 < t->stream_len) {
            uint8_t ns = t->stream[i + 1];
            if (ns == STY_HR) {
                if (has_text) {
                    PageLine *pl = tab_push_line(t);
                    if (!pl) break;
                    pl->start_off = line_start;
                    pl->end_off = i;
                    pl->active_link_off = line_base_link;
                    pl->base_style = line_base_sty;
                    pl->line_style = line_dom_sty;
                    pl->y_px = y_px;
                    FontId df = style_to_font(line_dom_sty, 0);
                    uint8_t h = (uint8_t)(g_font_h[df] + S(6));
                    pl->height_px = h;
                    y_px += h;
                }
                PageLine *hr = tab_push_line(t);
                if (!hr) break;
                hr->start_off = i;
                hr->end_off = i + 2;
                hr->y_px = y_px;
                hr->height_px = (uint8_t)S(16);
                hr->flags = LINE_FLAG_HR;
                y_px += S(16);
                i += 2;
                line_start = i;
                line_base_sty = cur_sty;
                line_base_link = cur_link;
                line_dom_sty = cur_sty;
                line_x = 0;
                has_text = 0;
                break_off = 0xFFFFFFFFU;
                continue;
            }
            cur_sty = ns;
            if (!has_text || ns == STY_H1 || ns == STY_H2 || ns == STY_H3) {
                line_dom_sty = cur_sty;
            }
            i += 2;
            continue;
        }

        if (b == OP_LINK_START && i + 2 < t->stream_len) {
            uint16_t ulen = (uint16_t)(t->stream[i + 1] | (t->stream[i + 2] << 8));
            cur_link = i;
            i += 3U + ulen;
            if (i > t->stream_len) i = t->stream_len;
            continue;
        }

        if (b == OP_LINK_END) {
            cur_link = 0xFFFFFFFFU;
            i += 1;
            continue;
        }

        if (b == OP_INPUT && i + 1 < t->stream_len) {
            if (has_text) {
                PageLine *pl = tab_push_line(t);
                if (!pl) break;
                pl->start_off = line_start;
                pl->end_off = i;
                pl->active_link_off = line_base_link;
                pl->base_style = line_base_sty;
                pl->line_style = line_dom_sty;
                pl->y_px = y_px;
                FontId df = style_to_font(line_dom_sty, 0);
                uint8_t h = (uint8_t)(g_font_h[df] + S(6));
                pl->height_px = h;
                y_px += h;
            }
            PageLine *inp = tab_push_line(t);
            if (!inp) break;
            inp->start_off = i;
            inp->end_off = i + 2;
            inp->y_px = y_px;
            inp->height_px = (uint8_t)S(42);
            y_px += S(42);
            i += 2;
            line_start = i;
            line_base_sty = cur_sty;
            line_base_link = cur_link;
            line_dom_sty = cur_sty;
            line_x = 0;
            has_text = 0;
            break_off = 0xFFFFFFFFU;
            continue;
        }

        if (b == '\n') {
            if (has_text) {
                PageLine *pl = tab_push_line(t);
                if (!pl) break;
                pl->start_off = line_start;
                pl->end_off = i;
                pl->active_link_off = line_base_link;
                pl->base_style = line_base_sty;
                pl->line_style = line_dom_sty;
                pl->y_px = y_px;
                FontId df = style_to_font(line_dom_sty, 0);
                uint8_t h = (uint8_t)(g_font_h[df] + S(6));
                pl->height_px = h;
                if (line_dom_sty == STY_QUOTE) pl->flags |= LINE_FLAG_QUOTE;
                if (line_dom_sty == STY_CODE) pl->flags |= LINE_FLAG_CODE;
                y_px += h;
            } else {
                PageLine *sp = tab_push_line(t);
                if (!sp) break;
                sp->start_off = i;
                sp->end_off = i;
                sp->y_px = y_px;
                sp->height_px = (uint8_t)S(10);
                y_px += S(10);
            }
            i += 1;
            line_start = i;
            line_base_sty = cur_sty;
            line_base_link = cur_link;
            line_dom_sty = cur_sty;
            line_x = 0;
            has_text = 0;
            break_off = 0xFFFFFFFFU;
            continue;
        }

        if (b < 0x20) {
            i += 1;
            continue;
        }

        FontId fid = style_to_font(cur_sty, cur_link != 0xFFFFFFFFU);
        int clen = 1;
        int cw = measure_utf8_glyph(hdc, fid, t->stream + i, (int)(t->stream_len - i), &clen);
        int eff_max = (cur_sty == STY_QUOTE) ? (max_w - S(20)) : max_w;
        if (eff_max < S(120)) eff_max = S(120);

        if (line_x + cw > eff_max && has_text) {
            if (break_off != 0xFFFFFFFFU && break_end > line_start) {
                PageLine *pl = tab_push_line(t);
                if (!pl) break;
                pl->start_off = line_start;
                pl->end_off = break_end;
                pl->active_link_off = line_base_link;
                pl->base_style = line_base_sty;
                pl->line_style = line_dom_sty;
                pl->y_px = y_px;
                FontId df = style_to_font(line_dom_sty, 0);
                uint8_t h = (uint8_t)(g_font_h[df] + S(6));
                pl->height_px = h;
                if (line_dom_sty == STY_QUOTE) pl->flags |= LINE_FLAG_QUOTE;
                if (line_dom_sty == STY_CODE) pl->flags |= LINE_FLAG_CODE;
                y_px += h;

                i = break_off;
                cur_sty = break_sty;
                cur_link = break_link;
                line_start = i;
                line_base_sty = cur_sty;
                line_base_link = cur_link;
                line_dom_sty = cur_sty;
                line_x = 0;
                has_text = 0;
                break_off = 0xFFFFFFFFU;
                continue;
            } else {
                PageLine *pl = tab_push_line(t);
                if (!pl) break;
                pl->start_off = line_start;
                pl->end_off = i;
                pl->active_link_off = line_base_link;
                pl->base_style = line_base_sty;
                pl->line_style = line_dom_sty;
                pl->y_px = y_px;
                FontId df = style_to_font(line_dom_sty, 0);
                uint8_t h = (uint8_t)(g_font_h[df] + S(6));
                pl->height_px = h;
                if (line_dom_sty == STY_QUOTE) pl->flags |= LINE_FLAG_QUOTE;
                if (line_dom_sty == STY_CODE) pl->flags |= LINE_FLAG_CODE;
                y_px += h;

                line_start = i;
                line_base_sty = cur_sty;
                line_base_link = cur_link;
                line_dom_sty = cur_sty;
                line_x = 0;
                has_text = 0;
                break_off = 0xFFFFFFFFU;
                continue;
            }
        }

        if (b == ' ' && i > line_start) {
            break_end = i;
            break_off = i + (uint32_t)clen;
            break_sty = cur_sty;
            break_link = cur_link;
        }

        line_x += cw;
        has_text = 1;
        i += (uint32_t)clen;
    }

    if (has_text) {
        PageLine *pl = tab_push_line(t);
        if (pl) {
            pl->start_off = line_start;
            pl->end_off = t->stream_len;
            pl->active_link_off = line_base_link;
            pl->base_style = line_base_sty;
            pl->line_style = line_dom_sty;
            pl->y_px = y_px;
            FontId df = style_to_font(line_dom_sty, 0);
            uint8_t h = (uint8_t)(g_font_h[df] + S(6));
            pl->height_px = h;
            if (line_dom_sty == STY_QUOTE) pl->flags |= LINE_FLAG_QUOTE;
            if (line_dom_sty == STY_CODE) pl->flags |= LINE_FLAG_CODE;
            y_px += h;
        }
    }

    t->content_height = y_px + (uint32_t)S(28);
}

static void extract_link_url(const Tab *t, uint32_t link_off, char *out, size_t out_sz) {
    out[0] = '\0';
    if (!t || link_off == 0xFFFFFFFFU || link_off + 3 > t->stream_len) return;
    if (t->stream[link_off] != OP_LINK_START) return;
    uint16_t ulen = (uint16_t)(t->stream[link_off + 1] | (t->stream[link_off + 2] << 8));
    if (link_off + 3U + ulen > t->stream_len) return;
    size_t copy = ulen < out_sz - 1 ? ulen : out_sz - 1;
    memcpy(out, t->stream + link_off + 3, copy);
    out[copy] = '\0';
}

static void url_encode(const char *src, char *dst, size_t dst_sz) {
    static const char hex[] = "0123456789ABCDEF";
    size_t j = 0;
    for (size_t i = 0; src[i] && j + 4 < dst_sz; i++) {
        uint8_t c = (uint8_t)src[i];
        if ((c >= 'A' && c <= 'Z') || (c >= 'a' && c <= 'z') ||
            (c >= '0' && c <= '9') || c == '-' || c == '_' || c == '.' || c == '~') {
            dst[j++] = (char)c;
        } else if (c == ' ') {
            dst[j++] = '+';
        } else {
            dst[j++] = '%';
            dst[j++] = hex[c >> 4];
            dst[j++] = hex[c & 0xF];
        }
    }
    dst[j] = '\0';
}

static void sync_url_bar(void) {
    Tab *t = active_tab();
    if (!t || !g_url_edit) return;
    WCHAR wurl[512];
    MultiByteToWideChar(CP_UTF8, 0, t->url, -1, wurl, 512);
    SetWindowTextW(g_url_edit, wurl);
}

static void update_window_title(void) {
    Tab *t = active_tab();
    if (!t || !g_hwnd) return;
    WCHAR wtitle[192];
    WCHAR tab_w[128];
    MultiByteToWideChar(CP_UTF8, 0, t->title[0] ? t->title : "4x Browser", -1, tab_w, 128);
    if (wcscmp(tab_w, L"4x Browser") == 0) {
        SetWindowTextW(g_hwnd, L"4x Browser");
    } else {
        _snwprintf(wtitle, 192, L"%s - 4x Browser", tab_w);
        wtitle[191] = 0;
        SetWindowTextW(g_hwnd, wtitle);
    }
}

static void hide_inline_edit(void) {
    if (g_inline_edit && IsWindowVisible(g_inline_edit)) {
        ShowWindow(g_inline_edit, SW_HIDE);
        g_active_input_idx = -1;
    }
}

static void compute_layout_rects(HWND hwnd) {
    RECT cr;
    GetClientRect(hwnd, &cr);
    int w = cr.right;
    int h = cr.bottom;
    if (g_is_fullscreen) {
        g_rc_view = (RECT){ 0, 0, w, h };
        g_rc_status = (RECT){ 0, 0, 0, 0 };
        return;
    }
    int tab_h = S(30);
    int nav_h = S(38);
    int stat_h = S(24);
    g_rc_view = (RECT){ 0, tab_h + nav_h, w, h - stat_h };
    g_rc_status = (RECT){ 0, h - stat_h, w, h };
}

static void sync_tab_views(void) {
    Tab *act = active_tab();
    for (int i = 0; i < g_tab_count; i++) {
        Tab *t = g_tabs[i];
        if (!t) continue;
        if (t->mode == TAB_MODE_WEB) {
            if (t == act) {
                if (!t->wv && wv2_is_ready()) {
                    wv2_attach_tab(t, g_hwnd, g_rc_view);
                }
                wv2_set_bounds(t, g_rc_view);
                wv2_set_visible(t, 1);
            } else {
                wv2_set_visible(t, 0);
            }
        } else {
            wv2_set_visible(t, 0);
        }
    }
}

static void navigate_tab(Tab *t, const char *raw_input, int push_history, int is_post, const char *post_data) {
    if (!t || !raw_input) return;
    hide_inline_edit();

    char target[512];
    const char *s = raw_input;
    while (*s == ' ' || *s == '\t') s++;
    lstrcpynA(target, s, sizeof(target));
    size_t len = strlen(target);
    while (len > 0 && (target[len - 1] == ' ' || target[len - 1] == '\t' ||
                       target[len - 1] == '\r' || target[len - 1] == '\n')) {
        target[--len] = '\0';
    }
    if (!target[0]) return;

    char final_url[512];
    if (_stricmp(target, HOME_URL) == 0 || _stricmp(target, "about:home") == 0) {
        lstrcpynA(final_url, HOME_URL, sizeof(final_url));
    } else if (_strnicmp(target, "http://", 7) == 0 || _strnicmp(target, "https://", 8) == 0) {
        lstrcpynA(final_url, target, sizeof(final_url));
    } else if (strchr(target, ' ') || (!strchr(target, '.') && _strnicmp(target, "localhost", 9) != 0)) {
        char enc[384];
        url_encode(target, enc, sizeof(enc));
        if (t->mode == TAB_MODE_WEB) {
            snprintf(final_url, sizeof(final_url), "https://duckduckgo.com/?q=%.450s", enc);
        } else {
            snprintf(final_url, sizeof(final_url), "https://lite.duckduckgo.com/lite/?q=%.450s", enc);
        }
        final_url[sizeof(final_url) - 1] = '\0';
    } else if (_strnicmp(target, "localhost", 9) == 0 || (target[0] >= '0' && target[0] <= '9')) {
        snprintf(final_url, sizeof(final_url), "http://%.500s", target);
        final_url[sizeof(final_url) - 1] = '\0';
    } else {
        snprintf(final_url, sizeof(final_url), "https://%.500s", target);
        final_url[sizeof(final_url) - 1] = '\0';
    }

    if (t->mode == TAB_MODE_WEB && !wv2_is_unavailable()) {
        lstrcpynA(t->url, final_url, sizeof(t->url));
        t->loading = (_stricmp(final_url, HOME_URL) != 0);
        if (wv2_is_ready()) {
            if (!t->wv) wv2_attach_tab(t, g_hwnd, g_rc_view);
            wv2_navigate(t, final_url);
            wv2_set_visible(t, t == active_tab());
        }
        if (t == active_tab()) {
            sync_url_bar();
            update_window_title();
            InvalidateRect(g_hwnd, NULL, FALSE);
        }
        return;
    }

    /* 0.5 MB Lite Mode */
    if (_stricmp(final_url, HOME_URL) == 0) {
        EnterCriticalSection(&g_tab_cs);
        t->load_gen++;
        t->loading = 0;
        html_render_home(t, g_exe_size_bytes);
        if (push_history) tab_history_push(t, HOME_URL);
        LeaveCriticalSection(&g_tab_cs);
        if (t == active_tab()) {
            sync_url_bar();
            update_window_title();
            InvalidateRect(g_hwnd, NULL, FALSE);
        }
        return;
    }

    EnterCriticalSection(&g_tab_cs);
    t->load_gen++;
    uint32_t gen = t->load_gen;
    t->loading = 1;
    lstrcpynA(t->url, final_url, sizeof(t->url));
    lstrcpynA(t->status, "Loading...", sizeof(t->status));
    LeaveCriticalSection(&g_tab_cs);

    if (t == active_tab()) {
        sync_url_bar();
        InvalidateRect(g_hwnd, NULL, FALSE);
    }

    LoadRequest req;
    memset(&req, 0, sizeof(req));
    req.hwnd = g_hwnd;
    req.tab = t;
    req.gen = gen;
    lstrcpynA(req.url, final_url, sizeof(req.url));
    if (is_post && post_data) {
        req.is_post = 1;
        lstrcpynA(req.post_data, post_data, sizeof(req.post_data));
    }
    req.adblock_enabled = g_adblock_enabled;
    req.push_history = (uint8_t)(push_history ? 1 : 0);
    net_start_load(&req);
}

static void toggle_tab_mode(Tab *t) {
    if (!t) return;
    if (t->mode == TAB_MODE_WEB) {
        char cur[512];
        lstrcpynA(cur, t->url[0] ? t->url : HOME_URL, sizeof(cur));
        wv2_detach_tab(t);
        t->mode = TAB_MODE_LITE;
        t->wv_can_back = 0;
        t->wv_can_fwd = 0;
        navigate_tab(t, cur, 1, 0, NULL);
    } else {
        if (wv2_is_unavailable()) return;
        char cur[512];
        lstrcpynA(cur, t->url[0] ? t->url : HOME_URL, sizeof(cur));
        EnterCriticalSection(&g_tab_cs);
        t->load_gen++;
        t->loading = 0;
        tab_reset_document(t);
        LeaveCriticalSection(&g_tab_cs);
        t->mode = TAB_MODE_WEB;
        navigate_tab(t, cur, 1, 0, NULL);
    }
    sync_tab_views();
    InvalidateRect(g_hwnd, NULL, FALSE);
}

static void submit_input(Tab *t, int idx, const char *val) {
    if (!t || idx < 0 || idx >= t->input_count) return;
    lstrcpynA(t->inputs[idx].value, val, sizeof(t->inputs[idx].value));

    char enc_val[256];
    char enc_name[96];
    url_encode(t->inputs[idx].value, enc_val, sizeof(enc_val));
    url_encode(t->inputs[idx].param_name, enc_name, sizeof(enc_name));

    char payload[400];
    snprintf(payload, sizeof(payload), "%s=%s", enc_name, enc_val);
    payload[sizeof(payload) - 1] = '\0';

    if (t->inputs[idx].is_post) {
        navigate_tab(t, t->inputs[idx].action, 1, 1, payload);
    } else {
        char url[512];
        const char *act = t->inputs[idx].action;
        const char *sep = strchr(act, '?') ? "&" : "?";
        snprintf(url, sizeof(url), "%.300s%s%.190s", act, sep, payload);
        url[sizeof(url) - 1] = '\0';
        navigate_tab(t, url, 1, 0, NULL);
    }
}

static int open_new_tab(const char *url, int switch_to) {
    if (g_tab_count >= TAB_MAX_TABS) return -1;
    Tab *t = tab_create();
    if (!t) return -1;
    t->mode = wv2_is_unavailable() ? TAB_MODE_LITE : TAB_MODE_WEB;

    EnterCriticalSection(&g_tab_cs);
    int idx = g_tab_count++;
    g_tabs[idx] = t;
    if (switch_to) g_active_tab = idx;
    LeaveCriticalSection(&g_tab_cs);

    navigate_tab(t, url ? url : HOME_URL, 1, 0, NULL);
    sync_tab_views();
    if (switch_to) {
        sync_url_bar();
        update_window_title();
    }
    InvalidateRect(g_hwnd, NULL, FALSE);
    return idx;
}

static void close_tab(int idx) {
    if (idx < 0 || idx >= g_tab_count) return;
    hide_inline_edit();
    if (g_tab_count == 1) {
        navigate_tab(g_tabs[0], HOME_URL, 1, 0, NULL);
        return;
    }

    Tab *victim = g_tabs[idx];
    wv2_detach_tab(victim);

    EnterCriticalSection(&g_tab_cs);
    for (int i = idx; i < g_tab_count - 1; i++) {
        g_tabs[i] = g_tabs[i + 1];
    }
    g_tab_count--;
    g_tabs[g_tab_count] = NULL;
    if (g_active_tab >= g_tab_count) g_active_tab = g_tab_count - 1;
    tab_destroy(victim);
    LeaveCriticalSection(&g_tab_cs);

    sync_tab_views();
    sync_url_bar();
    update_window_title();
    InvalidateRect(g_hwnd, NULL, FALSE);
}

static void go_back(Tab *t) {
    if (!t) return;
    if (t->mode == TAB_MODE_WEB) {
        wv2_go_back(t);
    } else if (t->hist_pos > 0) {
        t->hist_scroll[t->hist_pos] = t->scroll_y;
        t->hist_pos--;
        navigate_tab(t, t->history[t->hist_pos], 0, 0, NULL);
    }
}

static void go_forward(Tab *t) {
    if (!t) return;
    if (t->mode == TAB_MODE_WEB) {
        wv2_go_forward(t);
    } else if (t->hist_pos + 1 < t->hist_count) {
        t->hist_scroll[t->hist_pos] = t->scroll_y;
        t->hist_pos++;
        navigate_tab(t, t->history[t->hist_pos], 0, 0, NULL);
    }
}

static void copy_text_to_clipboard(const char *txt) {
    if (!txt || !txt[0] || !OpenClipboard(g_hwnd)) return;
    EmptyClipboard();
    int wlen = MultiByteToWideChar(CP_UTF8, 0, txt, -1, NULL, 0);
    if (wlen > 0) {
        HGLOBAL hg = GlobalAlloc(GMEM_MOVEABLE, (SIZE_T)wlen * sizeof(WCHAR));
        if (hg) {
            WCHAR *p = (WCHAR *)GlobalLock(hg);
            MultiByteToWideChar(CP_UTF8, 0, txt, -1, p, wlen);
            GlobalUnlock(hg);
            SetClipboardData(CF_UNICODETEXT, hg);
        }
    }
    CloseClipboard();
}

static void fill_rect_color(HDC hdc, RECT rc, COLORREF c) {
    HBRUSH br = CreateSolidBrush(c);
    FillRect(hdc, &rc, br);
    DeleteObject(br);
}

static void draw_round_box(HDC hdc, RECT rc, COLORREF fill, COLORREF border, int rad) {
    HBRUSH br = CreateSolidBrush(fill);
    HPEN pen = CreatePen(PS_SOLID, 1, border);
    HBRUSH obr = (HBRUSH)SelectObject(hdc, br);
    HPEN open = (HPEN)SelectObject(hdc, pen);
    RoundRect(hdc, rc.left, rc.top, rc.right, rc.bottom, rad, rad);
    SelectObject(hdc, obr);
    SelectObject(hdc, open);
    DeleteObject(br);
    DeleteObject(pen);
}

static void draw_label_center(HDC hdc, RECT rc, const WCHAR *txt, FontId fid, COLORREF fg) {
    HFONT old = (HFONT)SelectObject(hdc, g_fonts[fid]);
    SetTextColor(hdc, fg);
    SetBkMode(hdc, TRANSPARENT);
    DrawTextW(hdc, txt, -1, &rc, DT_CENTER | DT_VCENTER | DT_SINGLELINE | DT_END_ELLIPSIS | DT_NOPREFIX);
    SelectObject(hdc, old);
}

/* Arch-inspired 4X logo drawn crisply in top-left of tab strip */
static void draw_logo_badge(HDC hdc, RECT rc, Palette pal, int hovered) {
    if (hovered) {
        draw_round_box(hdc, rc, pal.btn_hover, pal.link, S(6));
    }
    int cx = (rc.left + rc.right) / 2;
    int top = rc.top + S(2);
    int bot = rc.bottom - S(2);

    HBRUSH arch_r = CreateSolidBrush(RGB(23, 147, 209));
    HBRUSH arch_l = CreateSolidBrush(RGB(56, 189, 248));
    HPEN   np     = (HPEN)GetStockObject(NULL_PEN);
    HPEN   old_p  = (HPEN)SelectObject(hdc, np);
    HBRUSH old_b  = (HBRUSH)SelectObject(hdc, arch_l);

    /* Left cyan facet of Arch peak */
    POINT left_peak[5] = {
        { cx, top },
        { cx - S(5), top + S(8) },
        { cx - S(2), top + S(10) },
        { cx - S(11), bot },
        { cx, bot - S(5) }
    };
    Polygon(hdc, left_peak, 5);

    /* Right deeper Arch-blue facet */
    SelectObject(hdc, arch_r);
    POINT right_peak[5] = {
        { cx, top },
        { cx + S(5), top + S(8) },
        { cx + S(2), top + S(10) },
        { cx + S(11), bot },
        { cx, bot - S(5) }
    };
    Polygon(hdc, right_peak, 5);

    /* Lower pill badge holding crisp "4X" */
    RECT pill = { cx - S(10), top + S(10), cx + S(10), bot };
    draw_round_box(hdc, pill, RGB(13, 19, 31), RGB(56, 189, 248), S(4));

    HFONT fnt = CreateFontW(-S(9), 0, 0, 0, FW_EXTRABOLD, FALSE, FALSE, FALSE,
        DEFAULT_CHARSET, OUT_DEFAULT_PRECIS, CLIP_DEFAULT_PRECIS, CLEARTYPE_QUALITY,
        DEFAULT_PITCH | FF_SWISS, L"Segoe UI");
    HFONT old_f = (HFONT)SelectObject(hdc, fnt);
    SetBkMode(hdc, TRANSPARENT);
    RECT r4 = { pill.left + S(1), pill.top, cx, pill.bottom };
    RECT rx = { cx, pill.top, pill.right - S(1), pill.bottom };
    SetTextColor(hdc, RGB(248, 250, 255));
    DrawTextW(hdc, L"4", 1, &r4, DT_RIGHT | DT_VCENTER | DT_SINGLELINE | DT_NOPREFIX);
    SetTextColor(hdc, RGB(56, 189, 248));
    DrawTextW(hdc, L"X", 1, &rx, DT_LEFT | DT_VCENTER | DT_SINGLELINE | DT_NOPREFIX);

    SelectObject(hdc, old_f);
    SelectObject(hdc, old_p);
    SelectObject(hdc, old_b);
    DeleteObject(fnt);
    DeleteObject(arch_r);
    DeleteObject(arch_l);
}

static void paint_all(HWND hwnd) {
    PAINTSTRUCT ps;
    HDC hdc = BeginPaint(hwnd, &ps);

    RECT cr;
    GetClientRect(hwnd, &cr);
    int w = cr.right;
    int h = cr.bottom;
    if (w <= 0 || h <= 0) {
        EndPaint(hwnd, &ps);
        return;
    }

    if (!g_memdc || g_mem_w != w || g_mem_h != h) {
        if (g_memdc) {
            SelectObject(g_memdc, g_oldbmp);
            DeleteObject(g_membmp);
            DeleteDC(g_memdc);
        }
        g_memdc = CreateCompatibleDC(hdc);
        g_membmp = CreateCompatibleBitmap(hdc, w, h);
        g_oldbmp = (HBITMAP)SelectObject(g_memdc, g_membmp);
        g_mem_w = w;
        g_mem_h = h;
    }

    Palette pal = get_palette();
    compute_layout_rects(hwnd);

    RECT bg_all = {0, 0, w, h};
    fill_rect_color(g_memdc, bg_all, pal.bg);

    Tab *t = active_tab();
    if (g_is_fullscreen) {
        BitBlt(hdc, 0, 0, w, h, g_memdc, 0, 0, SRCCOPY);
        EndPaint(hwnd, &ps);
        return;
    }

    int tab_h = S(30);
    int nav_h = S(38);

    RECT rc_chrome = {0, 0, w, tab_h + nav_h};
    fill_rect_color(g_memdc, rc_chrome, pal.chrome);

    /* Arch-inspired 4X badge in tab bar */
    g_rc_logo = (RECT){ S(6), S(3), S(36), tab_h - S(2) };
    draw_logo_badge(g_memdc, g_rc_logo, pal, g_hover.kind == HIT_LOGO);

    /* Tab strip */
    int tx = S(42);
    int max_tab_w = S(180);
    int avail_tabs_w = w - S(84);
    int tab_w = g_tab_count > 0 ? avail_tabs_w / g_tab_count : max_tab_w;
    if (tab_w > max_tab_w) tab_w = max_tab_w;
    if (tab_w < S(70)) tab_w = S(70);

    for (int i = 0; i < g_tab_count; i++) {
        RECT tr = { tx, S(4), tx + tab_w - S(4), tab_h };
        g_rc_tab[i] = tr;
        int is_act = (i == g_active_tab);
        COLORREF tbg = is_act ? pal.tab_active : ((g_hover.kind == HIT_TAB && g_hover.index == i) ? pal.btn_hover : pal.tab_idle);
        draw_round_box(g_memdc, tr, tbg, is_act ? pal.border : tbg, S(6));

        RECT xrc = { tr.right - S(22), tr.top + S(4), tr.right - S(4), tr.bottom - S(4) };
        g_rc_tab_close[i] = xrc;
        if (g_hover.kind == HIT_TAB_CLOSE && g_hover.index == i) {
            draw_round_box(g_memdc, xrc, pal.btn_hover, pal.btn_hover, S(4));
        }

        RECT title_rc = { tr.left + S(8), tr.top, xrc.left - S(2), tr.bottom };
        WCHAR wtab[128];
        MultiByteToWideChar(CP_UTF8, 0, g_tabs[i]->title[0] ? g_tabs[i]->title : "4x", -1, wtab, 128);
        HFONT old = (HFONT)SelectObject(g_memdc, g_fonts[is_act ? FNT_UI_BOLD : FNT_UI]);
        SetTextColor(g_memdc, is_act ? pal.heading : pal.dim);
        SetBkMode(g_memdc, TRANSPARENT);
        DrawTextW(g_memdc, wtab, -1, &title_rc, DT_LEFT | DT_VCENTER | DT_SINGLELINE | DT_END_ELLIPSIS | DT_NOPREFIX);
        SelectObject(g_memdc, old);

        draw_label_center(g_memdc, xrc, L"\x00D7", FNT_UI, pal.dim);
        tx += tab_w;
        if (tx + S(32) > w) break;
    }

    g_rc_tab_new = (RECT){ tx + S(2), S(5), tx + S(28), tab_h - S(2) };
    if (g_hover.kind == HIT_TAB_NEW) {
        draw_round_box(g_memdc, g_rc_tab_new, pal.btn_hover, pal.btn_hover, S(6));
    }
    draw_label_center(g_memdc, g_rc_tab_new, L"+", FNT_UI_BOLD, pal.text);

    /* Toolbar */
    int ny = tab_h + S(5);
    int nh = nav_h - S(10);
    int bx = S(8);
    int bw = S(28);

    g_rc_back   = (RECT){ bx, ny, bx + bw, ny + nh }; bx += bw + S(4);
    g_rc_fwd    = (RECT){ bx, ny, bx + bw, ny + nh }; bx += bw + S(4);
    g_rc_reload = (RECT){ bx, ny, bx + bw, ny + nh }; bx += bw + S(4);
    g_rc_home   = (RECT){ bx, ny, bx + bw, ny + nh }; bx += bw + S(8);

    int right_edge = w - S(8);
    int theme_w = S(30);
    g_rc_theme = (RECT){ right_edge - theme_w, ny, right_edge, ny + nh };
    right_edge -= (theme_w + S(6));

    int adb_w = S(92);
    g_rc_adblock = (RECT){ right_edge - adb_w, ny, right_edge, ny + nh };
    right_edge -= (adb_w + S(6));

    int mode_w = S(82);
    g_rc_mode = (RECT){ right_edge - mode_w, ny, right_edge, ny + nh };
    right_edge -= (mode_w + S(8));

    int can_back = t && ((t->mode == TAB_MODE_WEB) ? t->wv_can_back : (t->hist_pos > 0));
    int can_fwd  = t && ((t->mode == TAB_MODE_WEB) ? t->wv_can_fwd : (t->hist_pos + 1 < t->hist_count));

    struct { RECT r; HitKind k; const WCHAR *lbl; int enabled; } nav_btns[] = {
        { g_rc_back, HIT_BACK, L"\x2190", can_back },
        { g_rc_fwd, HIT_FWD, L"\x2192", can_fwd },
        { g_rc_reload, HIT_RELOAD, (t && t->loading) ? L"\x2715" : L"\x21BB", 1 },
        { g_rc_home, HIT_HOME, L"4x", 1 }
    };
    for (int i = 0; i < 4; i++) {
        if (g_hover.kind == nav_btns[i].k && nav_btns[i].enabled) {
            draw_round_box(g_memdc, nav_btns[i].r, pal.btn_hover, pal.btn_hover, S(6));
        }
        draw_label_center(
            g_memdc, nav_btns[i].r, nav_btns[i].lbl,
            (nav_btns[i].k == HIT_HOME) ? FNT_UI_BOLD : FNT_UI,
            nav_btns[i].enabled ? pal.text : pal.dim
        );
    }

    RECT url_box = { bx, ny, right_edge, ny + nh };
    draw_round_box(g_memdc, url_box, pal.input_bg, pal.border, S(8));

    int is_lite = (t && t->mode == TAB_MODE_LITE);
    draw_round_box(
        g_memdc, g_rc_mode,
        is_lite ? pal.mode_lite : pal.mode_web,
        is_lite ? pal.mode_lite : pal.mode_web,
        S(8)
    );
    draw_label_center(
        g_memdc, g_rc_mode,
        is_lite ? L"0.5MB Lite" : L"Full Web",
        FNT_UI_BOLD, RGB(255, 255, 255)
    );

    draw_round_box(
        g_memdc, g_rc_adblock,
        g_adblock_enabled ? pal.badge_on : pal.badge_off,
        g_adblock_enabled ? pal.badge_on : pal.badge_off,
        S(8)
    );
    draw_label_center(
        g_memdc, g_rc_adblock,
        g_adblock_enabled ? L"AdBlock ON" : L"AdBlock OFF",
        FNT_UI_BOLD, RGB(255, 255, 255)
    );

    if (g_hover.kind == HIT_THEME) {
        draw_round_box(g_memdc, g_rc_theme, pal.btn_hover, pal.btn_hover, S(6));
    }
    draw_label_center(g_memdc, g_rc_theme, g_dark_mode ? L"\x2600" : L"\x263E", FNT_UI, pal.text);

    HPEN bpen = CreatePen(PS_SOLID, 1, pal.border);
    HPEN oldpen = (HPEN)SelectObject(g_memdc, bpen);
    MoveToEx(g_memdc, 0, tab_h + nav_h - 1, NULL);
    LineTo(g_memdc, w, tab_h + nav_h - 1);
    SelectObject(g_memdc, oldpen);
    DeleteObject(bpen);

    g_vis_link_count = 0;
    g_vis_input_count = 0;

    if (t && t->mode == TAB_MODE_WEB) {
        if (!wv2_is_ready()) {
            const WCHAR *msg = wv2_is_unavailable()
                ? L"Edge WebView2 not detected - switch to 0.5MB Lite Mode."
                : L"Starting 4x Browser engine...";
            draw_label_center(g_memdc, g_rc_view, msg, FNT_BODY, pal.dim);
        }
    } else if (t) {
        EnterCriticalSection(&g_tab_cs);
        int view_w = g_rc_view.right - g_rc_view.left;
        int view_h = g_rc_view.bottom - g_rc_view.top;
        if (t->laid_out_width != view_w || (t->stream_len > 0 && t->line_count == 0)) {
            layout_tab(t, g_memdc, view_w);
        }

        int max_scroll = (int)t->content_height - view_h;
        if (max_scroll < 0) max_scroll = 0;
        if (t->scroll_y > max_scroll) t->scroll_y = max_scroll;
        if (t->scroll_y < 0) t->scroll_y = 0;

        int max_col = S(780);
        int pad_x = (view_w > max_col + S(64)) ? (view_w - max_col) / 2 : S(24);
        int max_w = view_w - 2 * pad_x;
        if (max_w < S(180)) max_w = S(180);

        HRGN clip = CreateRectRgn(g_rc_view.left, g_rc_view.top, g_rc_view.right, g_rc_view.bottom);
        SelectClipRgn(g_memdc, clip);
        SetBkMode(g_memdc, TRANSPARENT);

        for (uint32_t li = 0; li < t->line_count; li++) {
            const PageLine *pl = &t->lines[li];
            int sy = g_rc_view.top + (int)pl->y_px - t->scroll_y;
            if (sy + (int)pl->height_px < g_rc_view.top) continue;
            if (sy > g_rc_view.bottom) break;

            if (pl->flags & LINE_FLAG_HR) {
                HPEN hrp = CreatePen(PS_SOLID, 1, pal.border);
                HPEN ohr = (HPEN)SelectObject(g_memdc, hrp);
                int hy = sy + (int)pl->height_px / 2;
                MoveToEx(g_memdc, pad_x, hy, NULL);
                LineTo(g_memdc, pad_x + max_w, hy);
                SelectObject(g_memdc, ohr);
                DeleteObject(hrp);
                continue;
            }

            if (pl->start_off + 1 < t->stream_len && t->stream[pl->start_off] == OP_INPUT) {
                uint8_t idx = t->stream[pl->start_off + 1];
                if (idx < t->input_count) {
                    int box_w = max_w > S(460) ? S(460) : max_w;
                    RECT irc = { pad_x, sy + S(4), pad_x + box_w, sy + S(36) };
                    draw_round_box(g_memdc, irc, pal.input_bg, pal.link, S(6));

                    WCHAR disp[256];
                    const char *show_s = t->inputs[idx].value[0] ? t->inputs[idx].value : t->inputs[idx].label;
                    MultiByteToWideChar(CP_UTF8, 0, show_s, -1, disp, 256);

                    RECT trc = { irc.left + S(10), irc.top, irc.right - S(72), irc.bottom };
                    HFONT oldf = (HFONT)SelectObject(g_memdc, g_fonts[FNT_UI]);
                    SetTextColor(g_memdc, t->inputs[idx].value[0] ? pal.text : pal.dim);
                    DrawTextW(g_memdc, disp, -1, &trc, DT_LEFT | DT_VCENTER | DT_SINGLELINE | DT_END_ELLIPSIS | DT_NOPREFIX);
                    SelectObject(g_memdc, oldf);

                    RECT go_rc = { irc.right - S(66), irc.top + S(3), irc.right - S(3), irc.bottom - S(3) };
                    draw_round_box(g_memdc, go_rc, pal.link, pal.link, S(4));
                    draw_label_center(g_memdc, go_rc, L"Search", FNT_UI_BOLD, RGB(255, 255, 255));

                    if (g_vis_input_count < TAB_MAX_INPUTS) {
                        g_vis_inputs[g_vis_input_count].rc = irc;
                        g_vis_inputs[g_vis_input_count].input_idx = idx;
                        g_vis_input_count++;
                    }
                }
                continue;
            }

            int x = pad_x;
            if (pl->flags & LINE_FLAG_QUOTE) {
                RECT qbar = { pad_x, sy + S(2), pad_x + S(3), sy + (int)pl->height_px - S(2) };
                fill_rect_color(g_memdc, qbar, pal.link);
                x += S(14);
            } else if (pl->flags & LINE_FLAG_CODE) {
                RECT cbg = { pad_x - S(4), sy, pad_x + max_w + S(4), sy + (int)pl->height_px };
                fill_rect_color(g_memdc, cbg, pal.code_bg);
            }

            uint8_t cur_sty = pl->base_style;
            uint32_t cur_link = pl->active_link_off;
            uint32_t pos = pl->start_off;

            while (pos < pl->end_off) {
                uint8_t b = t->stream[pos];
                if (b == OP_STYLE && pos + 1 < pl->end_off) {
                    cur_sty = t->stream[pos + 1];
                    pos += 2;
                    continue;
                }
                if (b == OP_LINK_START && pos + 2 < pl->end_off) {
                    uint16_t ulen = (uint16_t)(t->stream[pos + 1] | (t->stream[pos + 2] << 8));
                    cur_link = pos;
                    pos += 3U + ulen;
                    if (pos > pl->end_off) pos = pl->end_off;
                    continue;
                }
                if (b == OP_LINK_END) {
                    cur_link = 0xFFFFFFFFU;
                    pos += 1;
                    continue;
                }
                if (b < 0x20) {
                    pos += 1;
                    continue;
                }

                uint32_t run_start = pos;
                while (pos < pl->end_off && t->stream[pos] >= 0x20) pos++;
                int run_len = (int)(pos - run_start);
                if (run_len <= 0) continue;

                WCHAR wbuf[512];
                int wlen = MultiByteToWideChar(
                    CP_UTF8, 0, (const char *)(t->stream + run_start),
                    run_len > 510 ? 510 : run_len, wbuf, 512
                );
                if (wlen <= 0) continue;

                int is_lnk = (cur_link != 0xFFFFFFFFU);
                FontId fid = style_to_font(cur_sty, is_lnk);
                COLORREF fg = pal.text;
                if (is_lnk) {
                    fg = (g_hover.kind == HIT_LINK && g_hover.link_off == cur_link) ? pal.link_hover : pal.link;
                } else if (cur_sty == STY_H1 || cur_sty == STY_H2 || cur_sty == STY_H3) {
                    fg = pal.heading;
                } else if (cur_sty == STY_CODE) {
                    fg = pal.code_fg;
                } else if (cur_sty == STY_QUOTE || cur_sty == STY_DIM) {
                    fg = pal.dim;
                }

                HFONT oldf = (HFONT)SelectObject(g_memdc, g_fonts[fid]);
                SetTextColor(g_memdc, fg);
                TextOutW(g_memdc, x, sy + S(2), wbuf, wlen);
                SIZE sz = {0};
                GetTextExtentPoint32W(g_memdc, wbuf, wlen, &sz);
                SelectObject(g_memdc, oldf);

                if (is_lnk && g_vis_link_count < 512) {
                    RECT lrc = { x, sy, x + sz.cx, sy + (int)pl->height_px };
                    g_vis_links[g_vis_link_count].rc = lrc;
                    g_vis_links[g_vis_link_count].link_off = cur_link;
                    g_vis_link_count++;
                }
                x += sz.cx;
            }
        }

        if ((int)t->content_height > view_h && view_h > S(20)) {
            int sb_w = S(8);
            int thumb_h = (int)((int64_t)view_h * view_h / t->content_height);
            if (thumb_h < S(24)) thumb_h = S(24);
            int thumb_y = g_rc_view.top + (int)((int64_t)t->scroll_y * (view_h - thumb_h) / max_scroll);
            RECT sb_rc = { g_rc_view.right - sb_w - S(3), thumb_y, g_rc_view.right - S(3), thumb_y + thumb_h };
            draw_round_box(g_memdc, sb_rc, pal.border, pal.border, S(4));
        }

        SelectClipRgn(g_memdc, NULL);
        DeleteObject(clip);
        LeaveCriticalSection(&g_tab_cs);
    }

    /* Status bar */
    fill_rect_color(g_memdc, g_rc_status, pal.chrome);
    HPEN spen = CreatePen(PS_SOLID, 1, pal.border);
    HPEN osp = (HPEN)SelectObject(g_memdc, spen);
    MoveToEx(g_memdc, 0, g_rc_status.top, NULL);
    LineTo(g_memdc, w, g_rc_status.top);
    SelectObject(g_memdc, osp);
    DeleteObject(spen);

    char stat_right[192] = {0};
    if (t) {
        if (t->mode == TAB_MODE_WEB) {
            snprintf(stat_right, sizeof(stat_right),
                "Full Web (YouTube/JS)  |  Blocked: %u  |  Exe: %.0f KB",
                (unsigned)t->blocked_count,
                (double)g_exe_size_bytes / 1024.0
            );
        } else {
            uint32_t mem_b = tab_mem_allocated(t);
            snprintf(stat_right, sizeof(stat_right),
                "0.5MB Lite  |  Blocked: %u  |  Tab RAM: %u KB / 512 KB  |  Exe: %.0f KB",
                (unsigned)t->blocked_count,
                (unsigned)(mem_b / 1024U),
                (double)g_exe_size_bytes / 1024.0
            );
        }
        stat_right[sizeof(stat_right) - 1] = '\0';
    }

    WCHAR wr[192];
    MultiByteToWideChar(CP_UTF8, 0, stat_right, -1, wr, 192);
    HFONT oldsf = (HFONT)SelectObject(g_memdc, g_fonts[FNT_UI]);
    SetBkMode(g_memdc, TRANSPARENT);
    SetTextColor(g_memdc, pal.dim);

    SIZE rsz = {0};
    GetTextExtentPoint32W(g_memdc, wr, (int)wcslen(wr), &rsz);
    RECT r_rc = { w - rsz.cx - S(16), g_rc_status.top, w - S(10), g_rc_status.bottom };
    DrawTextW(g_memdc, wr, -1, &r_rc, DT_RIGHT | DT_VCENTER | DT_SINGLELINE | DT_NOPREFIX);

    const char *left_txt = g_hover_url[0] ? g_hover_url : (t && t->loading ? "Loading..." : (t && t->status[0] ? t->status : "Ready"));
    WCHAR wl[256];
    MultiByteToWideChar(CP_UTF8, 0, left_txt, -1, wl, 256);
    RECT l_rc = { S(10), g_rc_status.top, r_rc.left - S(12), g_rc_status.bottom };
    if (l_rc.right > l_rc.left) {
        DrawTextW(g_memdc, wl, -1, &l_rc, DT_LEFT | DT_VCENTER | DT_SINGLELINE | DT_END_ELLIPSIS | DT_NOPREFIX);
    }
    SelectObject(g_memdc, oldsf);

    BitBlt(hdc, 0, 0, w, h, g_memdc, 0, 0, SRCCOPY);
    EndPaint(hwnd, &ps);
}

static void position_url_bar(HWND hwnd) {
    if (!g_url_edit) return;
    if (g_is_fullscreen) {
        ShowWindow(g_url_edit, SW_HIDE);
        return;
    }
    ShowWindow(g_url_edit, SW_SHOW);
    RECT cr;
    GetClientRect(hwnd, &cr);
    int w = cr.right;
    int tab_h = S(30);
    int nav_h = S(38);
    int ny = tab_h + S(5);
    int nh = nav_h - S(10);
    int bx = S(8) + 4 * (S(28) + S(4)) + S(4);
    int right_edge = w - S(8) - S(30) - S(6) - S(92) - S(6) - S(82) - S(8);
    if (right_edge < bx + S(80)) right_edge = bx + S(80);

    int pad_v = (nh - g_font_h[FNT_UI]) / 2;
    if (pad_v < 2) pad_v = 2;
    MoveWindow(g_url_edit, bx + S(8), ny + pad_v, (right_edge - bx) - S(16), nh - 2 * pad_v + 2, TRUE);
}

static HitResult hit_test(int x, int y) {
    HitResult hr = { HIT_NONE, 0, 0xFFFFFFFFU };
    POINT pt = { x, y };

    if (PtInRect(&g_rc_logo, pt)) { hr.kind = HIT_LOGO; return hr; }
    for (int i = 0; i < g_tab_count; i++) {
        if (PtInRect(&g_rc_tab_close[i], pt)) {
            hr.kind = HIT_TAB_CLOSE; hr.index = i; return hr;
        }
        if (PtInRect(&g_rc_tab[i], pt)) {
            hr.kind = HIT_TAB; hr.index = i; return hr;
        }
    }
    if (PtInRect(&g_rc_tab_new, pt))   { hr.kind = HIT_TAB_NEW; return hr; }
    if (PtInRect(&g_rc_back, pt))      { hr.kind = HIT_BACK; return hr; }
    if (PtInRect(&g_rc_fwd, pt))       { hr.kind = HIT_FWD; return hr; }
    if (PtInRect(&g_rc_reload, pt))    { hr.kind = HIT_RELOAD; return hr; }
    if (PtInRect(&g_rc_home, pt))      { hr.kind = HIT_HOME; return hr; }
    if (PtInRect(&g_rc_mode, pt))      { hr.kind = HIT_MODE; return hr; }
    if (PtInRect(&g_rc_adblock, pt))   { hr.kind = HIT_ADBLOCK; return hr; }
    if (PtInRect(&g_rc_theme, pt))     { hr.kind = HIT_THEME; return hr; }

    Tab *t = active_tab();
    if (t && t->mode == TAB_MODE_LITE) {
        for (int i = 0; i < g_vis_input_count; i++) {
            if (PtInRect(&g_vis_inputs[i].rc, pt)) {
                hr.kind = HIT_INPUT;
                hr.index = g_vis_inputs[i].input_idx;
                return hr;
            }
        }
        for (int i = 0; i < g_vis_link_count; i++) {
            if (PtInRect(&g_vis_links[i].rc, pt)) {
                hr.kind = HIT_LINK;
                hr.link_off = g_vis_links[i].link_off;
                return hr;
            }
        }
    }
    return hr;
}

static LRESULT CALLBACK url_edit_proc(HWND hwnd, UINT msg, WPARAM wp, LPARAM lp) {
    if (msg == WM_KEYDOWN) {
        if (wp == VK_RETURN) {
            WCHAR wbuf[512];
            char u8[512];
            GetWindowTextW(hwnd, wbuf, 512);
            WideCharToMultiByte(CP_UTF8, 0, wbuf, -1, u8, sizeof(u8), NULL, NULL);
            Tab *t = active_tab();
            if (t && t->mode == TAB_MODE_WEB) wv2_focus(t);
            else SetFocus(g_hwnd);
            navigate_tab(t, u8, 1, 0, NULL);
            return 0;
        }
        if (wp == 'A' && (GetKeyState(VK_CONTROL) & 0x8000)) {
            SendMessageW(hwnd, EM_SETSEL, 0, -1);
            return 0;
        }
    } else if (msg == WM_CHAR && (wp == '\r' || wp == 1)) {
        return 0;
    }
    return CallWindowProcW(g_orig_url_proc, hwnd, msg, wp, lp);
}

static LRESULT CALLBACK inline_edit_proc(HWND hwnd, UINT msg, WPARAM wp, LPARAM lp) {
    if (msg == WM_KEYDOWN) {
        if (wp == VK_RETURN) {
            WCHAR wbuf[192];
            char u8[192];
            GetWindowTextW(hwnd, wbuf, 192);
            WideCharToMultiByte(CP_UTF8, 0, wbuf, -1, u8, sizeof(u8), NULL, NULL);
            int idx = g_active_input_idx;
            hide_inline_edit();
            SetFocus(g_hwnd);
            submit_input(active_tab(), idx, u8);
            return 0;
        }
        if (wp == VK_ESCAPE) {
            hide_inline_edit();
            SetFocus(g_hwnd);
            return 0;
        }
    } else if (msg == WM_KILLFOCUS) {
        hide_inline_edit();
    } else if (msg == WM_CHAR && wp == '\r') {
        return 0;
    }
    return CallWindowProcW(g_orig_inline_proc, hwnd, msg, wp, lp);
}

static void refresh_edit_colors(HWND hwnd) {
    Palette pal = get_palette();
    if (g_url_bg_brush) DeleteObject(g_url_bg_brush);
    g_url_bg_brush = CreateSolidBrush(pal.input_bg);
    if (g_url_edit) InvalidateRect(g_url_edit, NULL, TRUE);
    if (hwnd) InvalidateRect(hwnd, NULL, FALSE);
}

/* Callbacks from wv2.c */
void app_on_wv2_ready(void) {
    if (!g_hwnd) return;
    compute_layout_rects(g_hwnd);
    if (wv2_is_unavailable()) {
        for (int i = 0; i < g_tab_count; i++) {
            if (g_tabs[i] && g_tabs[i]->mode == TAB_MODE_WEB) {
                g_tabs[i]->mode = TAB_MODE_LITE;
                navigate_tab(g_tabs[i], g_tabs[i]->url[0] ? g_tabs[i]->url : HOME_URL, 1, 0, NULL);
            }
        }
    } else {
        sync_tab_views();
    }
    InvalidateRect(g_hwnd, NULL, FALSE);
}

void app_on_wv2_tab_updated(Tab *t, int nav_changed) {
    if (t == active_tab()) {
        if (nav_changed) sync_url_bar();
        update_window_title();
    }
    if (g_hwnd) InvalidateRect(g_hwnd, NULL, FALSE);
}

void app_on_wv2_new_tab(const char *url) {
    open_new_tab(url, 1);
}

void app_on_wv2_fullscreen(Tab *t, int is_fs) {
    if (!g_hwnd || t != active_tab()) return;
    if (is_fs && !g_is_fullscreen) {
        g_is_fullscreen = 1;
        g_prev_style = GetWindowLongPtrW(g_hwnd, GWL_STYLE);
        g_prev_wp.length = sizeof(g_prev_wp);
        GetWindowPlacement(g_hwnd, &g_prev_wp);
        HMONITOR mon = MonitorFromWindow(g_hwnd, MONITOR_DEFAULTTOPRIMARY);
        MONITORINFO mi = {0};
        mi.cbSize = sizeof(mi);
        GetMonitorInfoW(mon, &mi);
        SetWindowLongPtrW(g_hwnd, GWL_STYLE, g_prev_style & ~WS_OVERLAPPEDWINDOW);
        SetWindowPos(
            g_hwnd, HWND_TOP,
            mi.rcMonitor.left, mi.rcMonitor.top,
            mi.rcMonitor.right - mi.rcMonitor.left,
            mi.rcMonitor.bottom - mi.rcMonitor.top,
            SWP_NOOWNERZORDER | SWP_FRAMECHANGED
        );
    } else if (!is_fs && g_is_fullscreen) {
        g_is_fullscreen = 0;
        SetWindowLongPtrW(g_hwnd, GWL_STYLE, g_prev_style);
        SetWindowPlacement(g_hwnd, &g_prev_wp);
        SetWindowPos(g_hwnd, NULL, 0, 0, 0, 0,
            SWP_NOMOVE | SWP_NOSIZE | SWP_NOZORDER | SWP_NOOWNERZORDER | SWP_FRAMECHANGED);
    }
    compute_layout_rects(g_hwnd);
    position_url_bar(g_hwnd);
    sync_tab_views();
    InvalidateRect(g_hwnd, NULL, FALSE);
}

static LRESULT CALLBACK wnd_proc(HWND hwnd, UINT msg, WPARAM wp, LPARAM lp) {
    switch (msg) {
    case WM_CREATE:
        init_fonts(hwnd);
        g_cur_arrow = LoadCursorW(NULL, IDC_ARROW);
        g_cur_hand = LoadCursorW(NULL, IDC_HAND);
        g_url_edit = CreateWindowExW(
            0, L"EDIT", L"",
            WS_CHILD | WS_VISIBLE | ES_AUTOHSCROLL,
            0, 0, 100, 20, hwnd, (HMENU)ID_URL_EDIT, NULL, NULL
        );
        SendMessageW(g_url_edit, WM_SETFONT, (WPARAM)g_fonts[FNT_UI], TRUE);
        g_orig_url_proc = (WNDPROC)SetWindowLongPtrW(g_url_edit, GWLP_WNDPROC, (LONG_PTR)url_edit_proc);

        g_inline_edit = CreateWindowExW(
            WS_EX_CLIENTEDGE, L"EDIT", L"",
            WS_CHILD | ES_AUTOHSCROLL,
            0, 0, 100, 24, hwnd, (HMENU)ID_INLINE_EDIT, NULL, NULL
        );
        SendMessageW(g_inline_edit, WM_SETFONT, (WPARAM)g_fonts[FNT_UI], TRUE);
        g_orig_inline_proc = (WNDPROC)SetWindowLongPtrW(g_inline_edit, GWLP_WNDPROC, (LONG_PTR)inline_edit_proc);

        refresh_edit_colors(hwnd);
        compute_layout_rects(hwnd);
        position_url_bar(hwnd);
        return 0;

    case WM_SIZE:
        hide_inline_edit();
        compute_layout_rects(hwnd);
        position_url_bar(hwnd);
        sync_tab_views();
        InvalidateRect(hwnd, NULL, FALSE);
        return 0;

    case WM_CTLCOLOREDIT: {
        Palette pal = get_palette();
        HDC ehdc = (HDC)wp;
        SetTextColor(ehdc, pal.text);
        SetBkColor(ehdc, pal.input_bg);
        return (LRESULT)g_url_bg_brush;
    }

    case WM_PAINT:
        paint_all(hwnd);
        return 0;

    case WM_ERASEBKGND:
        return 1;

    case WM_MOUSEMOVE: {
        if (g_is_fullscreen) return 0;
        int x = (int)(short)LOWORD(lp);
        int y = (int)(short)HIWORD(lp);
        HitResult nh = hit_test(x, y);
        int changed = (nh.kind != g_hover.kind || nh.index != g_hover.index || nh.link_off != g_hover.link_off);
        g_hover = nh;
        if (nh.kind == HIT_LINK) {
            Tab *t = active_tab();
            EnterCriticalSection(&g_tab_cs);
            extract_link_url(t, nh.link_off, g_hover_url, sizeof(g_hover_url));
            LeaveCriticalSection(&g_tab_cs);
            SetCursor(g_cur_hand);
        } else {
            g_hover_url[0] = '\0';
            SetCursor((nh.kind != HIT_NONE) ? g_cur_hand : g_cur_arrow);
        }
        if (changed) InvalidateRect(hwnd, NULL, FALSE);
        return 0;
    }

    case WM_SETCURSOR:
        if (LOWORD(lp) == HTCLIENT && g_hover.kind != HIT_NONE) {
            SetCursor(g_cur_hand);
            return TRUE;
        }
        break;

    case WM_LBUTTONDOWN: {
        if (g_is_fullscreen) return 0;
        SetFocus(hwnd);
        int x = (int)(short)LOWORD(lp);
        int y = (int)(short)HIWORD(lp);
        HitResult hr = hit_test(x, y);
        Tab *t = active_tab();

        if (hr.kind != HIT_INPUT) hide_inline_edit();

        switch (hr.kind) {
        case HIT_LOGO:
        case HIT_HOME:
            navigate_tab(t, HOME_URL, 1, 0, NULL);
            break;
        case HIT_TAB:
            if (hr.index != g_active_tab) {
                g_active_tab = hr.index;
                sync_tab_views();
                sync_url_bar();
                update_window_title();
                InvalidateRect(hwnd, NULL, FALSE);
            }
            break;
        case HIT_TAB_CLOSE:
            close_tab(hr.index);
            break;
        case HIT_TAB_NEW:
            open_new_tab(HOME_URL, 1);
            break;
        case HIT_BACK:
            go_back(t);
            break;
        case HIT_FWD:
            go_forward(t);
            break;
        case HIT_RELOAD:
            if (t) {
                if (t->mode == TAB_MODE_WEB) {
                    if (t->loading) wv2_stop(t);
                    else wv2_reload(t);
                } else if (t->loading) {
                    EnterCriticalSection(&g_tab_cs);
                    t->load_gen++;
                    t->loading = 0;
                    lstrcpynA(t->status, "Stopped", sizeof(t->status));
                    LeaveCriticalSection(&g_tab_cs);
                    InvalidateRect(hwnd, NULL, FALSE);
                } else {
                    navigate_tab(t, t->url, 0, 0, NULL);
                }
            }
            break;
        case HIT_MODE:
            toggle_tab_mode(t);
            break;
        case HIT_ADBLOCK:
            g_adblock_enabled = !g_adblock_enabled;
            if (t) {
                if (t->mode == TAB_MODE_WEB) {
                    wv2_reload(t);
                } else if (strcmp(t->url, HOME_URL) != 0) {
                    navigate_tab(t, t->url, 0, 0, NULL);
                }
            }
            InvalidateRect(hwnd, NULL, FALSE);
            break;
        case HIT_THEME:
            g_dark_mode = !g_dark_mode;
            refresh_edit_colors(hwnd);
            if (t && t->mode == TAB_MODE_WEB && strcmp(t->url, HOME_URL) == 0) {
                wv2_navigate(t, HOME_URL);
            }
            break;
        case HIT_LINK: {
            char url[512];
            EnterCriticalSection(&g_tab_cs);
            extract_link_url(t, hr.link_off, url, sizeof(url));
            LeaveCriticalSection(&g_tab_cs);
            if (url[0]) {
                if (GetKeyState(VK_CONTROL) & 0x8000) {
                    open_new_tab(url, 1);
                } else {
                    navigate_tab(t, url, 1, 0, NULL);
                }
            }
            break;
        }
        case HIT_INPUT:
            for (int i = 0; i < g_vis_input_count; i++) {
                if (g_vis_inputs[i].input_idx == hr.index && t) {
                    RECT rc = g_vis_inputs[i].rc;
                    int x_off = rc.right - S(68);
                    if (x >= x_off) {
                        submit_input(t, hr.index, t->inputs[hr.index].value);
                    } else {
                        g_active_input_idx = hr.index;
                        WCHAR wv[192];
                        MultiByteToWideChar(CP_UTF8, 0, t->inputs[hr.index].value, -1, wv, 192);
                        SetWindowTextW(g_inline_edit, wv);
                        MoveWindow(g_inline_edit, rc.left + 2, rc.top + 2, (rc.right - rc.left) - S(72), (rc.bottom - rc.top) - 4, TRUE);
                        ShowWindow(g_inline_edit, SW_SHOW);
                        SetFocus(g_inline_edit);
                        SendMessageW(g_inline_edit, EM_SETSEL, 0, -1);
                    }
                    break;
                }
            }
            break;
        default:
            break;
        }
        return 0;
    }

    case WM_MBUTTONDOWN: {
        int x = (int)(short)LOWORD(lp);
        int y = (int)(short)HIWORD(lp);
        HitResult hr = hit_test(x, y);
        if (hr.kind == HIT_TAB) {
            close_tab(hr.index);
        } else if (hr.kind == HIT_LINK) {
            char url[512];
            EnterCriticalSection(&g_tab_cs);
            extract_link_url(active_tab(), hr.link_off, url, sizeof(url));
            LeaveCriticalSection(&g_tab_cs);
            if (url[0]) open_new_tab(url, 0);
        }
        return 0;
    }

    case WM_MOUSEWHEEL: {
        Tab *t = active_tab();
        if (t && t->mode == TAB_MODE_LITE) {
            hide_inline_edit();
            int delta = GET_WHEEL_DELTA_WPARAM(wp);
            t->scroll_y -= (delta / 120) * S(60);
            InvalidateRect(hwnd, NULL, FALSE);
        }
        return 0;
    }

    case WM_XBUTTONDOWN: {
        WORD btn = GET_XBUTTON_WPARAM(wp);
        if (btn == XBUTTON1) go_back(active_tab());
        else if (btn == XBUTTON2) go_forward(active_tab());
        return TRUE;
    }

    case WM_KEYDOWN: {
        int ctrl = (GetKeyState(VK_CONTROL) & 0x8000) != 0;
        int alt = (GetKeyState(VK_MENU) & 0x8000) != 0;
        int shift = (GetKeyState(VK_SHIFT) & 0x8000) != 0;
        Tab *t = active_tab();

        if ((ctrl && wp == 'L') || (alt && wp == 'D')) {
            SetFocus(g_url_edit);
            SendMessageW(g_url_edit, EM_SETSEL, 0, -1);
            return 0;
        }
        if (ctrl && wp == 'T') {
            open_new_tab(HOME_URL, 1);
            SetFocus(g_url_edit);
            SendMessageW(g_url_edit, EM_SETSEL, 0, -1);
            return 0;
        }
        if (ctrl && wp == 'W') {
            close_tab(g_active_tab);
            return 0;
        }
        if (ctrl && wp == VK_TAB) {
            if (g_tab_count > 1) {
                g_active_tab = (g_active_tab + (shift ? g_tab_count - 1 : 1)) % g_tab_count;
                sync_tab_views();
                sync_url_bar();
                update_window_title();
                InvalidateRect(hwnd, NULL, FALSE);
            }
            return 0;
        }
        if (wp == VK_F5 || (ctrl && wp == 'R')) {
            if (t) {
                if (t->mode == TAB_MODE_WEB) wv2_reload(t);
                else navigate_tab(t, t->url, 0, 0, NULL);
            }
            return 0;
        }
        if (alt && wp == VK_LEFT)  { go_back(t); return 0; }
        if (alt && wp == VK_RIGHT) { go_forward(t); return 0; }
        if (ctrl && wp == 'C') {
            if (g_hover_url[0]) copy_text_to_clipboard(g_hover_url);
            else if (t) copy_text_to_clipboard(t->url);
            return 0;
        }
        if (t && t->mode == TAB_MODE_LITE) {
            int vh = g_rc_view.bottom - g_rc_view.top;
            if (wp == VK_DOWN)  { t->scroll_y += S(40); InvalidateRect(hwnd, NULL, FALSE); }
            if (wp == VK_UP)    { t->scroll_y -= S(40); InvalidateRect(hwnd, NULL, FALSE); }
            if (wp == VK_NEXT)  { t->scroll_y += vh - S(40); InvalidateRect(hwnd, NULL, FALSE); }
            if (wp == VK_PRIOR) { t->scroll_y -= vh - S(40); InvalidateRect(hwnd, NULL, FALSE); }
            if (wp == VK_HOME)  { t->scroll_y = 0; InvalidateRect(hwnd, NULL, FALSE); }
            if (wp == VK_END)   { t->scroll_y = (int32_t)t->content_height; InvalidateRect(hwnd, NULL, FALSE); }
        }
        return 0;
    }

    case WM_APP_LOAD_COMPLETE: {
        Tab *loaded = (Tab *)lp;
        if (loaded == active_tab()) {
            sync_url_bar();
            update_window_title();
        }
        InvalidateRect(hwnd, NULL, FALSE);
        return 0;
    }

    case WM_DESTROY:
        for (int i = 0; i < g_tab_count; i++) {
            wv2_detach_tab(g_tabs[i]);
        }
        if (g_memdc) {
            SelectObject(g_memdc, g_oldbmp);
            DeleteObject(g_membmp);
            DeleteDC(g_memdc);
            g_memdc = NULL;
        }
        if (g_url_bg_brush) DeleteObject(g_url_bg_brush);
        for (int f = 0; f < FNT_COUNT; f++) {
            if (g_fonts[f]) DeleteObject(g_fonts[f]);
        }
        PostQuitMessage(0);
        return 0;
    }
    return DefWindowProcW(hwnd, msg, wp, lp);
}

static void query_exe_size(void) {
    WCHAR path[MAX_PATH];
    if (GetModuleFileNameW(NULL, path, MAX_PATH) > 0) {
        WIN32_FILE_ATTRIBUTE_DATA fad;
        if (GetFileAttributesExW(path, GetFileExInfoStandard, &fad)) {
            g_exe_size_bytes = ((uint64_t)fad.nFileSizeHigh << 32) | fad.nFileSizeLow;
        }
    }
}

int WINAPI WinMain(HINSTANCE hInst, HINSTANCE hPrev, LPSTR cmdLine, int nShow) {
    (void)hPrev;

    InitializeCriticalSection(&g_tab_cs);
    query_exe_size();
    net_init();

    HICON hIcon = LoadIconW(hInst, MAKEINTRESOURCEW(IDI_APP_ICON));
    if (!hIcon) hIcon = LoadIconW(NULL, IDI_APPLICATION);

    WNDCLASSW wc = {0};
    wc.lpfnWndProc = wnd_proc;
    wc.hInstance = hInst;
    wc.lpszClassName = L"4xBrowserWnd";
    wc.hCursor = LoadCursorW(NULL, IDC_ARROW);
    wc.hIcon = hIcon;
    RegisterClassW(&wc);

    g_hwnd = CreateWindowExW(
        0, wc.lpszClassName, APP_NAME_W,
        WS_OVERLAPPEDWINDOW | WS_CLIPCHILDREN,
        CW_USEDEFAULT, CW_USEDEFAULT, 1140, 800,
        NULL, NULL, hInst, NULL
    );

    SendMessageW(g_hwnd, WM_SETICON, ICON_BIG, (LPARAM)hIcon);
    SendMessageW(g_hwnd, WM_SETICON, ICON_SMALL, (LPARAM)hIcon);

    ShowWindow(g_hwnd, nShow ? nShow : SW_SHOW);
    UpdateWindow(g_hwnd);

    wv2_init(g_hwnd);

    const char *start_url = (cmdLine && cmdLine[0]) ? cmdLine : HOME_URL;
    open_new_tab(start_url, 1);

    MSG msg;
    while (GetMessageW(&msg, NULL, 0, 0) > 0) {
        TranslateMessage(&msg);
        DispatchMessageW(&msg);
    }

    EnterCriticalSection(&g_tab_cs);
    for (int i = 0; i < g_tab_count; i++) {
        wv2_detach_tab(g_tabs[i]);
        tab_destroy(g_tabs[i]);
        g_tabs[i] = NULL;
    }
    g_tab_count = 0;
    LeaveCriticalSection(&g_tab_cs);

    wv2_shutdown();
    net_shutdown();
    DeleteCriticalSection(&g_tab_cs);
    return (int)msg.wParam;
}
