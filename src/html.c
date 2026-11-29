#include "browser.h"
#include <string.h>
#include <stdio.h>
#include <stdlib.h>

enum {
    ST_TEXT = 0,
    ST_TAG_START,
    ST_TAG_NAME,
    ST_TAG_WS,
    ST_ATTR_NAME,
    ST_ATTR_EQ,
    ST_ATTR_VAL_START,
    ST_ATTR_VAL,
    ST_COMMENT,
    ST_DOCTYPE,
    ST_RAWTEXT
};

static int ci_cmp(const char *a, const char *b) {
    while (*a && *b) {
        char ca = (*a >= 'A' && *a <= 'Z') ? (char)(*a + 32) : *a;
        char cb = (*b >= 'A' && *b <= 'Z') ? (char)(*b + 32) : *b;
        if (ca != cb) return (unsigned char)ca - (unsigned char)cb;
        a++;
        b++;
    }
    return (unsigned char)*a - (unsigned char)*b;
}

static void str_lower(char *s) {
    for (; *s; s++) {
        if (*s >= 'A' && *s <= 'Z') *s += 32;
    }
}

static int is_void_tag(const char *tag) {
    static const char *const voids[] = {
        "area", "base", "br", "col", "embed", "hr", "img", "input",
        "link", "meta", "param", "source", "track", "wbr"
    };
    for (size_t i = 0; i < sizeof(voids) / sizeof(voids[0]); i++) {
        if (strcmp(tag, voids[i]) == 0) return 1;
    }
    return 0;
}

static int is_always_skip_tag(const char *tag) {
    static const char *const skips[] = {
        "script", "style", "noscript", "svg", "iframe",
        "template", "canvas", "video", "audio", "object", "embed"
    };
    for (size_t i = 0; i < sizeof(skips) / sizeof(skips[0]); i++) {
        if (strcmp(tag, skips[i]) == 0) return 1;
    }
    return 0;
}

static int has_control_chars(const char *s) {
    for (; *s; s++) {
        uint8_t c = (uint8_t)*s;
        if (c < 0x20 || c == 0x7F) return 1;
    }
    return 0;
}

int url_is_safe_scheme(const char *url) {
    if (!url) return 0;
    while (*url == ' ' || *url == '\t' || *url == '\r' || *url == '\n') url++;
    if (!*url || has_control_chars(url)) return 0;
    if (_strnicmp(url, "http://", 7) == 0 || _strnicmp(url, "https://", 8) == 0) return 1;
    if (_stricmp(url, HOME_URL) == 0) return 1;
    return 0;
}

int url_is_local_host(const char *host) {
    if (!host || !host[0]) return 0;
    char clean[256];
    const char *p = host;
    int bracketed = (*p == '[');
    if (bracketed) p++;
    size_t i = 0;
    while (p[i] && (bracketed ? (p[i] != ']') : (p[i] != ':')) && p[i] != '/' && i < sizeof(clean) - 1) {
        char c = p[i];
        clean[i] = (c >= 'A' && c <= 'Z') ? (char)(c + 32) : c;
        i++;
    }
    clean[i] = '\0';
    while (i > 0 && clean[i - 1] == '.') clean[--i] = '\0';
    if (!clean[0]) return 0;
    if (strcmp(clean, "localhost") == 0 || strcmp(clean, "0.0.0.0") == 0 ||
        strcmp(clean, "::1") == 0 || strcmp(clean, "0:0:0:0:0:0:0:1") == 0 ||
        strncmp(clean, "127.", 4) == 0 || strncmp(clean, "169.254.", 8) == 0 ||
        (strchr(clean, ':') && (strncmp(clean, "fe80:", 5) == 0 ||
         strncmp(clean, "fc", 2) == 0 || strncmp(clean, "fd", 2) == 0))) {
        return 1;
    }
    if (i > 10 && strcmp(clean + i - 10, ".localhost") == 0) return 1;
    if (i > 6 && strcmp(clean + i - 6, ".local") == 0) return 1;
    return 0;
}

static int has_explicit_scheme(const char *s) {
    if (!s || !((*s >= 'a' && *s <= 'z') || (*s >= 'A' && *s <= 'Z'))) return 0;
    for (const char *p = s + 1; *p && *p != '/' && *p != '?' && *p != '#'; p++) {
        if (*p == ':') return 1;
        if (!((*p >= 'a' && *p <= 'z') || (*p >= 'A' && *p <= 'Z') ||
              (*p >= '0' && *p <= '9') || *p == '+' || *p == '-' || *p == '.')) {
            return 0;
        }
    }
    return 0;
}

