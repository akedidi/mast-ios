// Copyright 2026 MetalSharp
// SPDX-License-Identifier: AGPL-3.0-only
// UIKit services are process-owned, with a separate session for each guest.
#import "NativeServices.h"
#import <WebKit/WebKit.h>
#import <UniformTypeIdentifiers/UniformTypeIdentifiers.h>
#include "ios/services.h"
#include "ios/layers.h"
#include "host/panel.h"
#include "host/print.h"
#include "host/bridge.h"
#include <stdatomic.h>
#include <errno.h>
#include <unistd.h>

@class MastNativeSession, MastNativeWeb;
static __weak UIViewController *presenter;
static __weak UIView *content;
static double desktop_left, desktop_top, desktop_scale = 1;
static NSLock *sessions_lock;
static MastNativeSession *sessions[8];
static _Atomic uint64_t job_numbers;

@interface MastNativeWait : NSObject
@property (nonatomic, strong) dispatch_semaphore_t semaphore;
@property (nonatomic, strong) NSLock *lock;
@property (nonatomic) BOOL finished;
@property (nonatomic, strong) id result;
@property(atomic, copy) void (^dismiss)(void);
- (void)finish:(id)result;
@end
@implementation MastNativeWait
- (instancetype)init { if ((self = [super init])) { _semaphore = dispatch_semaphore_create(0); _lock = [NSLock new]; } return self; }
- (void)finish:(id)result {
    [_lock lock];
    BOOL first = !_finished;
    if (first) { _finished = YES; _result = result; }
    [_lock unlock];
    if (first) dispatch_semaphore_signal(_semaphore);
}
@end

@interface MastNativePDF : NSObject {
@public CGContextRef context;
}
@property (nonatomic, strong) NSString *path;
@property (nonatomic, strong) NSString *title;
@end
@implementation MastNativePDF
- (void)dealloc { if (context) { CGPDFContextClose(context); CGContextRelease(context); } if (_path) unlink(_path.fileSystemRepresentation); }
@end

@interface MastNativeSession : NSObject {
@public _Atomic int alive;
}
@property (nonatomic) int owner;
@property (nonatomic) BOOL offline;
@property (nonatomic, strong) NSLock *lock;
@property (nonatomic, strong) NSMutableSet<MastNativeWait *> *waiting;
@property (nonatomic, strong) NSMutableSet<NSURL *> *scopes;
@property (nonatomic, strong) NSMutableDictionary<NSNumber *, MastNativeWeb *> *webs;
@property (nonatomic, strong) NSMutableDictionary<NSNumber *, NSArray *> *voice;
@property (nonatomic, strong) NSMutableSet<NSNumber *> *windows;
@property (nonatomic, strong) NSMutableDictionary<NSNumber *, MastNativePDF *> *printing;
@end
@implementation MastNativeSession
- (instancetype)init {
    if ((self = [super init])) {
        atomic_store(&alive, 1); _lock = [NSLock new]; _waiting = [NSMutableSet new]; _scopes = [NSMutableSet new];
        _webs = [NSMutableDictionary new]; _voice = [NSMutableDictionary new]; _windows = [NSMutableSet new]; _printing = [NSMutableDictionary new];
    }
    return self;
}
@end

