#include "browser.h"
#include "adblock_data.h"
#include <string.h>

static uint64_t fnv1a_64_lower(const char *s, size_t len) {
    uint64_t h = 0xCBF29CE484222325ULL;
    for (size_t i = 0; i < len; i++) {
        uint8_t c = (uint8_t)s[i];
        if (c >= 'A' && c <= 'Z') c += 32;
        h ^= c;
        h *= 0x100000001B3ULL;
    }
    return h;
}

static uint64_t mix64(uint64_t x) {
    x = (x ^ (x >> 30)) * 0xBF58476D1CE4E5B9ULL;
    x = (x ^ (x >> 27)) * 0x94D049BB133111EBULL;
    return x ^ (x >> 31);
}

static int xor8_contains(const char *domain, size_t len) {
    uint64_t k = mix64(fnv1a_64_lower(domain, len));
    uint64_t h = mix64(k + ADBLOCK_SEED);
    uint32_t sl = ADBLOCK_SEG_LEN;
    uint32_t mask = sl - 1U;
    uint32_t seg = (uint32_t)(((h >> 32) * (uint64_t)ADBLOCK_SEG_LIMIT) >> 32);
    uint32_t h0 = seg * sl + (uint32_t)(h & mask);
    uint32_t h1 = (seg + 1U) * sl + (uint32_t)(mix64(h ^ 0x9E3779B97F4A7C15ULL) & mask);
    uint32_t h2 = (seg + 2U) * sl + (uint32_t)(mix64(h ^ 0xBF58476D1CE4E5B9ULL) & mask);
    uint8_t fp = (uint8_t)(mix64(h ^ 0x94D049BB133111EBULL) & 0xFFU);
    uint8_t v = (uint8_t)(g_adblock_xor8[h0] ^ g_adblock_xor8[h1] ^ g_adblock_xor8[h2]);
    return v == fp;
}

static int ci_eq(const char *a, const char *b) {
    while (*a && *b) {
        char ca = (*a >= 'A' && *a <= 'Z') ? (*a + 32) : *a;
        char cb = (*b >= 'A' && *b <= 'Z') ? (*b + 32) : *b;
        if (ca != cb) return 0;
        a++;
        b++;
    }
    return *a == *b;
}

static const char *ci_strstr(const char *hay, const char *needle) {
    size_t nlen = strlen(needle);
    if (!nlen) return hay;
    for (; *hay; hay++) {
        size_t i = 0;
        while (i < nlen && hay[i]) {
            char ca = (hay[i] >= 'A' && hay[i] <= 'Z') ? (hay[i] + 32) : hay[i];
            char cb = (needle[i] >= 'A' && needle[i] <= 'Z') ? (needle[i] + 32) : needle[i];
            if (ca != cb) break;
            i++;
        }
        if (i == nlen) return hay;
    }
    return NULL;
}

static int has_safe_suffix(const char *host) {
    static const char *const safe_roots[] = {
        "googlevideo.com", "ytimg.com", "ggpht.com",
        "gstatic.com", "googleapis.com", "googleusercontent.com",
        "wikipedia.org", "wikimedia.org", "githubusercontent.com",
        "redditstatic.com", "redd.it", "ttvnw.net", "scdn.co", "cloudflare.com"
    };
    size_t hlen = strlen(host);
    for (size_t i = 0; i < sizeof(safe_roots) / sizeof(safe_roots[0]); i++) {
        size_t slen = strlen(safe_roots[i]);
        if (hlen == slen && ci_eq(host, safe_roots[i])) return 1;
        if (hlen > slen && host[hlen - slen - 1] == '.' && ci_eq(host + hlen - slen, safe_roots[i])) {
            return 1;
        }
    }
    return 0;
}

static int is_explicit_safe_host(const char *host) {
    static const char *const safe[] = {
        "localhost", "127.0.0.1", "example.com", "example.org", "example.net",
        "youtube.com", "www.youtube.com", "m.youtube.com", "music.youtube.com", "youtu.be",
        "google.com", "www.google.com", "accounts.google.com", "mail.google.com",
        "github.com", "gist.github.com", "duckduckgo.com", "lite.duckduckgo.com", "html.duckduckgo.com",
        "reddit.com", "www.reddit.com", "old.reddit.com", "twitch.tv", "www.twitch.tv",
        "spotify.com", "open.spotify.com",
        "news.ycombinator.com", "bbc.com", "www.bbc.com", "text.npr.org", "npr.org",
        "lite.cnn.com", "cnn.com", "frogfind.com", "wiby.me", "68k.news",
        "telex.hu", "444.hu", "hvg.hu", "index.hu", "24.hu", "hwsw.hu", "prohardver.hu",
        "stackoverflow.com", "archive.org", "w3.org", "iana.org", "mozilla.org"
    };
    if (has_safe_suffix(host)) return 1;
    for (size_t i = 0; i < sizeof(safe) / sizeof(safe[0]); i++) {
        if (ci_eq(host, safe[i])) return 1;
    }
    return 0;
}