void url_resolve(const char *base, const char *rel, char *out, size_t out_sz) {
    if (!out || out_sz == 0) return;
    out[0] = '\0';
    if (!rel) return;

    while (*rel == ' ' || *rel == '\t' || *rel == '\r' || *rel == '\n') rel++;
    if (has_control_chars(rel)) return;

    if (!*rel) {
        if (base && url_is_safe_scheme(base)) lstrcpynA(out, base, (int)out_sz);
        return;
    }

    if (_stricmp(rel, HOME_URL) == 0 || _stricmp(rel, "about:home") == 0) {
        lstrcpynA(out, HOME_URL, (int)out_sz);
        return;
    }

    if (has_explicit_scheme(rel)) {
        if (_strnicmp(rel, "http://", 7) == 0 || _strnicmp(rel, "https://", 8) == 0) {
            lstrcpynA(out, rel, (int)out_sz);
        }
        return;
    }

    if (!base || !base[0]) return;
    if (_strnicmp(base, "http://", 7) != 0 && _strnicmp(base, "https://", 8) != 0) {
        return;
    }

    /* Extract scheme://authority from base */
    const char *scheme_end = strstr(base, "://");
    if (!scheme_end) {
        lstrcpynA(out, rel, (int)out_sz);
        return;
    }
    size_t scheme_len = (size_t)(scheme_end - base);
    const char *auth_start = scheme_end + 3;
    const char *path_start = strchr(auth_start, '/');
    const char *q_start = strchr(auth_start, '?');
    const char *frag_start = strchr(auth_start, '#');
    const char *auth_end = path_start;
    if (!auth_end || (q_start && q_start < auth_end)) auth_end = q_start;
    if (!auth_end || (frag_start && frag_start < auth_end)) auth_end = frag_start;
    if (!auth_end) auth_end = base + strlen(base);

    /* Protocol-relative //host/path */
    if (rel[0] == '/' && rel[1] == '/') {
        snprintf(out, out_sz, "%.*s:%s", (int)scheme_len, base, rel);
        return;
    }

    /* Root-relative /path */
    if (rel[0] == '/') {
        snprintf(out, out_sz, "%.*s%s", (int)(auth_end - base), base, rel);
        return;
    }

    /* Fragment-only #frag */
    if (rel[0] == '#') {
        size_t blen = frag_start ? (size_t)(frag_start - base) : strlen(base);
        snprintf(out, out_sz, "%.*s%s", (int)blen, base, rel);
        return;
    }

    /* Query-only ?q */
    if (rel[0] == '?') {
        const char *cut = q_start ? q_start : frag_start;
        size_t blen = cut ? (size_t)(cut - base) : strlen(base);
        snprintf(out, out_sz, "%.*s%s", (int)blen, base, rel);
        return;
    }

    /* Relative path */
    char dir[512];
    if (!path_start) {
        snprintf(dir, sizeof(dir), "%.*s/", (int)(auth_end - base), base);
    } else {
        const char *cut = q_start ? q_start : frag_start;
        size_t plen = cut ? (size_t)(cut - base) : strlen(base);
        if (plen >= sizeof(dir)) plen = sizeof(dir) - 1;
        memcpy(dir, base, plen);
        dir[plen] = '\0';
        char *last_slash = strrchr(dir + (auth_end - base), '/');
        if (last_slash) *(last_slash + 1) = '\0';
    }

    /* Handle ./ and ../ segments simply */
    const char *rp = rel;
    while (rp[0] == '.') {
        if (rp[1] == '/') {
            rp += 2;
        } else if (rp[1] == '.' && rp[2] == '/') {
            rp += 3;
            size_t dlen = strlen(dir);
            size_t min_len = (size_t)(auth_end - base) + 1;
            if (dlen > min_len) {
                dir[dlen - 1] = '\0';
                char *prev = strrchr(dir + min_len - 1, '/');
                if (prev) *(prev + 1) = '\0';
            }
        } else {
            break;
        }
    }
    snprintf(out, out_sz, "%s%s", dir, rp);
}

static void encode_utf8(uint32_t cp, char *out, int *out_len) {
    if (cp == 0 || cp > 0x10FFFF) {
        out[0] = '?';
        *out_len = 1;
    } else if (cp < 0x80) {
        out[0] = (char)cp;
        *out_len = 1;
    } else if (cp < 0x800) {
        out[0] = (char)(0xC0 | (cp >> 6));
        out[1] = (char)(0x80 | (cp & 0x3F));
        *out_len = 2;
    } else if (cp < 0x10000) {
        out[0] = (char)(0xE0 | (cp >> 12));
        out[1] = (char)(0x80 | ((cp >> 6) & 0x3F));
        out[2] = (char)(0x80 | (cp & 0x3F));
        *out_len = 3;
    } else {
        out[0] = (char)(0xF0 | (cp >> 18));
        out[1] = (char)(0x80 | ((cp >> 12) & 0x3F));
        out[2] = (char)(0x80 | ((cp >> 6) & 0x3F));
        out[3] = (char)(0x80 | (cp & 0x3F));
        *out_len = 4;
    }
}

static uint32_t decode_entity(const char *ent) {
    if (ent[0] == '#') {
        if (ent[1] == 'x' || ent[1] == 'X') {
            return (uint32_t)strtoul(ent + 2, NULL, 16);
        }
        return (uint32_t)strtoul(ent + 1, NULL, 10);
    }
    static const struct { const char *name; uint32_t cp; } map[] = {
        {"amp", '&'}, {"lt", '<'}, {"gt", '>'}, {"quot", '"'}, {"apos", '\''},
        {"nbsp", ' '}, {"ndash", 0x2013}, {"mdash", 0x2014}, {"hellip", 0x2026},
        {"copy", 0x00A9}, {"reg", 0x00AE}, {"trade", 0x2122}, {"bull", 0x2022},
        {"middot", 0x00B7}, {"laquo", 0x00AB}, {"raquo", 0x00BB},
        {"lsquo", 0x2018}, {"rsquo", 0x2019}, {"ldquo", 0x201C}, {"rdquo", 0x201D},
        {"euro", 0x20AC}, {"pound", 0x00A3}, {"times", 0x00D7}, {"divide", 0x00F7},
        {"rarr", 0x2192}, {"larr", 0x2190}, {"uarr", 0x2191}, {"darr", 0x2193},
        {"aacute", 0x00E1}, {"eacute", 0x00E9}, {"iacute", 0x00ED}, {"oacute", 0x00F3},
        {"ouml", 0x00F6}, {"uacute", 0x00FA}, {"uuml", 0x00FC},
        {"Aacute", 0x00C1}, {"Eacute", 0x00C9}, {"Iacute", 0x00CD}, {"Oacute", 0x00D3},
        {"Ouml", 0x00D6}, {"Uacute", 0x00DA}, {"Uuml", 0x00DC}
    };
    for (size_t i = 0; i < sizeof(map) / sizeof(map[0]); i++) {
        if (strcmp(ent, map[i].name) == 0) return map[i].cp;
    }
    return 0;
}

static void emit_style(HtmlParser *hp, TextStyle sty) {
    if (hp->cur_style != (uint8_t)sty) {
        hp->cur_style = (uint8_t)sty;
        tab_stream_set_style(hp->tab, sty);
    }
}