static UIViewController *front(void) {
    UIViewController *top = presenter;
    while (top.presentedViewController && !top.presentedViewController.isBeingDismissed) top = top.presentedViewController;
    return top.view.window ? top : nil;
}
static NSString *native_wide(PanelText t) {
    return t.text && t.count <= 65536 ? [[NSString alloc] initWithCharacters:(const unichar *)t.text length:(NSUInteger)t.count] : @"";
}
static NSString *utf8(uint64_t pointer, uint64_t length) {
    return pointer && length <= 16 * 1024 * 1024 ? [[NSString alloc] initWithBytes:(const void *)pointer length:(NSUInteger)length encoding:NSUTF8StringEncoding] : nil;
}
static id wait_for(MastNativeSession *s, void (^show)(MastNativeWait *)) {
    if (NSThread.isMainThread) { errno = EDEADLK; return nil; }
    MastNativeWait *w = [MastNativeWait new];
    [s.lock lock];
    if (!atomic_load(&s->alive)) { [s.lock unlock]; return nil; }
    [s.waiting addObject:w]; [s.lock unlock];
    dispatch_async(dispatch_get_main_queue(), ^{
        [w.lock lock]; BOOL finished = w.finished; [w.lock unlock];
        if (finished || !atomic_load(&s->alive) || !front() || UIApplication.sharedApplication.applicationState == UIApplicationStateBackground) { [w finish:nil]; return; }
        show(w);
    });
    dispatch_semaphore_wait(w.semaphore, DISPATCH_TIME_FOREVER);
    [s.lock lock]; [s.waiting removeObject:w]; [s.lock unlock];
    [w.lock lock]; id answer = w.result; w.dismiss = nil; [w.lock unlock];
    return answer;
}
static void cancel_waits(MastNativeSession *s) {
    [s.lock lock]; NSArray *waiting = s.waiting.allObjects; [s.lock unlock];
    for (MastNativeWait *w in waiting) {
        [w.lock lock]; void (^dismiss)(void) = w.dismiss; [w.lock unlock];
        [w finish:nil];
        dispatch_async(dispatch_get_main_queue(), ^{ if (dismiss) dismiss(); });
    }
}
// Wait only for UIKit transitions, never for a user decision. If UIKit fails
// to present a controller, release the guest instead of leaving it blocked.
static void present_native(MastNativeSession *s, MastNativeWait *w, UIViewController *view, int tries) {
    [w.lock lock]; BOOL finished = w.finished; [w.lock unlock];
    if (finished || !atomic_load(&s->alive)) { [w finish:nil]; return; }
    UIViewController *host = front();
    if (!host) { [w finish:nil]; return; }
    if (host.isBeingPresented || host.isBeingDismissed || host.transitionCoordinator) {
        if (!tries) { [w finish:nil]; return; }
        dispatch_after(dispatch_time(DISPATCH_TIME_NOW, 100 * NSEC_PER_MSEC), dispatch_get_main_queue(), ^{ present_native(s, w, view, tries - 1); });
        return;
    }
    w.dismiss = ^{ [view dismissViewControllerAnimated:NO completion:nil]; };
    [w.lock lock]; finished = w.finished; [w.lock unlock];
    if (finished || !atomic_load(&s->alive)) { [w finish:nil]; return; }
    [host presentViewController:view animated:YES completion:^{
        [w.lock lock]; BOOL cancelled = w.finished; [w.lock unlock];
        if (cancelled || !atomic_load(&s->alive)) [view dismissViewControllerAnimated:NO completion:nil];
    }];
    dispatch_after(dispatch_time(DISPATCH_TIME_NOW, 10 * NSEC_PER_SEC), dispatch_get_main_queue(), ^{
        if (!view.presentingViewController && !view.viewIfLoaded.window && !view.isBeingPresented) {
            [w finish:nil]; [view dismissViewControllerAnimated:NO completion:nil];
        }
    });
}
static int session_event(MastNativeSession *s, const MastEvent *event) {
    [sessions_lock lock];
    int accepted = sessions[s.owner] == s && atomic_load(&s->alive) ? mast_ios_native_event(s.owner, event) : 0;
    [sessions_lock unlock];
    return accepted;
}
static BOOL tell(MastNativeSession *s, uint64_t id, uint64_t what, uint64_t number, NSString *text) {
    if (!atomic_load(&s->alive)) return NO;
    NSData *bytes = [text dataUsingEncoding:NSUTF8StringEncoding];
    void *copy = bytes.length ? malloc(bytes.length) : NULL;
    if (bytes.length && !copy) return NO;
    if (copy) memcpy(copy, bytes.bytes, bytes.length);
    MastEvent event = {22, id, what, number, (uint64_t)copy, bytes.length};
    int accepted = session_event(s, &event);
    if (!accepted) free(copy);
    return accepted != 0;
}

@interface MastNativePicker : NSObject <UIDocumentPickerDelegate>
@property (nonatomic, strong) MastNativeWait *wait;
@property (nonatomic, strong) MastNativeSession *session;
@property (nonatomic, strong) UIDocumentPickerViewController *picker;
@property (nonatomic, strong) NSString *name;
@property (nonatomic) BOOL saving;
@end
@implementation MastNativePicker
- (void)documentPickerWasCancelled:(UIDocumentPickerViewController *)controller { [self.wait finish:nil]; }
- (void)documentPicker:(UIDocumentPickerViewController *)controller didPickDocumentsAtURLs:(NSArray<NSURL *> *)urls {
    if (!atomic_load(&self.session->alive)) { [self.wait finish:nil]; return; }
    for (NSURL *url in urls) if (url.isFileURL) {
        [self.session.lock lock];
        if (![self.session.scopes containsObject:url] && [url startAccessingSecurityScopedResource]) [self.session.scopes addObject:url];
        [self.session.lock unlock];
    }
    if (!self.saving) { [self.wait finish:urls]; return; }
    NSURL *folder = urls.firstObject;
    if (!folder) { [self.wait finish:nil]; return; }
    UIAlertController *name = [UIAlertController alertControllerWithTitle:NSLocalizedString(@"Save", nil) message:nil preferredStyle:UIAlertControllerStyleAlert];
    [name addTextFieldWithConfigurationHandler:^(UITextField *field) { field.text = self.name.length ? self.name : @"Document"; }];
    [name addAction:[UIAlertAction actionWithTitle:NSLocalizedString(@"Cancel", nil) style:UIAlertActionStyleCancel handler:^(UIAlertAction *a) { [self.wait finish:nil]; }]];
    __weak UIAlertController *weak_name = name;
    [name addAction:[UIAlertAction actionWithTitle:NSLocalizedString(@"Save", nil) style:UIAlertActionStyleDefault handler:^(UIAlertAction *a) {
        NSString *file = weak_name.textFields.firstObject.text;
        if (!atomic_load(&self.session->alive) || !file.length || [file containsString:@"/"] || [file isEqual:@"."] || [file isEqual:@".."]) { [self.wait finish:nil]; return; }
        [self.wait finish:@[[folder URLByAppendingPathComponent:file]]];
    }]];
    self.wait.dismiss = ^{ [name dismissViewControllerAnimated:NO completion:nil]; };
    dispatch_async(dispatch_get_main_queue(), ^{ present_native(self.session, self.wait, name, 30); });
}
@end
static uint64_t panel(MastNativeSession *s, Panel *p) {
    if (!p || !p->to || p->room < 2 || p->room > 16 * 1024 * 1024 || p->kind > 2 || p->control_count || p->type_count > 1024) { errno = ENOTSUP; return 0; }
    NSString *title = native_wide(p->title), *name = p->name ? [NSString stringWithUTF8String:(const char *)p->name] : nil;
    NSMutableArray<UTType *> *types = [NSMutableArray new];
    for (uint64_t i = 0; i < p->type_count; i++) {
        const PanelType *type = (const PanelType *)p->types + i;
        NSString *extensions = type->extensions ? [NSString stringWithUTF8String:(const char *)type->extensions] : @"";
        for (NSString *extension in [extensions componentsSeparatedByString:@";"]) {
            NSString *clean = [extension hasPrefix:@"*."] ? [extension substringFromIndex:2] : extension;
            UTType *u = [UTType typeWithFilenameExtension:clean]; if (u && ![types containsObject:u]) [types addObject:u];
        }
    }
    if (!types.count) [types addObject:UTTypeData];
    BOOL folder = p->kind != 0, saving = p->kind == 1, many = p->many && !folder;
    __block MastNativePicker *delegate;
    NSArray<NSURL *> *urls = wait_for(s, ^(MastNativeWait *w) {
        delegate = [MastNativePicker new]; delegate.wait = w; delegate.session = s; delegate.saving = saving; delegate.name = name;
        UIDocumentPickerViewController *picker = [[UIDocumentPickerViewController alloc] initForOpeningContentTypes:folder ? @[UTTypeFolder] : types asCopy:!folder];
        delegate.picker = picker; picker.delegate = delegate; picker.allowsMultipleSelection = many; picker.title = title;
        w.dismiss = ^{ [picker dismissViewControllerAnimated:NO completion:nil]; };
        present_native(s, w, picker, 30);
    });
    if (!urls.count || !atomic_load(&s->alive)) { p->answer = 0; return 0; }
    NSMutableData *paths = [NSMutableData new];
    for (NSURL *url in urls) {
        if (!url.isFileURL) { errno = ENOTSUP; p->answer = 0; return 0; }
        const char *path = url.fileSystemRepresentation; [paths appendBytes:path length:strlen(path) + 1];
    }
    [paths appendBytes:"" length:1];
    if (paths.length > p->room) { errno = ENOBUFS; p->answer = 0; return 0; }
    memcpy((void *)p->to, paths.bytes, paths.length); p->answer = 1;
    return 1;
}

