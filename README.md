# 4x Browser

An ultra-lightweight, privacy-first, **Zero-Trace Hybrid Web Browser** written in native C / Objective-C for **Windows**, **Linux**, and **macOS** (~207 KB Windows executable).

## Key Features
- **Cross-Platform Native Engines:**
  - **Windows:** Native Win32 + Microsoft Edge WebView2 (`InPrivate` ephemeral profile + Strict Tracking Prevention)
  - **Linux:** Native GTK3 + WebKit2GTK (`webkit_web_context_new_ephemeral()`, no-3rd-party cookies, WebGL/DNS-prefetch/media-stream disabled)
  - **macOS:** Native Cocoa (`AppKit`) + `WKWebView` (`WKWebsiteDataStore.nonPersistentDataStore`)
- **0.5 MB Lite Mode:** Custom 512 KB per-tab arena HTML/text renderer (`Mode: 0.5MB`) using WinHTTP (Windows) or `libcurl` (Linux/macOS) with TLS 1.2+ and SSRF protection.
- **4x Shield (AdBlock & Anti-Fingerprinting):**
  - 81,736-domain Binary Fuse 8-bit filter (`src/adblock_data.h`, ~92 KB)
  - Tracking parameter stripper (`utm_*`, `fbclid`, `gclid`, `yclid`, etc.)
  - YouTube ad-skipper + Anti-Fingerprinting JS (`src/shield_js.h`: Canvas noise, AudioContext/WebGL/Hardware spoofing, `navigator.usb`/`bluetooth`/`serial`/`hid` neutralization)
- **AES-256-GCM + PBKDF2-SHA256 Safe Password Vault:**
  - First-run Master Password setup (min 8 chars, 200,000 PBKDF2-SHA256 iterations)
  - Windows CNG (`BCrypt`) on Windows; OpenSSL `libcrypto` (`EVP_aes_256_gcm`) on Linux/macOS
  - 20-second clipboard auto-clear and 1-click **Wipe** session shredder
- **Redesigned `about:4x` Start Page:** Glassmorphic DuckDuckGo search, live Shield/Vault status pills, and strict CSP (`default-src 'none';`).

## Download
Grab the latest pre-built binaries from [GitHub Releases](https://github.com/eperke307-tech/4x-browser/releases):
- **Windows:** `4xBrowser.exe`
- **Linux (x64):** `4xBrowser-linux-x64.tar.gz`
- **macOS:** `4xBrowser-macos.zip` (`4xBrowser.app`)

## Building from Source

### Windows (MinGW-w64)
```powershell
.\build.ps1
```

### Linux (Debian/Ubuntu)
```bash
sudo apt install libgtk-3-dev libwebkit2gtk-4.1-dev libcurl4-openssl-dev libssl-dev pkg-config
chmod +x build_linux.sh
./build_linux.sh
```

### macOS (Xcode CLT + Homebrew)
```bash
brew install openssl@3
chmod +x build_macos.sh
./build_macos.sh
```