static TextStyle active_base_style(const HtmlParser *hp) {
    if (hp->heading_level == 1) return STY_H1;
    if (hp->heading_level == 2) return STY_H2;
    if (hp->heading_level >= 3) return STY_H3;
    if (hp->in_pre) return STY_CODE;
    if (hp->quote_depth > 0) return STY_QUOTE;
    return STY_NORMAL;
}

static void emit_newlines(HtmlParser *hp, int count) {
    if (hp->tab->stream_len == 0) return;
    while (hp->newlines < count) {
        tab_stream_putc(hp->tab, '\n');
        hp->newlines++;
    }
    hp->pending_space = 0;
}

static void emit_text_bytes(HtmlParser *hp, const char *s, int len) {
    if (hp->in_title) {
        for (int i = 0; i < len && hp->title_len < (int)sizeof(hp->tab->title) - 1; i++) {
            char c = s[i];
            if (c == '\r' || c == '\n' || c == '\t') c = ' ';
            if (c == ' ' && (hp->title_len == 0 || hp->tab->title[hp->title_len - 1] == ' ')) continue;
            hp->tab->title[hp->title_len++] = c;
        }
        hp->tab->title[hp->title_len] = '\0';
        return;
    }
    if (hp->skip_depth > 0) return;

    for (int i = 0; i < len; i++) {
        uint8_t c = (uint8_t)s[i];
        if (!hp->in_pre) {
            if (c == ' ' || c == '\t' || c == '\r' || c == '\n') {
                if (hp->newlines == 0 && hp->tab->stream_len > 0) {
                    hp->pending_space = 1;
                }
                continue;
            }
            if (c < 0x20) continue;
            if (hp->pending_space) {
                tab_stream_putc(hp->tab, ' ');
                hp->pending_space = 0;
            }
            hp->newlines = 0;
            tab_stream_putc(hp->tab, c);
        } else {
            if (c == '\r') continue;
            if (c == '\t') {
                tab_stream_append(hp->tab, "    ", 4);
                hp->newlines = 0;
                continue;
            }
            if (c == '\n') {
                tab_stream_putc(hp->tab, '\n');
                hp->newlines++;
                continue;
            }
            if (c < 0x20) continue;
            hp->newlines = 0;
            tab_stream_putc(hp->tab, c);
        }
    }
}

static void emit_str(HtmlParser *hp, const char *s) {
    emit_text_bytes(hp, s, (int)strlen(s));
}

static void flush_entity(HtmlParser *hp) {
    hp->ent_buf[hp->ent_len] = '\0';
    uint32_t cp = decode_entity(hp->ent_buf);
    if (cp > 0) {
        char u8[8];
        int ulen = 0;
        encode_utf8(cp, u8, &ulen);
        emit_text_bytes(hp, u8, ulen);
    } else {
        emit_text_bytes(hp, "&", 1);
        emit_text_bytes(hp, hp->ent_buf, hp->ent_len);
        emit_text_bytes(hp, ";", 1);
    }
    hp->ent_len = 0;
}

static void reset_tag_attrs(HtmlParser *hp) {
    hp->attr_name_len = 0;
    hp->attr_val_len = 0;
    hp->cur_href[0] = '\0';
    hp->cur_id[0] = '\0';
    hp->cur_class[0] = '\0';
    hp->cur_alt[0] = '\0';
    hp->cur_type[0] = '\0';
    hp->cur_name[0] = '\0';
    hp->cur_val[0] = '\0';
    hp->cur_placeholder[0] = '\0';
    hp->cur_action[0] = '\0';
    hp->cur_width = -1;
    hp->cur_height = -1;
    hp->cur_method_post = 0;
}

static void commit_attribute(HtmlParser *hp) {
    hp->attr_name[hp->attr_name_len] = '\0';
    hp->attr_val[hp->attr_val_len] = '\0';
    str_lower(hp->attr_name);

    if (strcmp(hp->attr_name, "href") == 0) {
        lstrcpynA(hp->cur_href, hp->attr_val, sizeof(hp->cur_href));
    } else if (strcmp(hp->attr_name, "src") == 0 && !hp->cur_href[0]) {
        lstrcpynA(hp->cur_href, hp->attr_val, sizeof(hp->cur_href));
    } else if (strcmp(hp->attr_name, "id") == 0) {
        lstrcpynA(hp->cur_id, hp->attr_val, sizeof(hp->cur_id));
    } else if (strcmp(hp->attr_name, "class") == 0) {
        lstrcpynA(hp->cur_class, hp->attr_val, sizeof(hp->cur_class));
    } else if (strcmp(hp->attr_name, "alt") == 0) {
        lstrcpynA(hp->cur_alt, hp->attr_val, sizeof(hp->cur_alt));
    } else if (strcmp(hp->attr_name, "type") == 0) {
        lstrcpynA(hp->cur_type, hp->attr_val, sizeof(hp->cur_type));
        str_lower(hp->cur_type);
    } else if (strcmp(hp->attr_name, "name") == 0) {
        lstrcpynA(hp->cur_name, hp->attr_val, sizeof(hp->cur_name));
    } else if (strcmp(hp->attr_name, "value") == 0) {
        lstrcpynA(hp->cur_val, hp->attr_val, sizeof(hp->cur_val));
    } else if (strcmp(hp->attr_name, "placeholder") == 0) {
        lstrcpynA(hp->cur_placeholder, hp->attr_val, sizeof(hp->cur_placeholder));
    } else if (strcmp(hp->attr_name, "action") == 0) {
        lstrcpynA(hp->cur_action, hp->attr_val, sizeof(hp->cur_action));
    } else if (strcmp(hp->attr_name, "method") == 0) {
        if (ci_cmp(hp->attr_val, "post") == 0) hp->cur_method_post = 1;
    } else if (strcmp(hp->attr_name, "width") == 0) {
        if (hp->attr_val[0] >= '0' && hp->attr_val[0] <= '9' && !strchr(hp->attr_val, '%')) {
            hp->cur_width = atoi(hp->attr_val);
        }
    } else if (strcmp(hp->attr_name, "height") == 0) {
        if (hp->attr_val[0] >= '0' && hp->attr_val[0] <= '9' && !strchr(hp->attr_val, '%')) {
            hp->cur_height = atoi(hp->attr_val);
        }
    } else if (strcmp(hp->attr_name, "charset") == 0) {
        if (ci_cmp(hp->attr_val, "utf-8") == 0 || ci_cmp(hp->attr_val, "utf8") == 0) {
            hp->is_utf8 = 1;
        }
    }

    hp->attr_name_len = 0;
    hp->attr_val_len = 0;
}