enum { WEB_NEW = 1, WEB_LOAD, WEB_FILE, WEB_HTML, WEB_SCRIPT, WEB_PLACE, WEB_ANSWER, WEB_STOP, WEB_RELOAD, WEB_BACK, WEB_FORWARD, WEB_CLOSE };
@interface MastNativeWeb : NSObject <WKNavigationDelegate, WKUIDelegate>
@property (nonatomic, strong) MastNativeSession *session;
@property (nonatomic) uint64_t control;
@property (nonatomic, strong) WKWebView *view;
@property (nonatomic, strong) UIView *clip;
@property (nonatomic, strong) NSMutableDictionary *questions;
@property (nonatomic) uint64_t nextQuestion;
@property (nonatomic, strong) NSData *numbers;
@property (nonatomic, strong) NSURL *file;
@property (nonatomic, strong) NSString *guestName;
@property (nonatomic, strong) WKNavigation *written;
@property (nonatomic) BOOL closed;
@property (nonatomic) BOOL loading;
- (void)close;
- (void)layout;
@end
@implementation MastNativeWeb
- (NSString *)called:(NSURL *)url {
    if (!url) return @"about:blank";
    if (self.file && [url.path isEqual:self.file.path]) return url.fragment.length ? [self.guestName stringByAppendingFormat:@"#%@", url.fragment] : self.guestName;
    return url.absoluteString;
}
- (void)webView:(WKWebView *)view decidePolicyForNavigationAction:(WKNavigationAction *)action decisionHandler:(void (^)(WKNavigationActionPolicy))decision {
    if (self.closed || !atomic_load(&self.session->alive)) { decision(WKNavigationActionPolicyCancel); return; }
    NSURL *url = action.request.URL;
    NSString *scheme = url.scheme.lowercaseString;
    BOOL local = [@[@"file", @"about", @"data"] containsObject:scheme];
    if ((!local && self.session.offline) || ![@[@"file", @"about", @"data", @"http", @"https"] containsObject:scheme]) { decision(WKNavigationActionPolicyCancel); tell(self.session, self.control, 4, 0, [self called:url]); return; }
    if (!action.targetFrame) { tell(self.session, self.control, 8, 0, [self called:url]); decision(WKNavigationActionPolicyCancel); return; }
    if (!action.targetFrame.mainFrame || (!self.loading && action.navigationType == WKNavigationTypeOther && [scheme isEqual:@"about"])) { decision(WKNavigationActionPolicyAllow); return; }
    NSNumber *key = @(++self.nextQuestion); self.questions[key] = [decision copy];
    if (!tell(self.session, self.control, 1, key.unsignedLongLongValue, [self called:url])) { [self.questions removeObjectForKey:key]; decision(WKNavigationActionPolicyCancel); }
}
- (void)webView:(WKWebView *)view didStartProvisionalNavigation:(WKNavigation *)navigation { if (navigation != self.written) self.loading = YES; }
- (void)webView:(WKWebView *)view didCommitNavigation:(WKNavigation *)navigation { if (navigation != self.written) tell(self.session, self.control, 2, 0, [self called:view.URL]); }
- (void)webView:(WKWebView *)view didFinishNavigation:(WKNavigation *)navigation {
    self.loading = NO;
    if (navigation == self.written) return;
    tell(self.session, self.control, 7, (view.canGoBack ? 1 : 0) | (view.canGoForward ? 2 : 0), nil);
    tell(self.session, self.control, 3, 0, [self called:view.URL]);
}
- (void)failed:(NSError *)error {
    self.loading = NO;
    if (error.code != NSURLErrorCancelled) tell(self.session, self.control, 4, (uint64_t)error.code, [self called:error.userInfo[NSURLErrorFailingURLErrorKey]]);
}
- (void)webView:(WKWebView *)view didFailNavigation:(WKNavigation *)navigation withError:(NSError *)error { [self failed:error]; }
- (void)webView:(WKWebView *)view didFailProvisionalNavigation:(WKNavigation *)navigation withError:(NSError *)error { [self failed:error]; }
- (void)webViewWebContentProcessDidTerminate:(WKWebView *)view { tell(self.session, self.control, 4, 0, [self called:view.URL]); }
- (void)observeValueForKeyPath:(NSString *)key ofObject:(id)object change:(NSDictionary *)change context:(void *)context {
    if ([key isEqual:@"title"]) tell(self.session, self.control, 5, 0, self.view.title);
    else if ([key isEqual:@"estimatedProgress"]) tell(self.session, self.control, 6, (uint64_t)(self.view.estimatedProgress * 100), nil);
}
- (void)layout {
    if (!self.numbers || !content) { self.clip.hidden = YES; return; }
    const int64_t *n = self.numbers.bytes;
    MastLayerPlace place = {0}, cut = {0};
    BOOL visible = n[WINDOW_VISIBLE] && mast_ios_ui(self.session.owner, 1002, n[WINDOW_SLOT], (uint64_t)(n + WINDOW_X), (uint64_t)&place, 0);
    if (visible) visible = mast_ios_ui(self.session.owner, 1002, n[WINDOW_SLOT], (uint64_t)(n + WINDOW_CUT_X), (uint64_t)&cut, 0) != 0;
    self.clip.hidden = !visible;
    if (!visible) return;
    self.clip.frame = CGRectMake(desktop_left + cut.x * desktop_scale, desktop_top + cut.y * desktop_scale, cut.width * desktop_scale, cut.height * desktop_scale);
    self.view.frame = CGRectMake((place.x - cut.x) * desktop_scale, (place.y - cut.y) * desktop_scale, place.width * desktop_scale, place.height * desktop_scale);
}
- (void)close {
    if (self.closed) return; self.closed = YES;
    for (void (^decision)(WKNavigationActionPolicy) in self.questions.allValues) decision(WKNavigationActionPolicyCancel);
    [self.questions removeAllObjects]; [self.view stopLoading];
    [self.view removeObserver:self forKeyPath:@"title"]; [self.view removeObserver:self forKeyPath:@"estimatedProgress"];
    self.view.navigationDelegate = nil; self.view.UIDelegate = nil; [self.clip removeFromSuperview]; self.view = nil; self.clip = nil;
}
@end
static void web_load(MastNativeWeb *w, void (^load)(void)) {
    if (!w.session.offline) { load(); return; }
    NSString *rules = @"[{\"trigger\":{\"url-filter\":\".*\"},\"action\":{\"type\":\"block\"}},{\"trigger\":{\"url-filter\":\"^(file|about|data):\"},\"action\":{\"type\":\"ignore-previous-rules\"}}]";
    [WKContentRuleListStore.defaultStore compileContentRuleListForIdentifier:@"mast.ios.offline" encodedContentRuleList:rules completionHandler:^(WKContentRuleList *list, NSError *error) {
        if (w.closed || !atomic_load(&w.session->alive)) return;
        if (!list || error) { tell(w.session, w.control, 4, 0, @"about:blank"); return; }
        [w.view.configuration.userContentController addContentRuleList:list]; load();
    }];
}
static uint64_t web(MastNativeSession *s, const MastNativeCall *call) {
    uint64_t what = call->a, id = call->b, a = call->c, b = call->d;
    if (what < WEB_NEW || what > WEB_CLOSE || (s.offline && what == WEB_SCRIPT)) { errno = ENOTSUP; return 0; }
    NSString *first = what >= WEB_LOAD && what <= WEB_SCRIPT ? utf8(a, b) : nil;
    NSString *second = what >= WEB_LOAD && what <= WEB_SCRIPT ? utf8(call->e, call->f) : nil;
    NSData *numbers = what == WEB_PLACE && b ? [NSData dataWithBytes:(void *)b length:WINDOW_NUMBERS * sizeof(int64_t)] : nil;
    dispatch_async(dispatch_get_main_queue(), ^{
        if (!atomic_load(&s->alive)) return;
        if (what == WEB_NEW) {
            [s.webs[@(id)] close];
            MastNativeWeb *w = [MastNativeWeb new]; w.session = s; w.control = id; w.questions = [NSMutableDictionary new];
            WKWebViewConfiguration *config = [WKWebViewConfiguration new]; config.websiteDataStore = WKWebsiteDataStore.nonPersistentDataStore;
            config.preferences.javaScriptCanOpenWindowsAutomatically = NO; config.defaultWebpagePreferences.allowsContentJavaScript = !s.offline;
            w.view = [[WKWebView alloc] initWithFrame:CGRectZero configuration:config]; w.clip = [UIView new]; w.clip.clipsToBounds = YES;
            [w.clip addSubview:w.view]; [content addSubview:w.clip]; w.view.navigationDelegate = w; w.view.UIDelegate = w;
            [w.view addObserver:w forKeyPath:@"title" options:0 context:NULL]; [w.view addObserver:w forKeyPath:@"estimatedProgress" options:0 context:NULL];
            s.webs[@(id)] = w;
        }
        MastNativeWeb *w = s.webs[@(id)];
        if (!w) { if (what == WEB_LOAD || what == WEB_FILE) tell(s, id, 4, 0, first); return; }
        switch (what) {
        case WEB_LOAD: { w.loading = YES; NSURL *url = [NSURL URLWithString:first ?: @""]; if (url) web_load(w, ^{ [w.view loadRequest:[NSURLRequest requestWithURL:url]]; }); else tell(s, id, 4, 0, first); break; }
        case WEB_FILE: { w.loading = YES; NSURL *url = first ? [NSURL fileURLWithPath:first] : nil; w.file = url; w.guestName = second; if (url) web_load(w, ^{ [w.view loadFileURL:url allowingReadAccessToURL:url.URLByDeletingLastPathComponent]; }); else tell(s, id, 4, 0, second); break; }
        case WEB_HTML: { web_load(w, ^{ w.written = [w.view loadHTMLString:first ?: @"" baseURL:nil]; }); break; }
        case WEB_SCRIPT: [w.view evaluateJavaScript:first ?: @"" completionHandler:nil]; break;
        case WEB_PLACE: w.numbers = numbers; [w layout]; break;
        case WEB_ANSWER: { void (^decision)(WKNavigationActionPolicy) = w.questions[@(a)]; [w.questions removeObjectForKey:@(a)]; if (decision) decision(b ? WKNavigationActionPolicyAllow : WKNavigationActionPolicyCancel); break; }
        case WEB_STOP: [w.view stopLoading]; break;
        case WEB_RELOAD: [w.view reload]; break;
        case WEB_BACK: [w.view goBack]; break;
        case WEB_FORWARD: [w.view goForward]; break;
        case WEB_CLOSE: [w close]; [s.webs removeObjectForKey:@(id)]; break;
        default: break;
        }
    });
    return 1;
}

