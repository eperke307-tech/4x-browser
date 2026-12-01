#import <Cocoa/Cocoa.h>
#import <WebKit/WebKit.h>
#include "browser.h"
#include "home_html.h"
#include "shield_js.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>

XMutex g_tab_cs;
int g_adblock_enabled = 1;
int g_dark_mode = 1;
uint64_t g_exe_size_bytes = 0;

static uint32_t g_total_blocked = 0;

#define MAX_TABS 16

@class MacBrowserController;
static MacBrowserController *g_ctrl = nil;

@interface LiteTextView : NSView
@property (nonatomic, assign) Tab *tab;
@property (nonatomic, assign) CGFloat scrollY;
@end

@implementation LiteTextView
- (BOOL)isFlipped { return YES; }

- (void)drawRect:(NSRect)dirtyRect {
    (void)dirtyRect;
    [[NSColor colorWithRed:0.067 green:0.082 blue:0.110 alpha:1.0] setFill];
    NSRectFill(self.bounds);
    if (!self.tab || !self.tab->stream) return;

    x_lock(&g_tab_cs);
    const uint8_t *s = self.tab->stream;
    uint32_t slen = self.tab->stream_len;

    CGFloat x = 24.0, y = 16.0 - self.scrollY;
    CGFloat maxW = self.bounds.size.width - 48.0;
    if (maxW < 200.0) maxW = 200.0;
    CGFloat lineH = 22.0;
    uint8_t curStyle = 0;
    int inLink = 0;

    NSFont *normFont = [NSFont systemFontOfSize:14.0];
    NSFont *headFont = [NSFont boldSystemFontOfSize:18.0];
    NSColor *normCol = [NSColor colorWithRed:0.89 green:0.91 blue:0.94 alpha:1.0];
    NSColor *headCol = [NSColor colorWithRed:0.22 green:0.74 blue:0.97 alpha:1.0];
    NSColor *linkCol = [NSColor colorWithRed:0.38 green:0.65 blue:0.98 alpha:1.0];

    char word[256];
    uint32_t wi = 0;

    for (uint32_t i = 0; i <= slen; i++) {
        uint8_t b = (i < slen) ? s[i] : '\n';
        int isCtrl = (i == slen || b == '\n' || b == ' ' || b == OP_STYLE ||
                      b == OP_LINK_START || b == OP_LINK_END || b == OP_INPUT);
        if (isCtrl && wi > 0) {
            word[wi] = '\0';
            NSString *str = [NSString stringWithUTF8String:word];
            if (str) {
                BOOL isHead = (curStyle == STY_H1 || curStyle == STY_H2 || curStyle == STY_H3);
                NSFont *f = isHead ? headFont : normFont;
                NSColor *c = isHead ? headCol : (inLink ? linkCol : normCol);
                NSDictionary *attrs = @{ NSFontAttributeName: f, NSForegroundColorAttributeName: c };
                NSSize sz = [str sizeWithAttributes:attrs];
                if (x > 24.0 && x + sz.width > 24.0 + maxW) {
                    x = 24.0;
                    y += lineH;
                }
                if (y > -30.0 && y < self.bounds.size.height + 30.0) {
                    [str drawAtPoint:NSMakePoint(x, y) withAttributes:attrs];
                }
                x += sz.width + 5.0;
            }
            wi = 0;
        }
        if (i == slen) break;

        if (b == OP_STYLE && i + 1 < slen) {
            curStyle = s[++i];
        } else if (b == OP_LINK_START && i + 2 < slen) {
            uint16_t ulen = (uint16_t)(s[i + 1] | (s[i + 2] << 8));
            inLink = 1;
            i += 2 + ulen;
        } else if (b == OP_LINK_END) {
            inLink = 0;
        } else if (b == OP_INPUT && i + 1 < slen) {
            i++;
        } else if (b == '\n') {
            x = 24.0;
            y += lineH;
        } else if (b != ' ' && wi < sizeof(word) - 1) {
            word[wi++] = (char)b;
        }
    }
    x_unlock(&g_tab_cs);
}

- (void)scrollWheel:(NSEvent *)event {
    self.scrollY -= event.scrollingDeltaY * 2.0;
    if (self.scrollY < 0) self.scrollY = 0;
    [self setNeedsDisplay:YES];
}
@end