static void handle_open_tag(HtmlParser *hp, const char *tag, int self_closing) {
    /* If currently inside a skipped subtree, only track nested same tags */
    if (hp->skip_depth > 0) {
        if (!self_closing && !is_void_tag(tag) && strcmp(tag, hp->skip_tag) == 0) {
            hp->skip_depth++;
        }
        return;
    }

    if (strcmp(tag, "title") == 0) {
        hp->in_title = 1;
        hp->title_len = 0;
        return;
    }

    if (strcmp(tag, "base") == 0 && hp->cur_href[0]) {
        char resolved[512];
        url_resolve(hp->base_url, hp->cur_href, resolved, sizeof(resolved));
        if (resolved[0]) lstrcpynA(hp->base_url, resolved, sizeof(hp->base_url));
        return;
    }

    if (is_always_skip_tag(tag)) {
        if (hp->adblock_enabled && (strcmp(tag, "script") == 0 || strcmp(tag, "iframe") == 0)) {
            if (hp->cur_href[0] && adblock_is_blocked_url(hp->cur_href)) {
                hp->tab->blocked_count++;
            } else if (strcmp(tag, "iframe") == 0) {
                hp->tab->blocked_count++;
            }
        }
        if (!self_closing && !is_void_tag(tag)) {
            hp->skip_depth = 1;
            lstrcpynA(hp->skip_tag, tag, sizeof(hp->skip_tag));
        }
        return;
    }

    /* Skip <head>, <meta>, <link> metadata safely */
    if (strcmp(tag, "head") == 0) {
        if (!self_closing) {
            hp->skip_depth = 1;
            lstrcpynA(hp->skip_tag, "head", sizeof(hp->skip_tag));
        }
        return;
    }

    /* Wait: <title> inside <head> - allow <title> even if head skipped?
       Better: check if tag == "head" we set skip_depth ONLY after handling title!
       Actually, we want <title> inside <head> to work! So handle head by NOT skipping head here,
       instead skip <style>/<script> inside <head>, and ignore <meta>/<link>! */

    /* Cosmetic Ad & Tracker Container Blocker */
    if (hp->adblock_enabled) {
        int is_ad_tag = (strcmp(tag, "amp-ad") == 0 || strcmp(tag, "amp-analytics") == 0 || strcmp(tag, "amp-embed") == 0);
        int is_ad_attr = adblock_is_cosmetic_ad(hp->cur_id) || adblock_is_cosmetic_ad(hp->cur_class);
        if (is_ad_tag || is_ad_attr) {
            hp->tab->blocked_count++;
            if (!self_closing && !is_void_tag(tag)) {
                hp->skip_depth = 1;
                lstrcpynA(hp->skip_tag, tag, sizeof(hp->skip_tag));
            }
            return;
        }
    }

    if (strcmp(tag, "h1") == 0 || strcmp(tag, "h2") == 0 || strcmp(tag, "h3") == 0 ||
        strcmp(tag, "h4") == 0 || strcmp(tag, "h5") == 0 || strcmp(tag, "h6") == 0) {
        emit_newlines(hp, 2);
        hp->heading_level = tag[1] - '0';
        emit_style(hp, active_base_style(hp));
    } else if (strcmp(tag, "p") == 0 || strcmp(tag, "div") == 0 ||
               strcmp(tag, "section") == 0 || strcmp(tag, "article") == 0 ||
               strcmp(tag, "header") == 0 || strcmp(tag, "main") == 0 ||
               strcmp(tag, "footer") == 0 || strcmp(tag, "nav") == 0 ||
               strcmp(tag, "table") == 0 || strcmp(tag, "tr") == 0) {
        emit_newlines(hp, strcmp(tag, "p") == 0 ? 2 : 1);
    } else if (strcmp(tag, "br") == 0) {
        if (hp->tab->stream_len > 0) {
            tab_stream_putc(hp->tab, '\n');
            hp->newlines++;
            hp->pending_space = 0;
        }
    } else if (strcmp(tag, "hr") == 0) {
        emit_newlines(hp, 1);
        emit_style(hp, STY_HR);
        tab_stream_putc(hp->tab, '\n');
        hp->newlines = 1;
        emit_style(hp, active_base_style(hp));
    } else if (strcmp(tag, "ul") == 0 || strcmp(tag, "ol") == 0) {
        hp->list_depth++;
        emit_newlines(hp, 1);
    } else if (strcmp(tag, "li") == 0) {
        emit_newlines(hp, 1);
        for (int i = 1; i < hp->list_depth && i < 4; i++) {
            tab_stream_append(hp->tab, "  ", 2);
        }
        tab_stream_append(hp->tab, "\xE2\x80\xA2 ", 4); /* UTF-8 bullet + space */
        hp->newlines = 0;
        hp->pending_space = 0;
    } else if (strcmp(tag, "blockquote") == 0) {
        emit_newlines(hp, 2);
        hp->quote_depth++;
        emit_style(hp, active_base_style(hp));
    } else if (strcmp(tag, "pre") == 0) {
        emit_newlines(hp, 2);
        hp->in_pre = 1;
        emit_style(hp, STY_CODE);
    } else if (strcmp(tag, "code") == 0 || strcmp(tag, "kbd") == 0 || strcmp(tag, "tt") == 0) {
        if (!hp->in_pre && hp->heading_level == 0) emit_style(hp, STY_CODE);
    } else if (strcmp(tag, "b") == 0 || strcmp(tag, "strong") == 0) {
        if (hp->heading_level == 0) emit_style(hp, STY_BOLD);
    } else if (strcmp(tag, "i") == 0 || strcmp(tag, "em") == 0) {
        if (hp->heading_level == 0) emit_style(hp, STY_ITALIC);
    } else if (strcmp(tag, "td") == 0 || strcmp(tag, "th") == 0) {
        if (hp->newlines == 0 && hp->tab->stream_len > 0) {
            emit_str(hp, " | ");
            hp->pending_space = 0;
        }
    } else if (strcmp(tag, "a") == 0) {
        if (hp->cur_href[0]) {
            char resolved[512];
            url_resolve(hp->base_url, hp->cur_href, resolved, sizeof(resolved));
            if (resolved[0]) {
                if (hp->adblock_enabled && adblock_is_blocked_url(resolved)) {
                    hp->tab->blocked_count++;
                    if (!self_closing) {
                        hp->skip_depth = 1;
                        lstrcpynA(hp->skip_tag, "a", sizeof(hp->skip_tag));
                    }
                    return;
                }
                if (hp->adblock_enabled) {
                    int stripped = adblock_clean_url(resolved);
                    if (stripped > 0) hp->tab->blocked_count += (uint32_t)stripped;
                }
                if (hp->in_link) {
                    tab_stream_end_link(hp->tab);
                }
                if (tab_stream_begin_link(hp->tab, resolved)) {
                    hp->in_link = 1;
                }
            }
        }
    } else if (strcmp(tag, "img") == 0) {
        char resolved[512] = {0};
        if (hp->cur_href[0]) url_resolve(hp->base_url, hp->cur_href, resolved, sizeof(resolved));
        int is_pixel = (hp->cur_width == 1 || hp->cur_height == 1 || hp->cur_width == 0 || hp->cur_height == 0);
        int is_ad_img = (hp->adblock_enabled && resolved[0] && adblock_is_blocked_url(resolved));
        if (is_pixel || is_ad_img) {
            if (hp->adblock_enabled) hp->tab->blocked_count++;
        } else if (hp->cur_alt[0] && strlen(hp->cur_alt) >= 2) {
            TextStyle prev = (TextStyle)hp->cur_style;
            emit_style(hp, STY_DIM);
            emit_str(hp, "[");
            emit_str(hp, hp->cur_alt);
            emit_str(hp, "]");
            emit_style(hp, prev);
        }
    } else if (strcmp(tag, "form") == 0) {
        hp->in_form = 1;
        hp->form_is_post = hp->cur_method_post;
        if (hp->cur_action[0]) {
            url_resolve(hp->base_url, hp->cur_action, hp->form_action, sizeof(hp->form_action));
        } else {
            lstrcpynA(hp->form_action, hp->base_url, sizeof(hp->form_action));
        }
    } else if (strcmp(tag, "input") == 0) {
        if (!hp->cur_type[0] || strcmp(hp->cur_type, "text") == 0 || strcmp(hp->cur_type, "search") == 0) {
            const char *act = hp->in_form ? hp->form_action : hp->base_url;
            if (!url_is_safe_scheme(act)) return;
            TabInput inp;
            memset(&inp, 0, sizeof(inp));
            lstrcpynA(inp.action, act, sizeof(inp.action));
            lstrcpynA(inp.param_name, hp->cur_name[0] ? hp->cur_name : "q", sizeof(inp.param_name));
            lstrcpynA(inp.value, hp->cur_val, sizeof(inp.value));
            lstrcpynA(inp.label, hp->cur_placeholder[0] ? hp->cur_placeholder : "Search / Input", sizeof(inp.label));
            inp.is_post = (uint8_t)hp->form_is_post;
            emit_newlines(hp, 1);
            tab_stream_add_input(hp->tab, &inp);
            emit_newlines(hp, 1);
        }
    }
}

