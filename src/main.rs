#![cfg_attr(not(debug_assertions), windows_subsystem = "windows")]

mod native_ui;

use winit::{
    application::ApplicationHandler,
    dpi::{LogicalSize, PhysicalPosition, PhysicalSize},
    event::WindowEvent,
    event_loop::{ActiveEventLoop, EventLoop, EventLoopProxy},
    window::{Icon, Window, WindowId},
};
use wry::{http::{header::CONTENT_TYPE, Response}, Rect, WebContext, WebView, WebViewBuilder, WebViewBuilderExtWindows};

const BAR_HEIGHT: u32 = 60;
const START_PAGE: &str = "x://localhost/";

#[derive(Debug)]
enum Action {
    Navigate(String), Address(String), Back, Forward, Reload, Home, FocusAddress,
}

struct XBrowser {
    window: Option<Window>,
    page: Option<WebView>,
    native_ui: Option<native_ui::NativeUi>,
    contexts: Vec<WebContext>,
    session_dir: std::path::PathBuf,
    proxy: EventLoopProxy<Action>,
}

impl XBrowser {
    fn new(proxy: EventLoopProxy<Action>) -> Self {
        let session_dir = std::env::temp_dir().join(format!("x-browser-session-{}", std::process::id()));
        Self { window: None, page: None, native_ui: None, contexts: Vec::new(), session_dir, proxy }
    }

    fn make_views(&mut self, event_loop: &ActiveEventLoop) {
        if self.window.is_some() { return; }
        let icon = make_icon();
        let window = event_loop.create_window(
            Window::default_attributes()
                .with_title("X Browser")
                .with_inner_size(LogicalSize::new(1360.0, 900.0))
                .with_min_inner_size(LogicalSize::new(720.0, 480.0))
                .with_window_icon(Some(icon)),
        ).expect("Could not create X Browser window");
        let size = window.inner_size();
        let mut page_context = WebContext::new(Some(self.session_dir.join("page")));
        let native_ui = unsafe { native_ui::NativeUi::new(native_ui::parent_hwnd(&window), self.proxy.clone(), size.width) };
        let proxy_for_page = self.proxy.clone();
        let address_proxy = self.proxy.clone();
        let extensions_dir = std::env::current_exe().ok()
            .and_then(|path| path.parent().map(|p| p.join("extensions")));
        let mut content_builder = WebViewBuilder::new_with_web_context(&mut page_context)
            .with_custom_protocol("x".into(), |_id, _request| {
                Response::builder().header(CONTENT_TYPE, "text/html; charset=utf-8")
                    .body(home_page().into_bytes().into()).expect("valid home page response")
            })
            .with_https_scheme(true);
        if let Some(path) = extensions_dir.filter(|p| p.join("ublock-origin-lite").join("manifest.json").is_file()) {
            content_builder = content_builder.with_browser_extensions_enabled(true).with_extensions_path(path);
        }
        let content = content_builder
            .with_bounds(page_bounds(size))
            .with_url(START_PAGE)
            .with_general_autofill_enabled(false)
            .with_autoplay(false)
            .with_permission_handler(|_| wry::PermissionResponse::Deny)
            .with_navigation_handler(move |url| {
                if url.starts_with("https://") { true }
                else if url == "about:blank" { true }
                else { false }
            })
            .with_on_page_load_handler(move |_, url| {
                if url == "https://x.localhost/" || url.starts_with("https://x.localhost/") {
                    let _ = address_proxy.send_event(Action::Address(String::new()));
                } else if url != "about:blank" { let _ = address_proxy.send_event(Action::Address(url)); }
            })
            .with_new_window_req_handler({
                let proxy = proxy_for_page.clone();
                move |url, _| {
                    let _ = proxy.send_event(Action::Navigate(url));
                    wry::NewWindowResponse::Deny
                }
            })
            .with_initialization_script(
                "window.addEventListener('keydown',e=>{if((e.ctrlKey||e.metaKey)&&e.key.toLowerCase()==='l'){e.preventDefault();window.ipc.postMessage('focus_address')}});",
            )
            .with_ipc_handler({
                let proxy = proxy_for_page.clone();
                move |request| {
                    if request.body() == "focus_address" { let _ = proxy.send_event(Action::FocusAddress); }
                }
            })
            .build_as_child(&window)
            .expect("Could not initialize the WebView2 browser engine");

        self.window = Some(window);
        self.page = Some(content);
        self.native_ui = Some(native_ui);
        self.contexts = vec![page_context];
    }