static void free_pixels(void *info, const void *data, size_t size) { free((void *)data); }
static uint64_t printing(MastNativeSession *s, const MastNativeCall *call) {
    uint64_t what = call->what, a = call->a, b = call->b, c = call->c, d = call->d;
    if (what == PRINT_COUNT) return 1; // A raster/PDF queue with native AirPrint selection at EndDoc.
    if (what == PRINT_ABOUT) {
        NSString *name = @"AirPrint / PDF";
        if (a || !b || !d || c < name.length + 2) return 0;
        [name getCharacters:(unichar *)b range:NSMakeRange(0, name.length)];
        ((uint16_t *)b)[name.length] = ((uint16_t *)b)[name.length + 1] = 0;
        uint64_t *out = (void *)d; out[0] = name.length; out[1] = 0; out[2] = 1; out[3] = 1; out[4] = 0; out[5] = 0;
        return 1;
    }
    if (what == PRINT_LETTER) return [[NSLocale.currentLocale objectForKey:NSLocaleMeasurementSystem] isEqual:@"U.S."];
    if (what == PRINT_BEGIN) {
        MastNativePDF *job = [MastNativePDF new]; job.title = native_wide((PanelText){a,b});
        job.path = [NSTemporaryDirectory() stringByAppendingPathComponent:[NSUUID.UUID.UUIDString stringByAppendingPathExtension:@"pdf"]];
        NSDictionary *metadata = @{(__bridge NSString *)kCGPDFContextTitle:job.title ?: @"", (__bridge NSString *)kCGPDFContextCreator:@"Mast iOS"};
        job->context = CGPDFContextCreateWithURL((__bridge CFURLRef)[NSURL fileURLWithPath:job.path], NULL, (__bridge CFDictionaryRef)metadata);
        if (!job->context) return 0;
        uint64_t token = atomic_fetch_add(&job_numbers, 1) + 1;
        [s.lock lock]; s.printing[@(token)] = job; [s.lock unlock]; return token;
    }
    if (what == PRINT_ASK) {
        PrintAsk *ask = (void *)a; if (!ask) return 0;
        NSNumber *accepted = wait_for(s, ^(MastNativeWait *w) {
            UIAlertController *alert = [UIAlertController alertControllerWithTitle:NSLocalizedString(@"Print", nil) message:NSLocalizedString(@"Choose a printer in the print preview after the document is prepared.", nil) preferredStyle:UIAlertControllerStyleAlert];
            [alert addAction:[UIAlertAction actionWithTitle:NSLocalizedString(@"Cancel", nil) style:UIAlertActionStyleCancel handler:^(UIAlertAction *action) { [w finish:@NO]; }]];
            [alert addAction:[UIAlertAction actionWithTitle:NSLocalizedString(@"Continue", nil) style:UIAlertActionStyleDefault handler:^(UIAlertAction *action) { [w finish:@YES]; }]];
            w.dismiss = ^{ [alert dismissViewControllerAnimated:NO completion:nil]; };
            present_native(s, w, alert, 30);
        });
        ask->answer = accepted.boolValue; if (ask->answer) ask->printer = 0;
        return ask->answer;
    }
    if (what == PRINT_CHOSEN) return 0;
    if (what != PRINT_PAGE && what != PRINT_END && what != PRINT_ABORT) { errno = ENOTSUP; return 0; }
    [s.lock lock]; MastNativePDF *job = s.printing[@(a)];
    if (!job) { [s.lock unlock]; return 0; }
    if (what == PRINT_ABORT) { [s.printing removeObjectForKey:@(a)]; [s.lock unlock]; return 1; }
    if (what == PRINT_PAGE) {
        PrintPage *page = (void *)b;
        if (!page || !job->context || !page->pixels || !page->width || !page->height || !page->dots || page->width > 32768 || page->height > 32768
            || page->stride < page->width * 4 || page->stride > SIZE_MAX / page->height || page->stride * page->height > 256 * 1024 * 1024
            || !page->paper_width || !page->paper_height || page->paper_width > 1000000 || page->paper_height > 1000000
            || page->dots > 9600 || page->x > page->paper_width || page->y > page->paper_height) { [s.lock unlock]; return 0; }
        size_t size = page->stride * page->height; void *copy = malloc(size);
        if (!copy) { [s.lock unlock]; return 0; }
        memcpy(copy, (void *)page->pixels, size);
        CGDataProviderRef data = CGDataProviderCreateWithData(NULL, copy, size, free_pixels);
        if (!data) { free(copy); [s.lock unlock]; return 0; }
        CGColorSpaceRef space = CGColorSpaceCreateWithName(kCGColorSpaceSRGB);
        if (!space) { CGDataProviderRelease(data); [s.lock unlock]; return 0; }
        CGImageRef image = CGImageCreate(page->width, page->height, 8, 32, page->stride, space, kCGImageAlphaNoneSkipFirst | kCGBitmapByteOrder32Little, data, NULL, NO, kCGRenderingIntentDefault);
        CGColorSpaceRelease(space); CGDataProviderRelease(data);
        if (!image) { [s.lock unlock]; return 0; }
        double scale = 72.0 / page->dots;
        CGRect paper = CGRectMake(0, 0, page->paper_width * scale, page->paper_height * scale);
        CGContextBeginPage(job->context, &paper);
        CGContextDrawImage(job->context, CGRectMake(page->x * scale, paper.size.height - (page->y + page->height) * scale, page->width * scale, page->height * scale), image);
        CGContextEndPage(job->context); CGImageRelease(image); [s.lock unlock]; return 1;
    }
    if (!job->context) { [s.lock unlock]; return 0; }
    CGPDFContextClose(job->context); CGContextRelease(job->context); job->context = NULL;
    [s.printing removeObjectForKey:@(a)]; [s.lock unlock];
    if (d) {
        NSString *destination = [NSString stringWithUTF8String:(const char *)d];
        NSData *pdf = [NSData dataWithContentsOfFile:job.path];
        return destination && pdf && [pdf writeToFile:destination options:NSDataWritingAtomic error:nil];
    }
    if (b || !UIPrintInteractionController.isPrintingAvailable) { errno = ENOTSUP; return 0; }
    NSData *pdf = [NSData dataWithContentsOfFile:job.path];
    if (!pdf || ![UIPrintInteractionController canPrintData:pdf]) return 0;
    PrintOptions options = c ? *(const PrintOptions *)c : (PrintOptions){0};
    // UIKit owns copies and range selection in its real print sheet. Do not
    // silently discard a Windows request that cannot be configured there.
    if (options.copies > 1) { errno = ENOTSUP; return 0; }
    NSNumber *printed = wait_for(s, ^(MastNativeWait *w) {
        UIPrintInteractionController *printer = UIPrintInteractionController.sharedPrintController;
        if (printer.printingItem) { [w finish:@NO]; return; }
        UIPrintInfo *info = UIPrintInfo.printInfo; info.jobName = job.title ?: @"Mast";
        info.outputType = options.color ? UIPrintInfoOutputGeneral : UIPrintInfoOutputGrayscale;
        info.duplex = options.duplex == 2 ? UIPrintInfoDuplexLongEdge : options.duplex == 3 ? UIPrintInfoDuplexShortEdge : UIPrintInfoDuplexNone;
        printer.printInfo = info; printer.printingItem = pdf;
        w.dismiss = ^{ [printer dismissAnimated:NO]; printer.printingItem = nil; };
        void (^done)(UIPrintInteractionController *, BOOL, NSError *) = ^(UIPrintInteractionController *p, BOOL completed, NSError *error) { p.printingItem = nil; [w finish:@(completed && !error)]; };
        [w.lock lock]; BOOL cancelled = w.finished; [w.lock unlock];
        if (cancelled || !atomic_load(&s->alive)) { printer.printingItem = nil; [w finish:@NO]; return; }
        BOOL shown = UIDevice.currentDevice.userInterfaceIdiom == UIUserInterfaceIdiomPad
            ? [printer presentFromRect:front().view.bounds inView:front().view animated:YES completionHandler:done]
            : [printer presentAnimated:YES completionHandler:done];
        if (!shown) { printer.printingItem = nil; [w finish:@NO]; }
    });
    return printed.boolValue;
}