static void handle_close_tag(HtmlParser *hp, const char *tag) {
    if (hp->in_title && strcmp(tag, "title") == 0) {
        hp->in_title = 0;
        return;
    }

    if (hp->skip_depth > 0) {
        if (strcmp(tag, hp->skip_tag) == 0) {
            hp->skip_depth--;
        }
        return;
    }

    if (strcmp(tag, "h1") == 0 || strcmp(tag, "h2") == 0 || strcmp(tag, "h3") == 0 ||
        strcmp(tag, "h4") == 0 || strcmp(tag, "h5") == 0 || strcmp(tag, "h6") == 0) {
        hp->heading_level = 0;
        emit_style(hp, active_base_style(hp));
        emit_newlines(hp, 2);
    } else if (strcmp(tag, "p") == 0 || strcmp(tag, "div") == 0 ||
               strcmp(tag, "section") == 0 || strcmp(tag, "article") == 0 ||
               strcmp(tag, "tr") == 0) {
        emit_newlines(hp, strcmp(tag, "p") == 0 ? 2 : 1);
    } else if (strcmp(tag, "ul") == 0 || strcmp(tag, "ol") == 0) {
        if (hp->list_depth > 0) hp->list_depth--;
        emit_newlines(hp, 1);
    } else if (strcmp(tag, "blockquote") == 0) {
        if (hp->quote_depth > 0) hp->quote_depth--;
        emit_style(hp, active_base_style(hp));
        emit_newlines(hp, 2);
    } else if (strcmp(tag, "pre") == 0) {
        hp->in_pre = 0;
        emit_style(hp, active_base_style(hp));
        emit_newlines(hp, 2);
    } else if (strcmp(tag, "code") == 0 || strcmp(tag, "kbd") == 0 ||
               strcmp(tag, "tt") == 0 || strcmp(tag, "b") == 0 ||
               strcmp(tag, "strong") == 0 || strcmp(tag, "i") == 0 ||
               strcmp(tag, "em") == 0) {
        emit_style(hp, active_base_style(hp));
    } else if (strcmp(tag, "a") == 0) {
        if (hp->in_link) {
            tab_stream_end_link(hp->tab);
            hp->in_link = 0;
        }
    } else if (strcmp(tag, "form") == 0) {
        hp->in_form = 0;
    }
}