@interface MacTab : NSObject
@property (nonatomic, assign) Tab *core;
@property (nonatomic, strong) WKWebView *wv;
@property (nonatomic, strong) LiteTextView *liteView;
@property (nonatomic, assign) int fullMode;
@end

@implementation MacTab
@end

@interface MacBrowserController : NSObject <NSApplicationDelegate, NSWindowDelegate, WKNavigationDelegate, WKUIDelegate>
@property (nonatomic, strong) NSWindow *window;
@property (nonatomic, strong) NSStackView *tabBar;
@property (nonatomic, strong) NSTextField *urlField;
@property (nonatomic, strong) NSButton *modeBtn;
@property (nonatomic, strong) NSButton *shieldBtn;
@property (nonatomic, strong) NSTextField *statusLabel;
@property (nonatomic, strong) NSView *contentHost;
@property (nonatomic, strong) NSMutableArray<MacTab *> *tabs;
@property (nonatomic, assign) NSInteger activeIdx;
@property (nonatomic, assign) NSInteger clipClearGen;
- (void)refreshUI;
@end

int app_tab_is_alive(const Tab *t, uint32_t gen) {
    if (!t || !g_ctrl) return 0;
    for (MacTab *mt in g_ctrl.tabs) {
        if (mt.core == t && t->load_gen == gen) return 1;
    }
    return 0;
}

void app_on_load_complete(XWnd wnd, uint32_t gen, Tab *t) {
    (void)wnd; (void)gen; (void)t;
    dispatch_async(dispatch_get_main_queue(), ^{
        [g_ctrl refreshUI];
    });
}

@implementation MacBrowserController

- (MacTab *)activeTab {
    if (self.activeIdx >= 0 && self.activeIdx < (NSInteger)self.tabs.count) {
        return self.tabs[(NSUInteger)self.activeIdx];
    }
    return nil;
}

- (WKWebView *)createEphemeralWebView {
    WKWebViewConfiguration *cfg = [[WKWebViewConfiguration alloc] init];
    cfg.websiteDataStore = [WKWebsiteDataStore nonPersistentDataStore];
    cfg.preferences.javaScriptCanOpenWindowsAutomatically = NO;

    if (g_adblock_enabled) {
        NSString *js = [NSString stringWithUTF8String:g_shield_js_body];
        if (js) {
            WKUserScript *us = [[WKUserScript alloc] initWithSource:js
                                                      injectionTime:WKUserScriptInjectionTimeAtDocumentStart
                                                   forMainFrameOnly:NO];
            [cfg.userContentController addUserScript:us];
        }
    }

    WKWebView *wv = [[WKWebView alloc] initWithFrame:self.contentHost.bounds configuration:cfg];
    wv.autoresizingMask = NSViewWidthSizable | NSViewHeightSizable;
    wv.navigationDelegate = self;
    wv.UIDelegate = self;
    return wv;
}

- (void)loadHomeInTab:(MacTab *)mt {
    char html[6144];
    build_home_html_u8(html, sizeof(html), g_dark_mode,
                       adblock_rule_count(), g_adblock_enabled, "Cmd");
    x_strcpy(mt.core->url, "about:4x", sizeof(mt.core->url));
    x_strcpy(mt.core->title, "4x Start", sizeof(mt.core->title));
    [mt.wv setValue:@NO forKey:@"drawsBackground"];
    NSString *ns = [NSString stringWithUTF8String:html];
    [mt.wv loadHTMLString:(ns ? ns : @"") baseURL:[NSURL URLWithString:@"about:blank"]];
}

- (void)switchToTab:(NSInteger)idx {
    if (idx < 0 || idx >= (NSInteger)self.tabs.count) return;
    self.activeIdx = idx;
    MacTab *mt = [self activeTab];
    for (NSView *sub in [self.contentHost.subviews copy]) {
        [sub removeFromSuperview];
    }
    if (mt.fullMode) {
        mt.wv.frame = self.contentHost.bounds;
        [self.contentHost addSubview:mt.wv];
    } else {
        mt.liteView.frame = self.contentHost.bounds;
        [self.contentHost addSubview:mt.liteView];
        [mt.liteView setNeedsDisplay:YES];
    }
    [self refreshUI];
}