typedef struct {
    uint64_t key, parent, role, state, actions;
    int64_t x, y, w, h;
    double at, low, high, step;
    uint64_t selection, selected, level, index, of;
    uint64_t name, value, help, kind, lines, line_place;
} NativeVoiceRecord;
_Static_assert(sizeof(NativeVoiceRecord) == 192, "voice ABI");
static _Atomic uint64_t voice_requests;
static BOOL voice_event(MastNativeSession *s, uint64_t window, uint64_t what, uint64_t key, uint64_t action) {
    if (!atomic_load(&s->alive)) return NO;
    MastEvent event = {17, window, what, key, action, 0};
    return session_event(s, &event);
}
@interface MastNativeElement : UIAccessibilityElement
@property (nonatomic, strong) MastNativeSession *session;
@property (nonatomic) uint64_t window;
@property (nonatomic) NativeVoiceRecord record;
@property (nonatomic) CGPoint origin;
- (void)layout;
- (BOOL)activate;
@end
@implementation MastNativeElement
- (void)layout {
    self.accessibilityFrameInContainerSpace = CGRectMake(desktop_left + (self.origin.x + self.record.x) * desktop_scale, desktop_top + (self.origin.y + self.record.y) * desktop_scale, self.record.w * desktop_scale, self.record.h * desktop_scale);
}
- (BOOL)activate { return self.record.actions & (1ull << 1) ? voice_event(self.session, self.window, 2, self.record.key, 1) : NO; }
- (BOOL)accessibilityActivate { return [self activate]; }
- (void)accessibilityIncrement { if (self.record.actions & (1ull << 5)) voice_event(self.session, self.window, 2, self.record.key, 5); }
- (void)accessibilityDecrement { if (self.record.actions & (1ull << 6)) voice_event(self.session, self.window, 2, self.record.key, 6); }
- (void)accessibilityElementDidBecomeFocused {
    if (self.record.actions & (1ull << 2)) voice_event(self.session, self.window, 2, self.record.key, 2);
}
@end
static NSString *voice_slice(uint64_t field, const uint16_t *text, uint64_t count) {
    uint64_t at = field >> 32, n = field & 0xffffffff;
    return n && at <= count && n <= count - at ? [[NSString alloc] initWithCharacters:text + at length:(NSUInteger)n] : nil;
}
static NSArray<MastNativeSession *> *active_sessions(void) {
    NSMutableArray *active = [NSMutableArray new];
    [sessions_lock lock];
    for (int i = 0; i < 8; i++) if (sessions[i]) [active addObject:sessions[i]];
    [sessions_lock unlock];
    return active;
}
static void publish_voice(void) {
    NSMutableArray *all = [NSMutableArray new];
    NSArray *active = active_sessions();
    for (id value in active) if ([value isKindOfClass:MastNativeSession.class]) {
        MastNativeSession *s = value; if (!atomic_load(&s->alive)) continue;
        for (NSArray *elements in s.voice.allValues) [all addObjectsFromArray:elements];
        for (MastNativeWeb *w in s.webs.allValues) if (!w.clip.hidden) [all addObject:w.view];
    }
    content.isAccessibilityElement = NO; content.accessibilityElements = all;
}
static void describe(MastNativeSession *s, uint64_t window) {
    if (UIAccessibilityIsVoiceOverRunning()) voice_event(s, window, 1 | (atomic_fetch_add(&voice_requests, 1) + 1) << 8, 0, 0);
}
static uint64_t voice(MastNativeSession *s, const MastNativeCall *call) {
    uint64_t kind = call->a, window = call->b;
    if (kind < 1 || kind > 4) return 0;
    NSData *data = kind == 1 && call->c && call->d <= 32 * 1024 * 1024 ? [NSData dataWithBytes:(void *)call->c length:call->d] : nil;
    NSString *announcement = kind == 4 ? native_wide((PanelText){call->c,call->d}) : nil;
    dispatch_async(dispatch_get_main_queue(), ^{
        if (!atomic_load(&s->alive)) return;
        if (kind == 4) { if (announcement.length) UIAccessibilityPostNotification(UIAccessibilityAnnouncementNotification, announcement); return; }
        if (kind == 2) { [s.voice removeObjectForKey:@(window)]; publish_voice(); return; }
        if (kind == 3) { describe(s, window); return; }
        if (data.length < 64) return;
        uint64_t head[8]; memcpy(head, data.bytes, 64);
        uint64_t count = head[0], units = head[1];
        if (count > 100000 || units > (data.length - 64) / 2 || count > (data.length - 64 - 2 * units) / sizeof(NativeVoiceRecord)) return;
        const uint16_t *text = (const void *)((const uint8_t *)data.bytes + 64 + count * sizeof(NativeVoiceRecord));
        NSMutableArray *elements = [NSMutableArray new];
        for (uint64_t i = 0; i < count; i++) {
            NativeVoiceRecord record; memcpy(&record, (const uint8_t *)data.bytes + 64 + i * sizeof record, sizeof record);
            if (record.state & (0x8000 | 0x10000) || record.state & (1ull << 36)) continue;
            MastNativeElement *e = [[MastNativeElement alloc] initWithAccessibilityContainer:content]; e.session = s; e.window = window; e.record = record;
            e.accessibilityLabel = voice_slice(record.name, text, units); e.accessibilityHint = voice_slice(record.help, text, units);
            e.accessibilityValue = record.state & 0x20000000 ? nil : voice_slice(record.value, text, units);
            UIAccessibilityTraits traits = 0;
            if (record.role == 43 || record.role == 44 || record.role == 45 || record.role == 56) traits |= UIAccessibilityTraitButton;
            if (record.role == 30) traits |= UIAccessibilityTraitLink;
            if (record.role == 40) traits |= UIAccessibilityTraitImage;
            if (record.role == 41) traits |= UIAccessibilityTraitStaticText;
            if (record.actions & ((1ull << 5) | (1ull << 6))) traits |= UIAccessibilityTraitAdjustable;
            if (record.state & (2 | 0x10)) traits |= UIAccessibilityTraitSelected;
            if (record.state & 1) traits |= UIAccessibilityTraitNotEnabled;
            e.accessibilityTraits = traits;
            e.origin = CGPointMake((int64_t)head[2], (int64_t)head[3]); [e layout];
            if (e.accessibilityLabel.length || e.accessibilityValue.length || record.actions) [elements addObject:e];
        }
        s.voice[@(window)] = elements; publish_voice();
        UIAccessibilityPostNotification(UIAccessibilityLayoutChangedNotification, nil);
    });
    return 1;
}