static void flush_entity_literal(HtmlParser *hp) {
    if (hp->ent_len > 0) {
        emit_text_bytes(hp, "&", 1);
        if (hp->ent_len > 1) {
            emit_text_bytes(hp, hp->ent_buf + 1, hp->ent_len - 1);
        }
        hp->ent_len = 0;
    }
}

static void finish_tag(HtmlParser *hp, int self_closing, int go_text) {
    hp->tag_buf[hp->tag_len] = '\0';
    str_lower(hp->tag_buf);

    /* Special-case: do NOT skip <head> blindly because <title> lives inside <head> */
    if (!hp->tag_closing) {
        if (strcmp(hp->tag_buf, "head") != 0) {
            handle_open_tag(hp, hp->tag_buf, self_closing);
        }
    } else {
        handle_close_tag(hp, hp->tag_buf);
    }
    hp->tag_len = 0;
    hp->tag_closing = 0;
    reset_tag_attrs(hp);

    if (go_text) {
        if (hp->skip_depth == 1 &&
            (strcmp(hp->skip_tag, "script") == 0 ||
             strcmp(hp->skip_tag, "style") == 0 ||
             strcmp(hp->skip_tag, "noscript") == 0)) {
            hp->state = ST_RAWTEXT;
            hp->comment_tail[0] = 0; /* 0 = scanning, 1 = saw '<', 2 = saw '</' */
        } else {
            hp->state = ST_TEXT;
        }
    }
}

void html_parse_begin(HtmlParser *hp, Tab *t, const char *base_url, int adblock_enabled, int is_utf8) {
    memset(hp, 0, sizeof(*hp));
    hp->tab = t;
    lstrcpynA(hp->base_url, base_url ? base_url : "", sizeof(hp->base_url));
    hp->adblock_enabled = adblock_enabled;
    hp->is_utf8 = is_utf8;
    hp->newlines = 2; /* prevent leading blank lines */
    reset_tag_attrs(hp);
}