- (void)newTabWithURL:(NSString *)url {
    if ((int)self.tabs.count >= MAX_TABS) return;
    MacTab *mt = [[MacTab alloc] init];
    mt.core = tab_create();
    if (!mt.core) return;
    mt.fullMode = 1;
    mt.wv = [self createEphemeralWebView];
    mt.liteView = [[LiteTextView alloc] initWithFrame:self.contentHost.bounds];
    mt.liteView.autoresizingMask = NSViewWidthSizable | NSViewHeightSizable;
    mt.liteView.tab = mt.core;

    [self.tabs addObject:mt];
    [self switchToTab:(NSInteger)self.tabs.count - 1];
    [self navigateActive:(url ? url : @"about:4x")];
}

- (void)navigateActive:(NSString *)raw {
    MacTab *mt = [self activeTab];
    if (!mt || !raw) return;

    NSString *trimmed = [raw stringByTrimmingCharactersInSet:[NSCharacterSet whitespaceAndNewlineCharacterSet]];
    if (trimmed.length == 0 || [trimmed isEqualToString:@"about:4x"] || [trimmed isEqualToString:@"4x://home"]) {
        if (mt.fullMode) {
            [self loadHomeInTab:mt];
        } else {
            x_lock(&g_tab_cs);
            html_render_home(mt.core, g_exe_size_bytes);
            x_unlock(&g_tab_cs);
            [mt.liteView setNeedsDisplay:YES];
        }
        [self refreshUI];
        return;
    }

    char url[512];
    const char *s = trimmed.UTF8String;
    if (strstr(s, "://") != NULL) {
        x_strcpy(url, s, sizeof(url));
    } else if (strchr(s, '.') != NULL && strchr(s, ' ') == NULL) {
        snprintf(url, sizeof(url), "https://%s", s);
    } else {
        char q[384];
        size_t qi = 0;
        for (size_t i = 0; s[i] && qi + 4 < sizeof(q); i++) {
            q[qi++] = (s[i] == ' ') ? '+' : s[i];
        }
        q[qi] = '\0';
        snprintf(url, sizeof(url), "https://duckduckgo.com/?q=%s", q);
    }

    if (!url_is_safe_scheme(url) || url_is_local_host(url)) {
        x_lock(&g_tab_cs);
        html_render_blocked(mt.core, url, "Blocked unsafe scheme or local/private network access.");
        x_unlock(&g_tab_cs);
        if (!mt.fullMode) [mt.liteView setNeedsDisplay:YES];
        [self refreshUI];
        return;
    }

    if (g_adblock_enabled) adblock_clean_url(url);
    x_strcpy(mt.core->url, url, sizeof(mt.core->url));

    if (mt.fullMode) {
        [mt.wv setValue:@YES forKey:@"drawsBackground"];
        NSURL *u = [NSURL URLWithString:[NSString stringWithUTF8String:url]];
        if (u) [mt.wv loadRequest:[NSURLRequest requestWithURL:u]];
    } else {
        x_lock(&g_tab_cs);
        mt.core->load_gen++;
        uint32_t gen = mt.core->load_gen;
        mt.core->loading = 1;
        x_unlock(&g_tab_cs);

        LoadRequest req;
        memset(&req, 0, sizeof(req));
        req.hwnd = (__bridge void *)self.window;
        req.tab = mt.core;
        req.gen = gen;
        x_strcpy(req.url, url, sizeof(req.url));
        req.adblock_enabled = g_adblock_enabled;
        req.push_history = 1;
        net_start_load(&req);
    }
    [self refreshUI];
}

