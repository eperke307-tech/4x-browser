# 4x Browser v4 (X Browser)

The `v4-rust` branch is the Rust rewrite of the 4x Browser desktop shell. The app logic and Windows toolbar are Rust; the custom start page is embedded HTML/CSS. Website rendering still uses Microsoft's WebView2 Runtime.

## v4 features

- Minimal animated X start page with a search/address field and no site shortcuts.
- Native Windows navigation controls, written in Rust.
- HTTPS-only navigation, autofill and autoplay disabled, and website permissions denied.
- uBlock Origin Lite bundled in `extensions/ublock-origin-lite`.
- A separate temporary WebView profile per run, removed on normal exit.

## Build on Windows

Install Rust and the Microsoft Edge WebView2 Runtime, then run:

```powershell
cargo build --release
```

Keep `target/release/x-browser.exe`, `target/release/WebView2Loader.dll`, and `target/release/extensions` together to run the app. The WebView2 Runtime must be installed separately.

## Privacy and engine limits

The temporary profile is cleared on normal exit; a crash can leave temporary files behind. This does not provide complete anonymity. Web pages are rendered by the proprietary WebView2 engine, not an X Browser engine, and total browser memory use is not guaranteed below 2 MB. This branch is a Windows app; the previous cross-platform C version remains on `main`.

## License and credits

X Browser code is MIT licensed. uBlock Origin Lite has a separate GPL-3.0 license; third-party details are in `THIRD_PARTY_NOTICES.md`. Rust crates retain their upstream licenses. AI coding and design assistance is acknowledged in `CONTRIBUTORS.md`; it does not imply OpenAI endorsement or repository access.
