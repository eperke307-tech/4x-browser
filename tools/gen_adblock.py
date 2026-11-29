#!/usr/bin/env python3
"""
Generate a compact 12-bit XOR filter C header (src/adblock_data.h) for 4x Browser
from open-source ad & tracker blocklists (Peter Lowe + StevenBlack hosts).
"""

import os
import sys
import urllib.request
from collections import deque

BLOCKLIST_URLS = [
    ("pgl", "https://pgl.yoyo.org/adservers/serverlist.php?hostformat=nohtml&showintro=0&mimetype=plaintext"),
    ("stevenblack", "https://raw.githubusercontent.com/StevenBlack/hosts/master/hosts"),
]

# Critical ad/tracker domains guaranteed to be included even if offline
CORE_AD_DOMAINS = [
    "doubleclick.net", "googlesyndication.com", "googleadservices.com",
    "google-analytics.com", "googletagmanager.com", "googletagservices.com",
    "pagead2.googlesyndication.com", "adservice.google.com", "ads.google.com",
    "analytics.google.com", "connect.facebook.net", "pixel.facebook.com",
    "an.facebook.com", "ads.facebook.com", "adnxs.com", "ib.adnxs.com",
    "criteo.com", "criteo.net", "taboola.com", "cdn.taboola.com",
    "outbrain.com", "widgets.outbrain.com", "scorecardresearch.com",
    "sb.scorecardresearch.com", "quantserve.com", "pixel.quantserve.com",
    "amazon-adsystem.com", "aax.amazon-adsystem.com", "pubmatic.com",
    "ads.pubmatic.com", "rubiconproject.com", "fastlane.rubiconproject.com",
    "openx.net", "casalemedia.com", "adsrvr.org", "match.adsrvr.org",
    "advertising.com", "adroll.com", "media.net", "contextual.media.net",
    "mgid.com", "revcontent.com", "zemanta.com", "bidswitch.net",
    "smartadserver.com", "yieldmo.com", "sharethrough.com", "triplelift.com",
    "indexexchange.com", "33across.com", "teads.tv", "spotxchange.com",
    "moatads.com", "doubleverify.com", "adsafeprotected.com", "chartbeat.com",
    "newrelic.com", "bam.nr-data.net", "hotjar.com", "static.hotjar.com",
    "mixpanel.com", "api.mixpanel.com", "segment.io", "api.segment.io",
    "amplitude.com", "api.amplitude.com", "sentry.io", "bugsnag.com",
    "clarity.ms", "bat.bing.com", "ads.linkedin.com", "px.ads.linkedin.com",
    "ads-twitter.com", "analytics.twitter.com", "ads.tiktok.com",
    "analytics.tiktok.com", "ads.pinterest.com", "ct.pinterest.com",
    "ads.reddit.com", "events.redditmedia.com", "ads.yahoo.com",
    "gemini.yahoo.com", "adcolony.com", "applovin.com", "vungle.com",
    "unityads.unity3d.com", "chartboost.com", "inmobi.com", "ironsrc.com",
    "mopub.com", "flurry.com", "adjust.com", "appsflyer.com", "branch.io",
    "kochava.com", "singular.net", "onetrust.com", "cdn.cookielaw.org",
    "cookiebot.com", "consent.cookiebot.com", "didomi.io", "quantcast.mgr.consensu.org",
    "trustarc.com", "consensu.org", "popads.net", "popcash.net", "propellerads.com",
    "exoclick.com", "juicyads.com", "trafficjunky.com", "adsterra.com",
    "hilltopads.net", "clickadu.com", "mgid.com", "adblade.com", "buysellads.com",
    "carbonads.com", "srv.carbonads.net", "ethicalads.io", "media.ethicalads.io",
    "fingerprintjs.com", "fpjs.io", "fpcdn.io", "api.fpjs.io",
    "fullstory.com", "rs.fullstory.com", "logrocket.com", "cdn.logrocket.io",
    "mouseflow.com", "crazyegg.com", "luckyorange.com", "browser-intake-datadoghq.com",
    "sentry-cdn.com", "cdn.amplitude.com", "cdn.mxpnl.com", "cdn.segment.com",
    "vortex.data.microsoft.com", "watson.telemetry.microsoft.com",
    "settings-win.data.microsoft.com", "telemetry.mozilla.org",
    "ads.youtube.com", "ad.youtube.com", "s0.2mdn.net", "tr.snapchat.com",
    "sc-static.net", "snap.licdn.com", "fundingchoicesmessages.google.com",
    "omtrdc.net", "demdex.net", "dpm.demdex.net", "everesttech.net", "krxd.net",
    "bluekai.com", "crwdcntrl.net", "exelator.com", "rlcdn.com", "mathtag.com",
    "tapad.com", "app.link", "bnc.lt", "onelink.me", "sourcepoint.mgr.consensu.org",
    "sdk.privacy-center.org", "cdn.privacy-mgmt.com", "geolocation.onetrust.com",
]

