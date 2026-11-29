#include "browser.h"
#include <string.h>

static void *arena_alloc(size_t sz) {
    return HeapAlloc(GetProcessHeap(), 0, sz ? sz : 1);
}

static void *arena_realloc(void *ptr, size_t sz) {
    if (!ptr) return arena_alloc(sz);
    return HeapReAlloc(GetProcessHeap(), 0, ptr, sz ? sz : 1);
}

static void arena_free(void *ptr) {
    if (ptr) HeapFree(GetProcessHeap(), 0, ptr);
}

Tab *tab_create(void) {
    Tab *t = (Tab *)HeapAlloc(GetProcessHeap(), HEAP_ZERO_MEMORY, sizeof(Tab));
    if (!t) return NULL;
    t->hist_pos = -1;
    lstrcpynA(t->title, "New Tab", sizeof(t->title));
    return t;
}

void tab_reset_document(Tab *t) {
    if (!t) return;
    arena_free(t->stream);
    arena_free(t->lines);
    t->stream = NULL;
    t->stream_len = 0;
    t->stream_cap = 0;
    t->lines = NULL;
    t->line_count = 0;
    t->line_cap = 0;
    t->content_height = 0;
    t->scroll_y = 0;
    t->input_count = 0;
    t->blocked_count = 0;
    t->raw_bytes_read = 0;
    t->truncated = 0;
    t->laid_out_width = -1;
    t->status[0] = '\0';
}

void tab_destroy(Tab *t) {
    if (!t) return;
    tab_reset_document(t);
    HeapFree(GetProcessHeap(), 0, t);
}

uint32_t tab_mem_allocated(const Tab *t) {
    if (!t) return 0;
    return (uint32_t)sizeof(Tab) + t->stream_cap + t->line_cap;
}

uint32_t tab_mem_used(const Tab *t) {
    if (!t) return 0;
    return (uint32_t)sizeof(Tab) + t->stream_len + (t->line_count * (uint32_t)sizeof(PageLine));
}

int tab_stream_append(Tab *t, const void *data, uint32_t len) {
    if (!t || !len) return 1;

    uint32_t overhead = (uint32_t)sizeof(Tab) + t->line_cap;
    if (overhead >= TAB_MAX_MEM_BYTES) {
        t->truncated = 1;
        return 0;
    }

    uint32_t max_allowed = TAB_MAX_MEM_BYTES - overhead;
    if (max_allowed > TAB_STREAM_HARD_CAP) {
        max_allowed = TAB_STREAM_HARD_CAP;
    }

    if (len > max_allowed || t->stream_len > max_allowed - len) {
        t->truncated = 1;
        return 0;
    }

    uint32_t needed = t->stream_len + len;
    if (needed > t->stream_cap) {
        uint32_t new_cap = t->stream_cap ? t->stream_cap : 4096U;
        while (new_cap < needed && new_cap < max_allowed) {
            uint32_t next = new_cap * 2U;
            if (next <= new_cap || next > max_allowed) {
                new_cap = max_allowed;
                break;
            }
            new_cap = next;
        }
        if (new_cap < needed) {
            new_cap = needed;
        }
        if (new_cap > max_allowed) {
            t->truncated = 1;
            return 0;
        }
        uint8_t *p = (uint8_t *)arena_realloc(t->stream, new_cap);
        if (!p) return 0;
        t->stream = p;
        t->stream_cap = new_cap;
    }

    memcpy(t->stream + t->stream_len, data, len);
    t->stream_len += len;
    return 1;
}

int tab_stream_putc(Tab *t, uint8_t ch) {
    return tab_stream_append(t, &ch, 1);
}

int tab_stream_set_style(Tab *t, TextStyle sty) {
    uint8_t buf[2] = { OP_STYLE, (uint8_t)sty };
    return tab_stream_append(t, buf, 2);
}