void html_parse_feed(HtmlParser *hp, const char *chunk, uint32_t len) {
    if (!hp || !hp->tab || !chunk) return;
    hp->tab->raw_bytes_read += len;

    for (uint32_t i = 0; i < len; i++) {
        if (hp->tab->truncated) break;
        char c = chunk[i];
        int reprocess;
        do {
            reprocess = 0;
            switch (hp->state) {
        case ST_TEXT:
            if (c == '<') {
                flush_entity_literal(hp);
                hp->state = ST_TAG_START;
                hp->tag_len = 0;
                hp->tag_closing = 0;
                reset_tag_attrs(hp);
            } else if (c == '&') {
                flush_entity_literal(hp);
                hp->ent_len = 1; /* ent_buf[0] unused sentinel */
                hp->ent_buf[0] = '\0';
            } else if (hp->ent_len > 0) {
                if (c == ';') {
                    memmove(hp->ent_buf, hp->ent_buf + 1, (size_t)(hp->ent_len - 1));
                    hp->ent_len--;
                    flush_entity(hp);
                } else if (hp->ent_len < (int)sizeof(hp->ent_buf) - 1 &&
                           ((c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') ||
                            (c >= '0' && c <= '9') || c == '#')) {
                    hp->ent_buf[hp->ent_len++] = c;
                } else {
                    flush_entity_literal(hp);
                    emit_text_bytes(hp, &c, 1);
                }
            } else {
                if (!hp->is_utf8 && (uint8_t)c >= 0x80) {
                    char u8[4];
                    int ulen = 0;
                    encode_utf8((uint8_t)c, u8, &ulen);
                    emit_text_bytes(hp, u8, ulen);
                } else {
                    emit_text_bytes(hp, &c, 1);
                }
            }
            break;

        case ST_RAWTEXT:
            if (hp->comment_tail[0] == 0) {
                if (c == '<') hp->comment_tail[0] = 1;
            } else if (hp->comment_tail[0] == 1) {
                if (c == '/') {
                    hp->comment_tail[0] = 2;
                    hp->tag_len = 0;
                } else if (c != '<') {
                    hp->comment_tail[0] = 0;
                }
            } else {
                if ((c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z')) {
                    if (hp->tag_len < (int)sizeof(hp->tag_buf) - 1) {
                        hp->tag_buf[hp->tag_len++] = (c >= 'A' && c <= 'Z') ? (char)(c + 32) : c;
                    }
                } else if (c == '>' || c == ' ' || c == '\t' || c == '\r' || c == '\n') {
                    hp->tag_buf[hp->tag_len] = '\0';
                    if (strcmp(hp->tag_buf, hp->skip_tag) == 0) {
                        hp->skip_depth = 0;
                        hp->tag_len = 0;
                        hp->state = (c == '>') ? ST_TEXT : ST_DOCTYPE;
                        hp->comment_tail[0] = 1;
                    } else {
                        hp->comment_tail[0] = (c == '<') ? 1 : 0;
                        hp->tag_len = 0;
                    }
                } else {
                    hp->comment_tail[0] = (c == '<') ? 1 : 0;
                    hp->tag_len = 0;
                }
            }
            break;

        case ST_TAG_START:
            if (c == '/') {
                hp->tag_closing = 1;
                hp->state = ST_TAG_NAME;
            } else if (c == '!') {
                hp->comment_tail[0] = 0;
                hp->comment_tail[1] = 0;
                hp->state = ST_DOCTYPE;
            } else if (c == '?') {
                hp->state = ST_DOCTYPE;
                hp->comment_tail[0] = 1;
            } else if ((c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z')) {
                hp->tag_buf[hp->tag_len++] = c;
                hp->state = ST_TAG_NAME;
            } else {
                emit_text_bytes(hp, "<", 1);
                hp->state = ST_TEXT;
                reprocess = 1;
            }
            break;

        case ST_DOCTYPE:
            /* Detect <!-- comment start */
            if (hp->comment_tail[0] == 0 && c == '-') {
                hp->comment_tail[0] = '-';
            } else if (hp->comment_tail[0] == '-' && c == '-') {
                hp->comment_tail[0] = 0;
                hp->comment_tail[1] = 0;
                hp->state = ST_COMMENT;
            } else if (c == '>') {
                hp->state = ST_TEXT;
            } else {
                hp->comment_tail[0] = 1; /* not a comment */
            }
            break;

        case ST_COMMENT:
            if (c == '>' && hp->comment_tail[0] == '-' && hp->comment_tail[1] == '-') {
                hp->state = ST_TEXT;
            } else {
                hp->comment_tail[0] = hp->comment_tail[1];
                hp->comment_tail[1] = c;
            }
            break;

        case ST_TAG_NAME:
            if (c == '>') {
                finish_tag(hp, 0, 1);
            } else if (c == '/') {
                finish_tag(hp, 1, 0);
                hp->state = ST_DOCTYPE; /* skip until '>' */
                hp->comment_tail[0] = 1;
            } else if (c == ' ' || c == '\t' || c == '\r' || c == '\n') {
                hp->state = ST_TAG_WS;
            } else if (hp->tag_len < (int)sizeof(hp->tag_buf) - 1) {
                hp->tag_buf[hp->tag_len++] = c;
            }
            break;

        case ST_TAG_WS:
            if (c == '>') {
                finish_tag(hp, 0, 1);
            } else if (c == '/') {
                finish_tag(hp, 1, 0);
                hp->state = ST_DOCTYPE;
                hp->comment_tail[0] = 1;
            } else if (c != ' ' && c != '\t' && c != '\r' && c != '\n') {
                hp->attr_name_len = 0;
                hp->attr_val_len = 0;
                hp->attr_name[hp->attr_name_len++] = c;
                hp->state = ST_ATTR_NAME;
            }
            break;

        case ST_ATTR_NAME:
            if (c == '=') {
                hp->state = ST_ATTR_VAL_START;
            } else if (c == '>') {
                commit_attribute(hp);
                finish_tag(hp, 0, 1);
            } else if (c == '/') {
                commit_attribute(hp);
                finish_tag(hp, 1, 0);
                hp->state = ST_DOCTYPE;
                hp->comment_tail[0] = 1;
            } else if (c == ' ' || c == '\t' || c == '\r' || c == '\n') {
                hp->state = ST_ATTR_EQ;
            } else if (hp->attr_name_len < (int)sizeof(hp->attr_name) - 1) {
                hp->attr_name[hp->attr_name_len++] = c;
            }
            break;

        case ST_ATTR_EQ:
            if (c == '=') {
                hp->state = ST_ATTR_VAL_START;
            } else if (c == '>') {
                commit_attribute(hp);
                finish_tag(hp, 0, 1);
            } else if (c != ' ' && c != '\t' && c != '\r' && c != '\n') {
                commit_attribute(hp);
                hp->attr_name_len = 0;
                hp->attr_name[hp->attr_name_len++] = c;
                hp->state = ST_ATTR_NAME;
            }
            break;

        case ST_ATTR_VAL_START:
            if (c == '"' || c == '\'') {
                hp->attr_quote = c;
                hp->state = ST_ATTR_VAL;
            } else if (c == '>') {
                commit_attribute(hp);
                finish_tag(hp, 0, 1);
            } else if (c != ' ' && c != '\t' && c != '\r' && c != '\n') {
                hp->attr_quote = 0;
                hp->attr_val[hp->attr_val_len++] = c;
                hp->state = ST_ATTR_VAL;
            }
            break;

        case ST_ATTR_VAL:
            if ((hp->attr_quote && c == hp->attr_quote) ||
                (!hp->attr_quote && (c == ' ' || c == '\t' || c == '\r' || c == '\n' || c == '>'))) {
                commit_attribute(hp);
                if (!hp->attr_quote && c == '>') {
                    finish_tag(hp, 0, 1);
                } else {
                    hp->state = ST_TAG_WS;
                }
            } else if (hp->attr_val_len < (int)sizeof(hp->attr_val) - 1) {
                hp->attr_val[hp->attr_val_len++] = c;
            }
            break;
        }
        } while (reprocess && !hp->tab->truncated);
    }
}

void html_parse_end(HtmlParser *hp) {
    if (!hp || !hp->tab) return;
    flush_entity_literal(hp);
    if (hp->in_link) {
        tab_stream_end_link(hp->tab);
        hp->in_link = 0;
    }
    if (hp->tab->truncated) {
        /* Force append short notice if space or note in status */
        lstrcpynA(hp->tab->status, "Truncated at 0.5 MB tab RAM limit", sizeof(hp->tab->status));
    }
    if (!hp->tab->title[0]) {
        /* Derive fallback title from URL */
        const char *h = strstr(hp->base_url, "://");
        h = h ? h + 3 : hp->base_url;
        char tmp[64];
        size_t i = 0;
        while (h[i] && h[i] != '/' && i < sizeof(tmp) - 1) {
            tmp[i] = h[i];
            i++;
        }
        tmp[i] = '\0';
        lstrcpynA(hp->tab->title, tmp[0] ? tmp : "Page", sizeof(hp->tab->title));
    }
}

void html_render_home(Tab *t, uint64_t exe_size_bytes) {
    tab_reset_document(t);
    lstrcpynA(t->url, HOME_URL, sizeof(t->url));
    lstrcpynA(t->title, "4x Browser - Home", sizeof(t->title));

    char buf[2048];
    snprintf(buf, sizeof(buf),
        "<!DOCTYPE html><html><head><title>4x Browser</title></head><body>"
        "<h1>4x Browser</h1>"
        "<p>Ultra-minimalist, fast, private reader browser.</p>"
        "<hr>"
        "<h2>Engine Specs</h2>"
        "<ul>"
        "<li>Binary size on disk: <b>%.1f KB</b> (limit &lt; 210 KB)</li>"
        "<li>Max RAM per tab: <b>512 KB (0.50 MB)</b> hard arena cap</li>"
        "<li>AdBlock engine: <b>%u</b> blocked ad/tracker domains + heuristic &amp; cosmetic filter</li>"
        "<li>Zero JavaScript, zero tracking telemetry, UTF-8 native GDI renderer</li>"
        "</ul>"
        "<h2>Search the Web</h2>"
        "<form action=\"https://lite.duckduckgo.com/lite/\" method=\"get\">"
        "<input type=\"text\" name=\"q\" placeholder=\"Search DuckDuckGo Lite...\">"
        "</form>"
        "<h2>Quick Links</h2>"
        "<ul>"
        "<li><a href=\"https://en.wikipedia.org/wiki/Main_Page\">Wikipedia (English)</a></li>"
        "<li><a href=\"https://hu.wikipedia.org/wiki/Kezd%%C5%%91lap\">Wikipedia (Magyar)</a></li>"
        "<li><a href=\"https://news.ycombinator.com/\">Hacker News</a></li>"
        "<li><a href=\"https://lite.duckduckgo.com/lite/\">DuckDuckGo Lite</a></li>"
        "<li><a href=\"https://text.npr.org/\">NPR Text</a></li>"
        "<li><a href=\"https://lite.cnn.com/\">CNN Lite</a></li>"
        "<li><a href=\"https://frogfind.com/\">FrogFind Search</a></li>"
        "<li><a href=\"https://example.com/\">Example.com</a></li>"
        "</ul>"
        "<h2>AdBlock Live Test</h2>"
        "<ul>"
        "<li><a href=\"https://doubleclick.net/\">Test blocked ad domain (doubleclick.net)</a></li>"
        "<li><a href=\"https://pagead2.googlesyndication.com/pagead/js/adsbygoogle.js\">Test blocked tracker script</a></li>"
        "</ul>"
        "<h2>Shortcuts</h2>"
        "<p><code>Ctrl+L</code> Address Bar &nbsp;|&nbsp; <code>Ctrl+T</code> New Tab &nbsp;|&nbsp; "
        "<code>Ctrl+W</code> Close Tab &nbsp;|&nbsp; <code>Ctrl+Click / Middle-Click</code> Open in New Tab &nbsp;|&nbsp; "
        "<code>Alt+Left/Right</code> Back/Forward &nbsp;|&nbsp; <code>F5</code> Reload</p>"
        "</body></html>",
        (double)exe_size_bytes / 1024.0,
        (unsigned)adblock_rule_count()
    );
    buf[sizeof(buf) - 1] = '\0';

    HtmlParser hp;
    html_parse_begin(&hp, t, HOME_URL, 0, 1);
    html_parse_feed(&hp, buf, (uint32_t)strlen(buf));
    html_parse_end(&hp);
}

static void html_escape(const char *src, char *dst, size_t dst_sz) {
    if (!dst || dst_sz == 0) return;
    size_t j = 0;
    if (!src) { dst[0] = '\0'; return; }
    for (size_t i = 0; src[i] && j + 7 < dst_sz; i++) {
        char c = src[i];
        if (c == '&') { memcpy(dst + j, "&amp;", 5); j += 5; }
        else if (c == '<') { memcpy(dst + j, "&lt;", 4); j += 4; }
        else if (c == '>') { memcpy(dst + j, "&gt;", 4); j += 4; }
        else if (c == '"') { memcpy(dst + j, "&quot;", 6); j += 6; }
        else if (c == '\'') { memcpy(dst + j, "&#39;", 5); j += 5; }
        else if ((uint8_t)c >= 0x20 && (uint8_t)c != 0x7F) dst[j++] = c;
    }
    dst[j] = '\0';
}

void html_render_blocked(Tab *t, const char *url, const char *reason) {
    tab_reset_document(t);
    lstrcpynA(t->url, url, sizeof(t->url));
    lstrcpynA(t->title, "Blocked by 4x AdBlock", sizeof(t->title));
    t->blocked_count++;

    char esc_url[768], esc_reason[384];
    html_escape(url, esc_url, sizeof(esc_url));
    html_escape(reason ? reason : "Ad/Tracker Domain Match", esc_reason, sizeof(esc_reason));

    char buf[1536];
    snprintf(buf, sizeof(buf),
        "<!DOCTYPE html><html><head><title>Blocked by 4x AdBlock</title></head><body>"
        "<h1>Blocked by 4x AdBlock</h1>"
        "<p><b>4x Browser</b> prevented a connection to an advertising, tracking, or malicious resource.</p>"
        "<blockquote>URL: <code>%s</code><br>Rule: %s</blockquote>"
        "<p><a href=\"about:4x\">Return to 4x Home</a></p>"
        "</body></html>",
        esc_url, esc_reason
    );
    buf[sizeof(buf) - 1] = '\0';

    HtmlParser hp;
    html_parse_begin(&hp, t, url, 0, 1);
    html_parse_feed(&hp, buf, (uint32_t)strlen(buf));
    html_parse_end(&hp);
    t->blocked_count = 1;
}

void html_render_error(Tab *t, const char *url, const char *msg) {
    tab_reset_document(t);
    lstrcpynA(t->url, url, sizeof(t->url));
    lstrcpynA(t->title, "Connection Error", sizeof(t->title));

    char esc_url[768], esc_msg[384];
    html_escape(url, esc_url, sizeof(esc_url));
    html_escape(msg ? msg : "Network error", esc_msg, sizeof(esc_msg));

    char buf[1536];
    snprintf(buf, sizeof(buf),
        "<!DOCTYPE html><html><head><title>Error</title></head><body>"
        "<h1>Unable to Load Page</h1>"
        "<p>Could not fetch <code>%s</code></p>"
        "<blockquote>%s</blockquote>"
        "<p><a href=\"about:4x\">Return to 4x Home</a></p>"
        "</body></html>",
        esc_url, esc_msg
    );
    buf[sizeof(buf) - 1] = '\0';

    HtmlParser hp;
    html_parse_begin(&hp, t, url, 0, 1);
    html_parse_feed(&hp, buf, (uint32_t)strlen(buf));
    html_parse_end(&hp);
}