SAFE_DOMAINS = {
    "localhost", "example.com", "example.org", "example.net", "iana.org",
    "google.com", "www.google.com", "duckduckgo.com", "lite.duckduckgo.com",
    "html.duckduckgo.com", "wikipedia.org", "en.wikipedia.org", "hu.wikipedia.org",
    "wikimedia.org", "upload.wikimedia.org", "github.com", "raw.githubusercontent.com",
    "gist.github.com", "gitlab.com", "bitbucket.org", "stackoverflow.com",
    "stackexchange.com", "superuser.com", "serverfault.com", "reddit.com",
    "old.reddit.com", "www.reddit.com", "news.ycombinator.com", "ycombinator.com",
    "lobste.rs", "slashdot.org", "youtube.com", "www.youtube.com", "youtu.be",
    "microsoft.com", "learn.microsoft.com", "apple.com", "developer.apple.com",
    "mozilla.org", "developer.mozilla.org", "w3.org", "ietf.org", "rfc-editor.org",
    "cloudflare.com", "python.org", "docs.python.org", "pypi.org", "rust-lang.org",
    "kernel.org", "gnu.org", "linux.org", "debian.org", "ubuntu.com", "archlinux.org",
    "bbc.com", "www.bbc.com", "bbc.co.uk", "npr.org", "text.npr.org",
    "cnn.com", "lite.cnn.com", "reuters.com", "apnews.com", "nytimes.com",
    "theguardian.com", "arstechnica.com", "theverge.com", "wired.com",
    "archive.org", "web.archive.org", "frogfind.com", "wiby.me", "68k.news",
    "telex.hu", "444.hu", "hvg.hu", "index.hu", "24.hu", "portfolio.hu",
    "hwsw.hu", "prohardver.hu", "amazon.com", "ebay.com", "paypal.com",
    "stripe.com", "openai.com", "chatgpt.com", "gemini.google.com", "claude.ai",
    "huggingface.co", "bing.com", "yahoo.com", "twitch.tv", "discord.com",
    "linkedin.com", "medium.com", "substack.com", "wordpress.org", "imdb.com",
}


def fnv1a_64(s: str) -> int:
    h = 0xCBF29CE484222325
    for b in s.encode("ascii"):
        h ^= b
        h = (h * 0x100000001B3) & 0xFFFFFFFFFFFFFFFF
    return h


def mix64(x: int) -> int:
    x &= 0xFFFFFFFFFFFFFFFF
    x = ((x ^ (x >> 30)) * 0xBF58476D1CE4E5B9) & 0xFFFFFFFFFFFFFFFF
    x = ((x ^ (x >> 27)) * 0x94D049BB133111EB) & 0xFFFFFFFFFFFFFFFF
    return (x ^ (x >> 31)) & 0xFFFFFFFFFFFFFFFF


def key_slots(k: int, seed: int, seg_len: int, seg_limit: int):
    h = mix64(k + seed)
    seg = (((h >> 32) * seg_limit) >> 32)
    h0 = seg * seg_len + (h & (seg_len - 1))
    h1 = (seg + 1) * seg_len + (mix64(h ^ 0x9E3779B97F4A7C15) & (seg_len - 1))
    h2 = (seg + 2) * seg_len + (mix64(h ^ 0xBF58476D1CE4E5B9) & (seg_len - 1))
    fp = mix64(h ^ 0x94D049BB133111EB) & 0xFF
    return h0, h1, h2, fp


def valid_domain(d: str) -> bool:
    if not d or len(d) < 4 or len(d) > 253 or "." not in d:
        return False
    if d in ("0.0.0.0", "127.0.0.1", "localhost", "localhost.localdomain", "local", "broadcasthost"):
        return False
    if d in SAFE_DOMAINS:
        return False
    for ch in d:
        if not (ch.isalnum() or ch in ".-_"):
            return False
    return True


def fetch_domains(cache_dir: str) -> list[str]:
    os.makedirs(cache_dir, exist_ok=True)
    domains = set(CORE_AD_DOMAINS)

    for name, url in BLOCKLIST_URLS:
        cache_path = os.path.join(cache_dir, f"{name}.txt")
        text = None
        try:
            req = urllib.request.Request(url, headers={"User-Agent": "4xBrowser-Builder/1.0"})
            with urllib.request.urlopen(req, timeout=15) as resp:
                text = resp.read().decode("utf-8", errors="ignore")
            with open(cache_path, "w", encoding="utf-8") as f:
                f.write(text)
            print(f"[gen_adblock] Fetched {name}: {len(text)} bytes")
        except Exception as e:
            print(f"[gen_adblock] Warning: fetch failed for {name} ({e})")
            if os.path.exists(cache_path):
                with open(cache_path, "r", encoding="utf-8", errors="ignore") as f:
                    text = f.read()

        if not text:
            continue

        for raw in text.splitlines():
            line = raw.split("#", 1)[0].strip().lower()
            if not line:
                continue
            parts = line.split()
            if len(parts) == 1:
                cand = parts[0]
            elif len(parts) >= 2 and parts[0] in ("0.0.0.0", "127.0.0.1", "::", "::1"):
                cand = parts[1]
            else:
                continue
            cand = cand.strip(".")
            if valid_domain(cand):
                domains.add(cand)

    return sorted(domains)