    fn navigate(&self, value: &str) {
        let Some(page) = self.page.as_ref() else { return; };
        let value = value.trim();
        if value.is_empty() { return; }
        let url = if value.starts_with("https://") {
            value.to_string()
        } else if value.starts_with("http://") || value.contains("://") {
            let _ = page.evaluate_script("document.title='X Browser — blocked address'; document.body.innerHTML='<div style=\"font:16px sans-serif;padding:32px\"><h2>Secure connection required</h2><p>X Browser requires HTTPS.</p></div>';");
            return;
        } else if value.contains(char::is_whitespace) {
            format!("https://duckduckgo.com/?q={}", encode_query(value))
        } else {
            format!("https://{value}")
        };
        let _ = page.load_url(&url);
        self.sync_address(&url);
    }

    fn sync_address(&self, url: &str) {
        if let Some(native_ui) = &self.native_ui { native_ui.set_address(url); }
    }

    fn run_action(&self, action: Action) {
        let Some(page) = self.page.as_ref() else { return; };
        match action {
            Action::Navigate(url) => self.navigate(&url),
            Action::Address(url) => self.sync_address(&url),
            Action::Back => { let _ = page.go_back(); if let Ok(url) = page.url() { self.sync_address(&url); } },
            Action::Forward => { let _ = page.go_forward(); if let Ok(url) = page.url() { self.sync_address(&url); } },
            Action::Reload => { let _ = page.reload(); },
            Action::Home => { let _ = page.load_url("https://x.localhost/"); self.sync_address(""); },
            Action::FocusAddress => {
                if let Some(native_ui) = &self.native_ui { native_ui.focus_address(); }
            }
        }
    }
}

impl Drop for XBrowser {
    fn drop(&mut self) {
        self.page.take();
        self.native_ui.take();
        self.contexts.clear();
        let _ = std::fs::remove_dir_all(&self.session_dir);
    }
}

impl ApplicationHandler<Action> for XBrowser {
    fn resumed(&mut self, event_loop: &ActiveEventLoop) { self.make_views(event_loop); }

    fn user_event(&mut self, _event_loop: &ActiveEventLoop, event: Action) { self.run_action(event); }

    fn window_event(&mut self, event_loop: &ActiveEventLoop, _id: WindowId, event: WindowEvent) {
        match event {
            WindowEvent::CloseRequested => event_loop.exit(),
            WindowEvent::Resized(size) => {
                if let Some(page) = &self.page { let _ = page.set_bounds(page_bounds(size)); }
                if let Some(native_ui) = &self.native_ui { native_ui.resize(size); }
            }
            _ => {}
        }
    }
}

fn page_bounds(size: PhysicalSize<u32>) -> Rect {
    Rect { position: PhysicalPosition::new(0, BAR_HEIGHT as i32).into(),
        size: PhysicalSize::new(size.width, size.height.saturating_sub(BAR_HEIGHT)).into() }
}
fn encode_query(input: &str) -> String {
    let mut out = String::new();
    for byte in input.bytes() {
        if byte.is_ascii_alphanumeric() || b"-_.~".contains(&byte) { out.push(byte as char); }
        else { out.push_str(&format!("%{byte:02X}")); }
    }
    out
}

fn make_icon() -> Icon {
    let mut pixels = vec![0u8; 64 * 64 * 4];
    for y in 0..64i32 { for x in 0..64i32 {
        let dx = x - 32; let dy = y - 32;
        let radius = ((dx * dx + dy * dy) as f64).sqrt();
        let offset = ((y * 64 + x) * 4) as usize;
        if radius < 30.0 { pixels[offset..offset+4].copy_from_slice(&[20, 92, 176, 255]); }
        if radius < 30.0 && ((dx - dy).abs() < 4 || (dx + dy).abs() < 4) {
            let glow = (1.0 - (radius / 45.0)).clamp(0.0, 1.0);
            let blue = (220.0 + glow * 35.0) as u8;
            pixels[offset..offset+4].copy_from_slice(&[235, 250, blue, 255]);
        }
    }}
    Icon::from_rgba(pixels, 64, 64).expect("valid X icon")
}