- (void)refreshUI {
    MacTab *mt = [self activeTab];
    if (mt) {
        if (self.window.firstResponder != self.urlField.currentEditor) {
            self.urlField.stringValue = [NSString stringWithUTF8String:mt.core->url] ?: @"";
        }
        self.modeBtn.title = mt.fullMode ? @"Mode: Web" : @"Mode: 0.5MB";
        char st[256];
        snprintf(st, sizeof(st), "4x Browser v%s | %s | Shield: %s (%u blocked) | Lite RAM: %u KB / 512 KB",
                 APP_VERSION_A,
                 mt.fullMode ? "WKWebView Ephemeral" : "0.5MB Lite Engine",
                 g_adblock_enabled ? "ON" : "OFF",
                 (unsigned)g_total_blocked,
                 (unsigned)(tab_mem_allocated(mt.core) / 1024U));
        self.statusLabel.stringValue = [NSString stringWithUTF8String:st] ?: @"";
        if (!mt.fullMode) [mt.liteView setNeedsDisplay:YES];
    }
    self.shieldBtn.title = g_adblock_enabled ? @"Shield: ON" : @"Shield: OFF";

    for (NSView *v in [self.tabBar.arrangedSubviews copy]) {
        [self.tabBar removeArrangedSubview:v];
        [v removeFromSuperview];
    }
    for (NSInteger i = 0; i < (NSInteger)self.tabs.count; i++) {
        MacTab *t = self.tabs[(NSUInteger)i];
        const char *ttl = t.core->title[0] ? t.core->title : "New Tab";
        char buf[32];
        snprintf(buf, sizeof(buf), "%.22s", ttl);
        NSButton *b = [NSButton buttonWithTitle:[NSString stringWithUTF8String:buf] ?: @"Tab"
                                         target:self
                                         action:@selector(onSelectTab:)];
        b.tag = i;
        if (i == self.activeIdx) b.bezelColor = [NSColor systemBlueColor];
        [self.tabBar addArrangedSubview:b];
    }
}

- (void)onSelectTab:(NSButton *)sender { [self switchToTab:sender.tag]; }
- (void)onBack:(id)sender { (void)sender; MacTab *mt = [self activeTab]; if (mt && mt.fullMode) [mt.wv goBack]; }
- (void)onFwd:(id)sender { (void)sender; MacTab *mt = [self activeTab]; if (mt && mt.fullMode) [mt.wv goForward]; }
- (void)onReload:(id)sender {
    (void)sender;
    MacTab *mt = [self activeTab];
    if (mt && mt.fullMode) [mt.wv reload];
    else if (mt) [self navigateActive:[NSString stringWithUTF8String:mt.core->url]];
}
- (void)onHome:(id)sender { (void)sender; [self navigateActive:@"about:4x"]; }
- (void)onNewTab:(id)sender { (void)sender; [self newTabWithURL:@"about:4x"]; }
- (void)onURLSubmit:(NSTextField *)sender { [self navigateActive:sender.stringValue]; }

- (void)onToggleMode:(id)sender {
    (void)sender;
    MacTab *mt = [self activeTab];
    if (!mt) return;
    mt.fullMode = !mt.fullMode;
    [self switchToTab:self.activeIdx];
    [self navigateActive:[NSString stringWithUTF8String:mt.core->url]];
}

- (void)onToggleShield:(id)sender {
    (void)sender;
    g_adblock_enabled = !g_adblock_enabled;
    [self refreshUI];
}

- (void)onWipe:(id)sender {
    (void)sender;
    vault_lock();
    for (MacTab *mt in self.tabs) {
        [mt.wv removeFromSuperview];
        [mt.liteView removeFromSuperview];
        tab_destroy(mt.core);
    }
    [self.tabs removeAllObjects];
    self.activeIdx = -1;
    g_total_blocked = 0;
    [self newTabWithURL:@"about:4x"];
}