int tab_stream_begin_link(Tab *t, const char *url) {
    if (!url || !url[0]) return 0;
    size_t ulen = strlen(url);
    if (ulen > 500) ulen = 500;

    uint32_t needed = 3U + (uint32_t)ulen;
    uint32_t overhead = (uint32_t)sizeof(Tab) + t->line_cap;
    uint32_t max_allowed = (overhead < TAB_MAX_MEM_BYTES) ? (TAB_MAX_MEM_BYTES - overhead) : 0;
    if (max_allowed > TAB_STREAM_HARD_CAP) max_allowed = TAB_STREAM_HARD_CAP;
    if (needed + 16U > max_allowed || t->stream_len > max_allowed - needed - 16U) {
        t->truncated = 1;
        return 0;
    }

    uint8_t hdr[3] = {
        OP_LINK_START,
        (uint8_t)(ulen & 0xFF),
        (uint8_t)((ulen >> 8) & 0xFF)
    };
    if (!tab_stream_append(t, hdr, 3)) return 0;
    return tab_stream_append(t, url, (uint32_t)ulen);
}

int tab_stream_end_link(Tab *t) {
    return tab_stream_putc(t, OP_LINK_END);
}

int tab_stream_add_input(Tab *t, const TabInput *inp) {
    if (!t || !inp || t->input_count >= TAB_MAX_INPUTS) return 0;
    int idx = t->input_count;
    t->inputs[idx] = *inp;
    t->input_count++;
    uint8_t cmd[2] = { OP_INPUT, (uint8_t)idx };
    return tab_stream_append(t, cmd, 2);
}

PageLine *tab_push_line(Tab *t) {
    if (!t) return NULL;
    uint32_t overhead = (uint32_t)sizeof(Tab) + t->stream_cap;
    if (overhead >= TAB_MAX_MEM_BYTES) return NULL;

    uint32_t max_line_bytes = TAB_MAX_MEM_BYTES - overhead;
    if (t->line_count >= max_line_bytes / (uint32_t)sizeof(PageLine)) return NULL;
    uint32_t needed_bytes = (t->line_count + 1U) * (uint32_t)sizeof(PageLine);
    if (needed_bytes > max_line_bytes) return NULL;

    if (needed_bytes > t->line_cap) {
        uint32_t new_cap = t->line_cap ? t->line_cap * 2U : (64U * (uint32_t)sizeof(PageLine));
        if (new_cap > max_line_bytes) new_cap = max_line_bytes;
        /* round down to whole PageLine count */
        new_cap = (new_cap / (uint32_t)sizeof(PageLine)) * (uint32_t)sizeof(PageLine);
        if (new_cap < needed_bytes) return NULL;

        PageLine *p = (PageLine *)arena_realloc(t->lines, new_cap);
        if (!p) return NULL;
        t->lines = p;
        t->line_cap = new_cap;
    }

    PageLine *pl = &t->lines[t->line_count++];
    memset(pl, 0, sizeof(*pl));
    pl->active_link_off = 0xFFFFFFFFU;
    return pl;
}

void tab_history_push(Tab *t, const char *url) {
    if (!t || !url || !url[0]) return;
    if (t->hist_pos >= 0 && strcmp(t->history[t->hist_pos], url) == 0) {
        return;
    }
    if (t->hist_pos + 1 < t->hist_count) {
        t->hist_count = t->hist_pos + 1;
    }
    if (t->hist_count >= TAB_MAX_HISTORY) {
        memmove(t->history[0], t->history[1],
                (TAB_MAX_HISTORY - 1) * TAB_HIST_URL_LEN);
        memmove(&t->hist_scroll[0], &t->hist_scroll[1],
                (TAB_MAX_HISTORY - 1) * sizeof(int));
        t->hist_count = TAB_MAX_HISTORY - 1;
        t->hist_pos = t->hist_count - 1;
    }
    t->hist_pos = t->hist_count;
    t->hist_count++;
    lstrcpynA(t->history[t->hist_pos], url, TAB_HIST_URL_LEN);
    t->hist_scroll[t->hist_pos] = 0;
}
