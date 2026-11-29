<p align="center">
  <img src="assets/4x_logo.png" alt="4x Browser Logo" width="110" />
</p>

<h1 align="center">4x Browser</h1>

<p align="center">
  Ultra-minimalist, fast, open-source hybrid Windows browser in pure C (~190 KB standalone binary).
</p>

<p align="center">
  <a href="https://github.com/eperke307-tech/4x-browser/releases/latest/download/4xBrowser.exe"><strong>Download 4xBrowser.exe (Windows x64)</strong></a>
</p>

---

## Features

- **Tiny Standalone Binary (`< 210 KB`):** Compiles into a single Win32 executable (`4xBrowser.exe`) with no bundled browser runtime bloat.
- **Hybrid Dual-Engine Architecture (1-click toggle):**
  - **Full Web Mode (WebView2):** Uses Windows's preinstalled Microsoft Edge WebView2 runtime so **YouTube**, modern JS web apps, video/audio, fullscreen playback, and full CSS work smoothly.
  - **0.5 MB Lite Mode:** Built-in native C streaming HTML/UTF-8 reader engine with a **hard 512 KB (0.50 MB) per-tab memory arena cap** (`tab.c`) for ultra-low-RAM reading on articles, Wikipedia, and docs.
- **81,721-Domain Ad & Tracker Blocker:**
  - Compact `98.19 KB` 8-bit XOR filter generated from Peter Lowe's and StevenBlack's open-source blocklists (`tools/gen_adblock.py`).
  - Blocks ad/tracker requests in both WebView2 (`WebResourceRequested`) and Lite Mode (`WinHTTP`), strips tracking query parameters (`utm_*`, `fbclid`, `gclid`, etc.), and injects a YouTube ad-skipper + cosmetic filter.
- **Minimalist Graphical UI:** Arch-inspired `4X` logo & `about:4x` start page, dark/light theme toggle, multi-tab strip, and keyboard shortcuts.

## Shortcuts

| Shortcut | Action |
|---|---|
| `Ctrl+L` / `Alt+D` | Focus address bar |
| `Ctrl+T` | New tab |
| `Ctrl+W` | Close current tab |
| `Ctrl+Tab` / `Ctrl+Shift+Tab` | Switch tabs |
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