- (void)onVault:(id)sender {
    (void)sender;
    if (!vault_exists() || !vault_is_unlocked()) {
        BOOL firstRun = !vault_exists();
        NSAlert *al = [[NSAlert alloc] init];
        al.messageText = firstRun ? @"4x Vault - Set Master Password" : @"4x Vault - Unlock";
        al.informativeText = firstRun
            ? @"Create a Master Password (min 8 chars, AES-256-GCM + PBKDF2-SHA256):"
            : @"Enter Master Password to unlock 4x Safe Vault:";
        [al addButtonWithTitle:firstRun ? @"Create Vault" : @"Unlock"];
        [al addButtonWithTitle:@"Cancel"];

        NSView *acc = [[NSView alloc] initWithFrame:NSMakeRect(0, 0, 280, firstRun ? 56 : 26)];
        NSSecureTextField *p1 = [[NSSecureTextField alloc] initWithFrame:NSMakeRect(0, firstRun ? 30 : 0, 280, 24)];
        [acc addSubview:p1];
        NSSecureTextField *p2 = nil;
        if (firstRun) {
            p2 = [[NSSecureTextField alloc] initWithFrame:NSMakeRect(0, 0, 280, 24)];
            [acc addSubview:p2];
        }
        al.accessoryView = acc;
        if ([al runModal] == NSAlertFirstButtonReturn) {
            const char *s1 = p1.stringValue.UTF8String;
            if (firstRun) {
                const char *s2 = p2.stringValue.UTF8String;
                if (s1 && s2 && strcmp(s1, s2) == 0 && strlen(s1) >= 8) vault_create(s1);
            } else if (s1) {
                vault_unlock(s1);
            }
        }
        if (!vault_is_unlocked()) return;
    }

    NSAlert *v = [[NSAlert alloc] init];
    v.messageText = @"4x Safe Password Vault (AES-256-GCM)";
    NSMutableString *listStr = [NSMutableString string];
    for (int i = 0; i < vault_count(); i++) {
        const VaultEntry *e = vault_get(i);
        if (e) [listStr appendFormat:@"[%d] %s (%s)\n", i + 1, e->site, e->user];
    }
    if (listStr.length == 0) [listStr appendString:@"(No saved entries yet)"];
    v.informativeText = listStr;
    [v addButtonWithTitle:@"Add Entry (Gen 20c)"];
    [v addButtonWithTitle:@"Copy First Password"];
    [v addButtonWithTitle:@"Lock & Close"];

    NSView *acc = [[NSView alloc] initWithFrame:NSMakeRect(0, 0, 300, 56)];
    NSTextField *siteF = [[NSTextField alloc] initWithFrame:NSMakeRect(0, 30, 145, 24)];
    siteF.placeholderString = @"site (github.com)";
    NSTextField *userF = [[NSTextField alloc] initWithFrame:NSMakeRect(155, 30, 145, 24)];
    userF.placeholderString = @"username";
    NSTextField *passF = [[NSTextField alloc] initWithFrame:NSMakeRect(0, 0, 300, 24)];
    passF.placeholderString = @"password (leave empty to auto-generate)";
    [acc addSubview:siteF];
    [acc addSubview:userF];
    [acc addSubview:passF];
    v.accessoryView = acc;

    NSModalResponse r = [v runModal];
    if (r == NSAlertFirstButtonReturn) {
        const char *site = siteF.stringValue.UTF8String;
        const char *user = userF.stringValue.UTF8String;
        const char *pass = passF.stringValue.UTF8String;
        char gen[32];
        if (!pass || !pass[0]) {
            vault_gen_password(gen, sizeof(gen));
            pass = gen;
        }
        if (site && site[0]) {
            vault_set_entry(-1, site, user ? user : "", pass);
            vault_save();
        }
    } else if (r == NSAlertSecondButtonReturn && vault_count() > 0) {
        const VaultEntry *e = vault_get(0);
        if (e) {
            NSPasteboard *pb = [NSPasteboard generalPasteboard];
            [pb clearContents];
            [pb setString:[NSString stringWithUTF8String:e->pass] ?: @"" forType:NSPasteboardTypeString];
            NSInteger genId = ++self.clipClearGen;
            dispatch_after(dispatch_time(DISPATCH_TIME_NOW, (int64_t)(20 * NSEC_PER_SEC)), dispatch_get_main_queue(), ^{
                if (self.clipClearGen == genId) {
                    [[NSPasteboard generalPasteboard] clearContents];
                }
            });
        }
    }
}

/* WKNavigationDelegate */
- (void)webView:(WKWebView *)webView decidePolicyForNavigationAction:(WKNavigationAction *)navigationAction decisionHandler:(void (^)(WKNavigationActionPolicy))decisionHandler {
    (void)webView;
    const char *uri = navigationAction.request.URL.absoluteString.UTF8String;
    if (!uri || strcmp(uri, "about:blank") == 0) {
        decisionHandler(WKNavigationActionPolicyAllow);
        return;
    }
    if (strncmp(uri, "about:4x", 8) == 0 || strncmp(uri, "4x://home", 9) == 0) {
        decisionHandler(WKNavigationActionPolicyCancel);
        MacTab *mt = [self activeTab];
        if (mt) [self loadHomeInTab:mt];
        return;
    }
    if (!url_is_safe_scheme(uri) || url_is_local_host(uri)) {
        decisionHandler(WKNavigationActionPolicyCancel);
        return;
    }
    if (g_adblock_enabled && adblock_is_blocked_url(uri)) {
        g_total_blocked++;
        decisionHandler(WKNavigationActionPolicyCancel);
        [self refreshUI];
        return;
    }
    decisionHandler(WKNavigationActionPolicyAllow);
}