uint32_t adblock_rule_count(void) {
    return ADBLOCK_DOMAIN_COUNT;
}

int adblock_is_blocked_host(const char *host) {
    if (!host || !host[0]) return 0;

    char clean[256];
    size_t len = 0;
    while (host[len] && host[len] != ':' && host[len] != '/' && len < sizeof(clean) - 1) {
        char c = host[len];
        if (c >= 'A' && c <= 'Z') c += 32;
        clean[len++] = c;
    }
    clean[len] = '\0';
    while (len > 0 && clean[len - 1] == '.') {
        clean[--len] = '\0';
    }
    if (len < 4 || !strchr(clean, '.')) return 0;
    if (is_explicit_safe_host(clean)) return 0;

    /* Check full host and every parent domain label (e.g. a.b.c -> b.c) */
    const char *p = clean;
    while (p && strchr(p, '.')) {
        size_t plen = strlen(p);
        if (plen >= 4 && !is_explicit_safe_host(p) && xor8_contains(p, plen)) {
            return 1;
        }
        const char *dot = strchr(p, '.');
        if (!dot) break;
        p = dot + 1;
    }
    return 0;
}

int adblock_is_blocked_url(const char *url) {
    if (!url || !url[0]) return 0;

    const char *host_start = strstr(url, "://");
    if (host_start) {
        host_start += 3;
    } else {
        host_start = url;
    }

    /* Skip userinfo@ if present */
    const char *slash = strchr(host_start, '/');
    const char *at = strchr(host_start, '@');
    if (at && (!slash || at < slash)) {
        host_start = at + 1;
    }

    char host[256];
    size_t i = 0;
    while (host_start[i] && host_start[i] != '/' && host_start[i] != '?' &&
           host_start[i] != '#' && host_start[i] != ':' && i < sizeof(host) - 1) {
        host[i] = host_start[i];
        i++;
    }
    host[i] = '\0';

    if (adblock_is_blocked_host(host)) {
        return 1;
    }

    /* Check path & query heuristic patterns for ad/tracker endpoints */
    const char *path = strchr(host_start, '/');
    if (path) {
        static const char *const bad_paths[] = {
            "/pagead/", "/doubleclick", "/adserver", "/adservice",
            "/googleads", "/adsense", "/gtag/js", "/analytics.js",
            "/fbevents.js", "/clarity.js", "/prebid", "/ads.js", "/advert",
            "/ad-delivery", "/adunit", "/sponsored-content",
            "/telemetry", "/tracking-pixel", "/pixel.gif", "/beacon?", "/beacon.js",
            "/collect?", "/g/collect", "/j/collect", "/v1/track", "/v1/identify",
            "/fp.js", "/fingerprint", "/log_event", "/youtubei/v1/log_event",
            "/api/stats/ads", "/api/stats/atr", "/api/stats/qoe?ad", "/ptracking",
            "/youtubei/v1/player/ad_break", "/get_midroll_",
            "&oad=", "&ad_type=", "&adformat="
        };
        for (size_t k = 0; k < sizeof(bad_paths) / sizeof(bad_paths[0]); k++) {
            if (ci_strstr(path, bad_paths[k])) return 1;
        }
    }
    return 0;
}

static int is_tracking_param(const char *name, size_t len, int is_media_host) {
    static const char *const exact_params[] = {
        "fbclid", "gclid", "dclid", "gbraid", "wbraid",
        "msclkid", "yclid", "twclid", "ttclid", "igshid", "igsh",
        "mc_cid", "mc_eid", "_hsenc", "_hsmi", "oly_anon_id",
        "oly_enc_id", "vero_id", "vero_conv", "wickedid", "ref_src", "ref_url",
        "mkt_tok", "s_kwcid", "zanpid", "_ga", "_gl", "spm", "scm",
        "trk", "trkcampaign", "sc_cid", "hmb_campaign", "hmb_medium",
        "hmb_source", "fb_action_ids", "fb_action_types", "fb_ref",
        "fb_source", "rb_clickid", "_bta_tid", "_bta_c", "epik"
    };
    if (len >= 4 && (name[0] == 'u' || name[0] == 'U') &&
        (name[1] == 't' || name[1] == 'T') &&
        (name[2] == 'm' || name[2] == 'M') && name[3] == '_') {
        return 1;
    }
    char tmp[32];
    if (len >= sizeof(tmp)) return 0;
    for (size_t i = 0; i < len; i++) {
        char c = name[i];
        tmp[i] = (c >= 'A' && c <= 'Z') ? (char)(c + 32) : c;
    }
    tmp[len] = '\0';
    if (is_media_host && (strcmp(tmp, "si") == 0 || strcmp(tmp, "pp") == 0)) return 1;
    for (size_t i = 0; i < sizeof(exact_params) / sizeof(exact_params[0]); i++) {
        if (strcmp(tmp, exact_params[i]) == 0) return 1;
    }
    return 0;
}

