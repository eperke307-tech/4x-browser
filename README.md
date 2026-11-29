<p align="center">
  <img src="assets/4x_logo.png" alt="4x Browser Logo" width="110" />
</p>

<h1 align="center">4x Browser</h1>

<p align="center">
  Ultra-minimalist, hardened, untraceable hybrid Windows browser in pure C (~208 KB standalone binary).
</p>

<p align="center">
  <a href="https://github.com/eperke307-tech/4x-browser/releases/latest/download/4xBrowser.exe"><strong>Download 4xBrowser.exe (Windows x64)</strong></a>
</p>

---

## Features

- **Tiny Hardened Binary (`< 210 KB`):** Compiles into a single Win32 executable (`4xBrowser.exe`) with ASLR, High-Entropy VA, DEP/NX, Stack Protector (`-fstack-protector-strong`), heap corruption termination, and CWD DLL-hijack mitigation.
- **Untraceable Mode (Zero-Trace by Default):**
  - **Ephemeral InPrivate Sessions:** Full Web Mode launches in WebView2 `InPrivate` mode inside a per-PID temp folder deleted on exit, with Strict Tracking Prevention and disabled browser password autosave/autofill.
  - **Anti-Fingerprinting Shield:** Session-randomized Canvas & AudioContext noise, masked WebGL GPU strings, normalized `hardwareConcurrency` / `deviceMemory`, neutralized `navigator.sendBeacon` & `getBattery()`, WebRTC LAN IP candidate filtering, `DNT: 1` / `Sec-GPC: 1`, and cross-origin `Referer` stripping.
  - **1-Click Session Wipe (`Wipe` / `Ctrl+Shift+Del`):** Instantly nukes open tabs, RAM history, clipboard, and locks the Vault.
- **Encrypted Safe Password Vault (`Vault` / `Ctrl+Shift+V`):**
  - First-launch Master Password setup (`min 8 chars`), encrypted locally using **AES-256-GCM** + **PBKDF2-HMAC-SHA256** (`200,000` iterations, Windows CNG `bcrypt`).
  - Built-in CSPRNG 20-character strong password generator, brute-force cooldown, 5-minute auto-lock, `SecureZeroMemory` wiping, and 20-second clipboard auto-clear.
- **Hybrid Dual-Engine Architecture (1-click toggle):**
  - **Full Web Mode (WebView2):** Uses Windows's preinstalled Microsoft Edge WebView2 runtime so **YouTube**, modern JS web apps, video/audio, fullscreen playback, and full CSS work smoothly.
  - **0.5 MB Lite Mode:** Built-in native C streaming HTML/UTF-8 reader engine over TLS 1.2/1.3 (cookies & NTLM auth disabled, SSRF redirect protection, XSS escaping, scheme allowlist) with a **hard 512 KB (0.50 MB) per-tab memory arena cap** (`tab.c`).
- **81,736-Domain Ad, Tracker & Telemetry Blocker (`92.00 KB` Binary Fuse Filter):**
  - Blocks ad/tracker/telemetry/fingerprinting requests, strips tracking query parameters (`utm_*`, `fbclid`, `gclid`, `_ga`, YouTube/Spotify `si`, etc.), blocks `PING`/`CSP_REPORT` beacons, hides cookie banners, and injects a YouTube ad-skipper.
- **Minimalist Graphical UI:** Arch-inspired `4X` logo & `about:4x` start page, dark/light theme toggle, multi-tab strip, and keyboard shortcuts.

## Shortcuts

| Shortcut | Action |
|---|---|
| `Ctrl+L` / `Alt+D` | Focus address bar |
| `Ctrl+T` | New tab |
| `Ctrl+W` | Close current tab |
| `Ctrl+Tab` / `Ctrl+Shift+Tab` | Switch tabs |
| `Ctrl+Shift+V` | Open / Unlock Safe Password Vault |
| `Ctrl+Shift+Del` | Wipe Session (clear tabs, clipboard & lock Vault) |
| `F5` / `Ctrl+R` | Reload |
| `Alt+Left` / `Alt+Right` | Back / Forward |
| `Middle-click` / `Ctrl+Click` (Lite) | Open link in new tab |

## Building from Source (Windows)

Requires MinGW-w64 (`gcc` + `windres`), PowerShell, and Python 3 (only needed if regenerating `adblock_data.h` or the icon).

```powershell
.\build.ps1
```

To refresh the embedded ad-blocker domain filter before building:

```powershell
.\build.ps1 -UpdateAdblock
```

`build.ps1` automatically fetches `WebView2.h` from the official `Microsoft.Web.WebView2` NuGet package if `tools/wv2/WebView2.h` is not present.

## License

[MIT](LICENSE)