- (void)webView:(WKWebView *)webView didFinishNavigation:(WKNavigation *)navigation {
    (void)navigation;
    for (MacTab *mt in self.tabs) {
        if (mt.wv == webView) {
            const char *u = webView.URL.absoluteString.UTF8String;
            const char *t = webView.title.UTF8String;
            if (u && strcmp(u, "about:blank") != 0) x_strcpy(mt.core->url, u, sizeof(mt.core->url));
            if (t && t[0]) x_strcpy(mt.core->title, t, sizeof(mt.core->title));
            mt.core->loading = 0;
            break;
        }
    }
    [self refreshUI];
}

- (WKWebView *)webView:(WKWebView *)webView createWebViewWithConfiguration:(WKWebViewConfiguration *)configuration forNavigationAction:(WKNavigationAction *)navigationAction windowFeatures:(WKWindowFeatures *)windowFeatures {
    (void)webView; (void)configuration; (void)windowFeatures;
    if (!navigationAction.targetFrame && navigationAction.request.URL) {
        [self newTabWithURL:navigationAction.request.URL.absoluteString];
    }
    return nil;
}

- (void)applicationDidFinishLaunching:(NSNotification *)notification {
    (void)notification;
    self.tabs = [NSMutableArray array];
    self.activeIdx = -1;

    NSRect frame = NSMakeRect(120, 120, 1180, 760);
    self.window = [[NSWindow alloc] initWithContentRect:frame
                                              styleMask:(NSWindowStyleMaskTitled | NSWindowStyleMaskClosable | NSWindowStyleMaskMiniaturizable | NSWindowStyleMaskResizable | NSWindowStyleMaskFullSizeContentView)
                                                backing:NSBackingStoreBuffered
                                                  defer:NO];
    self.window.title = @"4x Browser";
    self.window.titleVisibility = NSWindowTitleVisibilityHidden;
    self.window.titlebarAppearsTransparent = YES;
    self.window.opaque = NO;
    self.window.backgroundColor = [NSColor clearColor];
    self.window.delegate = self;

    NSVisualEffectView *glass = [[NSVisualEffectView alloc] initWithFrame:NSMakeRect(0, 0, frame.size.width, frame.size.height)];
    glass.autoresizingMask = NSViewWidthSizable | NSViewHeightSizable;
    glass.material = NSVisualEffectMaterialHUDWindow;
    glass.blendingMode = NSVisualEffectBlendingModeBehindWindow;
    glass.state = NSVisualEffectStateActive;
    self.window.contentView = glass;

    NSView *root = glass;
    self.tabBar = [[NSStackView alloc] initWithFrame:NSMakeRect(76, frame.size.height - 34, frame.size.width - 88, 26)];
    self.tabBar.orientation = NSUserInterfaceLayoutOrientationHorizontal;
    self.tabBar.spacing = 4.0;
    self.tabBar.autoresizingMask = NSViewWidthSizable | NSViewMinYMargin;
    [root addSubview:self.tabBar];

    CGFloat tbY = frame.size.height - 68;
    NSButton *bBack = [NSButton buttonWithTitle:@"<" target:self action:@selector(onBack:)];
    NSButton *bFwd  = [NSButton buttonWithTitle:@">" target:self action:@selector(onFwd:)];
    NSButton *bRel  = [NSButton buttonWithTitle:@"↻" target:self action:@selector(onReload:)];
    NSButton *bHome = [NSButton buttonWithTitle:@"4x" target:self action:@selector(onHome:)];
    NSButton *bNew  = [NSButton buttonWithTitle:@"+" target:self action:@selector(onNewTab:)];
    bBack.frame = NSMakeRect(12, tbY, 28, 26);
    bFwd.frame  = NSMakeRect(42, tbY, 28, 26);
    bRel.frame  = NSMakeRect(72, tbY, 28, 26);
    bHome.frame = NSMakeRect(102, tbY, 36, 26);
    bNew.frame  = NSMakeRect(140, tbY, 28, 26);

    self.urlField = [[NSTextField alloc] initWithFrame:NSMakeRect(174, tbY + 1, frame.size.width - 496, 24)];
    self.urlField.placeholderString = @"Search or enter address";
    self.urlField.bezelStyle = NSTextFieldRoundedBezel;
    self.urlField.target = self;
    self.urlField.action = @selector(onURLSubmit:);
    self.urlField.autoresizingMask = NSViewWidthSizable | NSViewMinYMargin;

    CGFloat rx = frame.size.width - 314;
    self.modeBtn   = [NSButton buttonWithTitle:@"Web" target:self action:@selector(onToggleMode:)];
    self.shieldBtn = [NSButton buttonWithTitle:@"Shield" target:self action:@selector(onToggleShield:)];
    NSButton *bVault = [NSButton buttonWithTitle:@"Vault" target:self action:@selector(onVault:)];
    NSButton *bWipe  = [NSButton buttonWithTitle:@"Wipe" target:self action:@selector(onWipe:)];
    self.modeBtn.frame   = NSMakeRect(rx, tbY, 72, 26);
    self.shieldBtn.frame = NSMakeRect(rx + 76, tbY, 76, 26);
    bVault.frame         = NSMakeRect(rx + 156, tbY, 68, 26);
    bWipe.frame          = NSMakeRect(rx + 228, tbY, 68, 26);
    self.modeBtn.autoresizingMask   = NSViewMinXMargin | NSViewMinYMargin;
    self.shieldBtn.autoresizingMask = NSViewMinXMargin | NSViewMinYMargin;
    bVault.autoresizingMask         = NSViewMinXMargin | NSViewMinYMargin;
    bWipe.autoresizingMask          = NSViewMinXMargin | NSViewMinYMargin;

    for (NSView *v in @[bBack, bFwd, bRel, bHome, bNew, self.urlField, self.modeBtn, self.shieldBtn, bVault, bWipe]) {
        if (v != self.urlField && v.autoresizingMask == 0) v.autoresizingMask = NSViewMinYMargin;
        if ([v isKindOfClass:[NSButton class]]) ((NSButton *)v).bezelStyle = NSBezelStyleRounded;
        [root addSubview:v];
    }

    self.contentHost = [[NSView alloc] initWithFrame:NSMakeRect(0, 26, frame.size.width, frame.size.height - 100)];
    self.contentHost.autoresizingMask = NSViewWidthSizable | NSViewHeightSizable;
    [root addSubview:self.contentHost];

    self.statusLabel = [NSTextField labelWithString:@""];
    self.statusLabel.frame = NSMakeRect(8, 4, frame.size.width - 16, 18);
    self.statusLabel.autoresizingMask = NSViewWidthSizable | NSViewMaxYMargin;
    [root addSubview:self.statusLabel];

    [self.window makeKeyAndOrderFront:nil];
    [NSApp activateIgnoringOtherApps:YES];
    [self newTabWithURL:@"about:4x"];
}

- (BOOL)applicationShouldTerminateAfterLastWindowClosed:(NSApplication *)sender {
    (void)sender;
    return YES;
}

- (void)applicationWillTerminate:(NSNotification *)notification {
    (void)notification;
    vault_lock();
    net_shutdown();
    x_lock_destroy(&g_tab_cs);
}

@end

int main(int argc, const char **argv) {
    struct stat st;
    if (argc > 0 && argv[0] && stat(argv[0], &st) == 0) {
        g_exe_size_bytes = (uint64_t)st.st_size;
    }
    x_lock_init(&g_tab_cs);
    net_init();

    @autoreleasepool {
        NSApplication *app = [NSApplication sharedApplication];
        [app setActivationPolicy:NSApplicationActivationPolicyRegular];
        g_ctrl = [[MacBrowserController alloc] init];
        app.delegate = g_ctrl;
        [app run];
    }
    return 0;
}