int adblock_clean_url(char *url) {
    if (!url) return 0;
    char *q = strchr(url, '?');
    if (!q) return 0;

    int is_media_host = (ci_strstr(url, "youtube.com/") != NULL ||
                         ci_strstr(url, "youtu.be/") != NULL ||
                         ci_strstr(url, "open.spotify.com/") != NULL);

    char *hash = strchr(q, '#');
    char frag[256] = {0};
    if (hash) {
        lstrcpynA(frag, hash, sizeof(frag));
        *hash = '\0';
    }

    char out_q[512];
    size_t out_len = 0;
    int stripped = 0;

    const char *p = q + 1;
    while (*p) {
        const char *amp = strchr(p, '&');
        size_t plen = amp ? (size_t)(amp - p) : strlen(p);
        const char *eq = memchr(p, '=', plen);
        size_t nlen = eq ? (size_t)(eq - p) : plen;

        if (nlen > 0 && is_tracking_param(p, nlen, is_media_host)) {
            stripped++;
        } else if (plen > 0) {
            if (out_len + plen + 2 < sizeof(out_q)) {
                if (out_len > 0) out_q[out_len++] = '&';
                memcpy(out_q + out_len, p, plen);
                out_len += plen;
            }
        }

        if (!amp) break;
        p = amp + 1;
    }
    out_q[out_len] = '\0';

    if (stripped > 0) {
        size_t base_len = (size_t)(q - url);
        if (out_len > 0 && base_len + 1 + out_len < 511) {
            url[base_len] = '?';
            memcpy(url + base_len + 1, out_q, out_len + 1);
        } else {
            url[base_len] = '\0';
        }
        if (frag[0]) {
            size_t cur = strlen(url);
            if (cur + strlen(frag) < 511) {
                memcpy(url + cur, frag, strlen(frag) + 1);
            }
        }
    } else if (hash) {
        *hash = '#';
    }

    return stripped;
}

static int token_matches_ad(const char *tok, size_t len) {
    char buf[96];
    if (len == 0 || len >= sizeof(buf)) return 0;
    for (size_t i = 0; i < len; i++) {
        char c = tok[i];
        buf[i] = (c >= 'A' && c <= 'Z') ? (char)(c + 32) : c;
    }
    buf[len] = '\0';

    static const char *const exact[] = {
        "ad", "ads", "advert", "advertisement", "advertising",
        "sponsored", "sponsor", "adsbox", "adbox", "adunit",
        "adslot", "adbanner", "adwrap", "adcontainer", "adsbygoogle",
        "taboola", "outbrain", "mgid", "revcontent", "onetrust",
        "cookiebot", "didomi", "trustarc", "dfp-ad", "gpt-ad",
        "cc-window", "cc-banner", "qc-cmp2-container", "fc-consent-root"
    };
    for (size_t i = 0; i < sizeof(exact) / sizeof(exact[0]); i++) {
        if (strcmp(buf, exact[i]) == 0) return 1;
    }

    static const char *const prefixes[] = {
        "ad-", "ad_", "ads-", "ads_", "advert-", "advert_",
        "sponsor-", "sponsored-", "sponsored_", "taboola-", "taboola_",
        "outbrain-", "outbrain_", "gpt-ad", "dfp-", "google-ad",
        "google_ad", "onetrust-", "didomi-", "cookie-banner",
        "cookie-consent", "cookie-notice", "consent-banner", "gdpr-",
        "promo-banner", "popup-ad", "sp_message", "qc-cmp2", "telemetry-"
    };
    for (size_t i = 0; i < sizeof(prefixes) / sizeof(prefixes[0]); i++) {
        size_t plen = strlen(prefixes[i]);
        if (len >= plen && memcmp(buf, prefixes[i], plen) == 0) return 1;
    }

    static const char *const suffixes[] = {
        "-ad", "_ad", "-ads", "_ads", "-advert", "_advert",
        "-sponsor", "-sponsored", "-ad-slot", "-ad-unit", "-ad-banner",
        "-cookie-banner"
    };
    for (size_t i = 0; i < sizeof(suffixes) / sizeof(suffixes[0]); i++) {
        size_t slen = strlen(suffixes[i]);
        if (len > slen && memcmp(buf + len - slen, suffixes[i], slen) == 0) return 1;
    }

    return 0;
}

int adblock_is_cosmetic_ad(const char *attr_val) {
    if (!attr_val || !attr_val[0]) return 0;
    const char *p = attr_val;
    while (*p) {
        while (*p == ' ' || *p == '\t' || *p == '\r' || *p == '\n' || *p == ',') p++;
        if (!*p) break;
        const char *start = p;
        while (*p && *p != ' ' && *p != '\t' && *p != '\r' && *p != '\n' && *p != ',') p++;
        if (token_matches_ad(start, (size_t)(p - start))) {
            return 1;
        }
    }
    return 0;
}