fn logo_svg() -> &'static str {
    "<svg viewBox='0 0 64 64' aria-hidden='true'><defs><linearGradient id='xb' x1='8' y1='4' x2='56' y2='60' gradientUnits='userSpaceOnUse'><stop stop-color='#55e4ff'/><stop offset='.5' stop-color='#4b9dff'/><stop offset='1' stop-color='#8c6bff'/></linearGradient><filter id='glow' x='-40%' y='-40%' width='180%' height='180%'><feGaussianBlur stdDeviation='2.2'/></filter></defs><rect x='3' y='3' width='58' height='58' rx='19' fill='#101d34' stroke='#ffffff20'/><path d='M20 17 45 47M45 17 20 47' fill='none' stroke='url(#xb)' stroke-width='8' stroke-linecap='round' filter='url(#glow)' opacity='.7'/><path d='M20 17 45 47M45 17 20 47' fill='none' stroke='url(#xb)' stroke-width='5.5' stroke-linecap='round'/><circle cx='48' cy='15' r='3' fill='#b9f5ff'/></svg>"
}

fn home_page() -> String {
    format!(r##"<!doctype html><html lang="hu"><head><meta charset="utf-8"><meta name="viewport" content="width=device-width,initial-scale=1"><meta name="theme-color" content="#070d18"><title>X Browser</title><style>
*{{box-sizing:border-box}}:root{{color-scheme:dark}}body{{margin:0;min-height:100vh;overflow:hidden;background:radial-gradient(ellipse at 30% 34%,#102b4c 0,transparent 36%),radial-gradient(ellipse at 70% 62%,#211943 0,transparent 36%),#070d18;color:#eaf3ff;font:16px "Segoe UI",Arial,sans-serif;display:grid;place-items:center}}body:before{{content:"";position:fixed;inset:-28%;z-index:0;pointer-events:none;background:radial-gradient(ellipse at 28% 35%,#164277 0,transparent 34%),radial-gradient(ellipse at 72% 64%,#332063 0,transparent 33%),radial-gradient(ellipse at 50% 50%,#102540 0,transparent 60%);filter:blur(40px);animation:aurora 24s ease-in-out infinite alternate}}main{{position:relative;z-index:1;width:min(760px,92vw);padding:36px 16px 70px;text-align:center}}.logo{{width:104px;height:104px;margin:0 auto 25px;position:relative;display:grid;place-items:center;isolation:isolate;animation:mark-in 1.2s cubic-bezier(.16,.88,.25,1.22) both}}.logo:before{{content:"";position:absolute;inset:-26px;border-radius:50%;z-index:-2;background:conic-gradient(from 25deg,transparent 0 23%,#39d8ff55 31%,#7965ff55 43%,transparent 55% 100%);filter:blur(18px);opacity:.84;animation:halo 7s ease-in-out infinite}}.logo:after{{content:"";position:absolute;inset:-13px;border:1px solid #8ccfff21;border-top-color:#a9edffb0;border-right-color:#a489ff80;border-radius:50%;z-index:-1;animation:ring-enter .8s .25s cubic-bezier(.2,.8,.2,1) both,orbit 18s 1.05s linear infinite}}.logo svg{{position:relative;width:92px;height:92px;filter:drop-shadow(0 10px 26px #398bff44);animation:mark-glow 4.5s 1s ease-in-out infinite}}h1{{font-size:clamp(34px,5vw,48px);line-height:1.04;letter-spacing:-2px;margin:0 0 36px;animation:rise-in .8s .22s cubic-bezier(.2,.8,.2,1) both}}.subtitle{{margin:0 0 38px;color:#91a7c3;font-size:13px;letter-spacing:1.3px;text-transform:uppercase;animation:rise-in .8s .32s cubic-bezier(.2,.8,.2,1) both}}form{{display:flex;gap:9px;max-width:620px;margin:0 auto;padding:9px;background:#111c2dd9;border:1px solid #ffffff1b;border-radius:19px;box-shadow:0 18px 56px #0006,inset 0 1px #ffffff0a;backdrop-filter:blur(15px);transition:border-color .3s,box-shadow .3s,transform .3s;animation:search-in .9s .43s cubic-bezier(.2,.8,.2,1) both}}form:focus-within{{border-color:#64cfff99;box-shadow:0 0 0 5px #51bdff14,0 20px 60px #0007;transform:translateY(-2px)}}input{{flex:1;min-width:0;border:0;outline:0;padding:11px 14px;background:transparent;color:#f1f7ff;font:15px "Segoe UI",Arial,sans-serif}}input::placeholder{{color:#8197b3}}button{{width:46px;height:44px;border:0;border-radius:13px;background:linear-gradient(135deg,#39cfff,#527dff 58%,#8d69fa);color:white;font:600 21px "Segoe UI",Arial,sans-serif;cursor:pointer;box-shadow:0 5px 16px #367dff44;transition:transform .22s,filter .22s,box-shadow .22s}}button:hover{{transform:translateY(-2px) scale(1.035);filter:brightness(1.14);box-shadow:0 9px 24px #367dff70}}button:active{{transform:scale(.94)}}@keyframes aurora{{0%{{transform:translate3d(-1.5%,.5%,0) scale(.98)}}100%{{transform:translate3d(1.5%,-.5%,0) scale(1.04)}}}}@keyframes mark-in{{0%{{opacity:0;transform:translateY(25px) scale(.52) rotate(-32deg);filter:blur(8px)}}70%{{opacity:1;transform:translateY(-3px) scale(1.07) rotate(4deg);filter:blur(0)}}100%{{opacity:1;transform:translateY(0) scale(1) rotate(0);filter:blur(0)}}}}@keyframes halo{{0%,100%{{transform:rotate(0) scale(.95);opacity:.56}}50%{{transform:rotate(14deg) scale(1.08);opacity:.92}}}}@keyframes orbit{{to{{transform:rotate(360deg)}}}}@keyframes ring-enter{{from{{opacity:0;transform:scale(.65) rotate(-75deg)}}to{{opacity:1;transform:scale(1) rotate(0)}}}}@keyframes mark-glow{{0%,100%{{filter:drop-shadow(0 8px 22px #398bff30)}}50%{{filter:drop-shadow(0 10px 31px #4ccaff75)}}}}@keyframes rise-in{{from{{opacity:0;transform:translateY(16px);filter:blur(4px)}}to{{opacity:1;transform:translateY(0);filter:blur(0)}}}}@keyframes search-in{{0%{{opacity:0;transform:translateY(22px) scale(.98);filter:blur(5px)}}100%{{opacity:1;transform:translateY(0) scale(1);filter:blur(0)}}}}@media(max-width:540px){{main{{padding-top:20px}}.logo{{width:88px;height:88px;margin-bottom:20px}}.logo svg{{width:78px;height:78px}}.subtitle{{margin-bottom:28px}}}}@media(prefers-reduced-motion:reduce){{*,*:before,*:after{{animation-duration:.01ms!important;animation-delay:0ms!important;animation-iteration-count:1!important;transition-duration:.01ms!important}}}}
</style></head><body><main><div class="logo">{}</div><h1>X Browser</h1><form id="search"><input id="q" placeholder="Keresés vagy cím megadása" autocomplete="off" autofocus aria-label="Keresés vagy cím"><button type="submit" aria-label="Keresés">↗</button></form></main><script>document.getElementById('search').addEventListener('submit',e=>{{e.preventDefault();const q=document.getElementById('q').value.trim();if(!q)return;location.href=/^https:\/\//i.test(q)?q:'https://duckduckgo.com/?q='+encodeURIComponent(q)}});window.addEventListener('keydown',e=>{{if(e.key==='Escape')document.getElementById('q').blur()}})</script></body></html>"##, logo_svg())
}

fn main() {
    let event_loop = EventLoop::<Action>::with_user_event().build().expect("Could not start the app event loop");
    let proxy = event_loop.create_proxy();
    let mut app = XBrowser::new(proxy);
    event_loop.run_app(&mut app).expect("X Browser stopped unexpectedly");
}