static void reset_session(MastNativeSession *s) {
    atomic_store(&s->alive, 0); cancel_waits(s);
    [s.lock lock]; [s.printing removeAllObjects]; NSArray *scopes = s.scopes.allObjects; [s.scopes removeAllObjects]; [s.lock unlock];
    for (NSURL *url in scopes) [url stopAccessingSecurityScopedResource];
    dispatch_async(dispatch_get_main_queue(), ^{ for (MastNativeWeb *w in s.webs.allValues) [w close]; [s.webs removeAllObjects]; [s.voice removeAllObjects]; [s.windows removeAllObjects]; publish_voice(); });
}
static uint64_t handle_native(int owner, const MastNativeCall *call) {
    if (owner < 0 || owner >= 8) return 0;
    [sessions_lock lock]; MastNativeSession *s = sessions[owner];
    if (call->group == MAST_NATIVE_START) {
        if (s) atomic_store(&s->alive, 0);
        MastNativeSession *fresh = [MastNativeSession new]; fresh.owner = owner; fresh.offline = call->a != 0;
        sessions[owner] = fresh; [sessions_lock unlock]; if (s) reset_session(s); return 1;
    }
    [sessions_lock unlock];
    if (!s) return 0;
    if (call->group == MAST_NATIVE_CANCEL || call->group == MAST_NATIVE_RESET) {
        atomic_store(&s->alive, 0); cancel_waits(s);
        if (call->group == MAST_NATIVE_RESET) reset_session(s);
        return 1;
    }
    if (!atomic_load(&s->alive)) return 0;
    if (call->group == MAST_NATIVE_PRINT) return printing(s, call);
    if (call->group != MAST_NATIVE_UI) return 0;
    if (call->what == 13) return panel(s, (Panel *)call->a);
    if (call->what == 67) return web(s, call);
    if (call->what == 63) return voice(s, call);
    uint64_t what = call->what, window = call->a;
    if (what == 2 || what == 6) dispatch_async(dispatch_get_main_queue(), ^{
        if (what == 2 && atomic_load(&s->alive)) { [s.windows addObject:@(window)]; describe(s, window); }
        else if (what == 6) { [s.windows removeObject:@(window)]; [s.voice removeObjectForKey:@(window)]; publish_voice(); }
    });
    return 0;
}
static uint64_t native_handler(int owner, const MastNativeCall *call) {
    @autoreleasepool { return handle_native(owner, call); }
}
void mast_native_services_install(UIViewController *host, UIView *view) {
    NSCAssert(NSThread.isMainThread, @"Native service installation must be on the main thread");
    presenter = host; content = view;
    static dispatch_once_t once;
    dispatch_once(&once, ^{
        sessions_lock = [NSLock new]; mast_ios_set_native_handler(native_handler);
        [NSNotificationCenter.defaultCenter addObserverForName:UIAccessibilityVoiceOverStatusDidChangeNotification object:nil queue:NSOperationQueue.mainQueue usingBlock:^(NSNotification *note) {
            for (MastNativeSession *s in active_sessions()) for (NSNumber *window in s.windows) describe(s, window.unsignedLongLongValue);
        }];
        [NSNotificationCenter.defaultCenter addObserverForName:UIApplicationDidEnterBackgroundNotification object:nil queue:NSOperationQueue.mainQueue usingBlock:^(NSNotification *note) {
            for (MastNativeSession *s in active_sessions()) cancel_waits(s);
        }];
    });
}
void mast_native_services_layout(double left, double top, double scale) {
    desktop_left = left; desktop_top = top; desktop_scale = scale;
    for (MastNativeSession *s in active_sessions()) { if (atomic_load(&s->alive)) {
        for (MastNativeWeb *w in s.webs.allValues) [w layout];
        for (NSArray *elements in s.voice.allValues) for (MastNativeElement *e in elements) [e layout];
    } }
}