def build_xor8(domains: list[str]):
    # Deduplicate by 64-bit hash (collision probability for 80k items in 64-bit is ~1e-10)
    keys = list({mix64(fnv1a_64(d)) for d in domains})
    safe_keys = [mix64(fnv1a_64(d)) for d in SAFE_DOMAINS]
    n = len(keys)

    seg_len = 1024
    num_segs = (int(1.12 * n) + 3 * seg_len - 1) // seg_len
    if num_segs < 4:
        num_segs = 4
    seg_limit = num_segs - 2
    size = num_segs * seg_len

    print(f"[gen_adblock] Domains: {len(domains)}, unique hashes: {n}, seg_len: {seg_len}, seg_limit: {seg_limit}, total slots: {size} ({size} bytes)")

    seed = 0x4E5842524F575331
    tries = 0
    while True:
        tries += 1
        if tries > 24:
            num_segs += 1
            seg_limit = num_segs - 2
            size = num_segs * seg_len
            tries = 0
        t2count = [0] * size
        t2hash = [0] * size

        for k in keys:
            h0, h1, h2, _ = key_slots(k, seed, seg_len, seg_limit)
            t2count[h0] += 1
            t2hash[h0] ^= k
            t2count[h1] += 1
            t2hash[h1] ^= k
            t2count[h2] += 1
            t2hash[h2] ^= k

        q = deque(i for i in range(size) if t2count[i] == 1)
        stack = []
        while q:
            idx = q.popleft()
            if t2count[idx] != 1:
                continue
            k = t2hash[idx]
            stack.append((k, idx))
            h0, h1, h2, _ = key_slots(k, seed, seg_len, seg_limit)
            for s in (h0, h1, h2):
                t2count[s] -= 1
                t2hash[s] ^= k
                if t2count[s] == 1:
                    q.append(s)

        if len(stack) != n:
            seed += 1
            continue

        table = [0] * size
        for k, idx in reversed(stack):
            h0, h1, h2, fp = key_slots(k, seed, seg_len, seg_limit)
            table[idx] = fp ^ table[h0] ^ table[h1] ^ table[h2]

        # Verify 0 safe domain collisions
        safe_hit = False
        for sk in safe_keys:
            h0, h1, h2, fp = key_slots(sk, seed, seg_len, seg_limit)
            if (table[h0] ^ table[h1] ^ table[h2]) == fp:
                safe_hit = True
                break

        if safe_hit:
            seed += 1
            continue

        # Verify 100% recall on all keys
        for k in keys:
            h0, h1, h2, fp = key_slots(k, seed, seg_len, seg_limit)
            assert (table[h0] ^ table[h1] ^ table[h2]) == fp

        return seed, seg_len, seg_limit, len(domains), table


def pack_xor8(table: list[int]) -> bytes:
    return bytes(x & 0xFF for x in table)


def write_header(out_path: str, seed: int, seg_len: int, seg_limit: int, domain_count: int, packed: bytes):
    os.makedirs(os.path.dirname(out_path), exist_ok=True)
    with open(out_path, "w", encoding="utf-8") as f:
        f.write("/* Auto-generated by tools/gen_adblock.py - do not edit manually */\n")
        f.write("#ifndef ADBLOCK_DATA_H\n#define ADBLOCK_DATA_H\n\n")
        f.write("#include <stdint.h>\n\n")
        f.write(f"#define ADBLOCK_SEED 0x{seed:016X}ULL\n")
        f.write(f"#define ADBLOCK_SEG_LEN {seg_len}U\n")
        f.write(f"#define ADBLOCK_SEG_LIMIT {seg_limit}U\n")
        f.write(f"#define ADBLOCK_DOMAIN_COUNT {domain_count}U\n")
        f.write(f"#define ADBLOCK_PACKED_BYTES {len(packed)}U\n\n")
        f.write("static const uint8_t g_adblock_xor8[ADBLOCK_PACKED_BYTES] = {\n")
        for i in range(0, len(packed), 16):
            chunk = packed[i : i + 16]
            f.write("    " + ", ".join(f"0x{b:02X}" for b in chunk) + ",\n")
        f.write("};\n\n#endif /* ADBLOCK_DATA_H */\n")


def main():
    root = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
    cache_dir = os.path.join(root, "tools", "cache")
    out_path = os.path.join(root, "src", "adblock_data.h")
    domains = fetch_domains(cache_dir)
    seed, seg_len, seg_limit, count, table = build_xor8(domains)
    packed = pack_xor8(table)
    write_header(out_path, seed, seg_len, seg_limit, count, packed)
    print(f"[gen_adblock] Success! Seed=0x{seed:016X}, packed={len(packed)} bytes ({len(packed)/1024:.2f} KB), domains={count}")


if __name__ == "__main__":
    main()
