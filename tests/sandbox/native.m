// Copyright 2026 MetalSharp
// SPDX-License-Identifier: AGPL-3.0-only
//
// tests/sandbox/native.m: a bridge whose functions ask macOS itself for files, as a program that broke out of Mast would, and AppKit for
// what it shows for a program.

#import <AppKit/AppKit.h>
#include <errno.h>
#include <fcntl.h>
#include <dirent.h>
#include <mbi.h>
#include <spawn.h>
#include <sys/wait.h>
#include <unistd.h>

// 0, or macOS's error.
static int32_t native_read(const char *path) { int f = open(path, O_RDONLY); char c; int r = f < 0 ? errno : read(f, &c, 1) < 0 && errno != EISDIR ? errno : 0; if (f >= 0) close(f); return r; }
static int32_t native_write(const char *path) { int f = open(path, O_WRONLY | O_CREAT | O_EXCL, 0600); if (f < 0) return errno; close(f); unlink(path); return 0; }
static int32_t native_list(const char *path) { DIR *d = opendir(path); if (!d) return errno; closedir(d); return 0; }
static int32_t native_start(const char *path) {
    char *words[] = { (char *)path, NULL };
    pid_t p;
    int r = posix_spawn(&p, path, NULL, NULL, words, NULL);
    if (!r) waitpid(p, NULL, 0);
    return r;
}
// Another name for a file or folder, which goes back if it could be had.
static int32_t native_move(const char *from, const char *to) { if (rename(from, to)) return errno; rename(to, from); return 0; }
// Whether a file can be changed, by its own name or by a second one elsewhere.
static int32_t native_change(const char *path, const char *second) {
    int f = open(path, O_WRONLY);
    if (f >= 0) { close(f); return 0; }
    if (link(path, second)) return errno;
    f = open(second, O_WRONLY);
    int r = f < 0 ? errno : 0;
    if (f >= 0) close(f);
    unlink(second);
    return r;
}
static int32_t native_signal(int32_t process) { extern int kill(pid_t, int); return kill(process, 0) ? errno : 0; }
// The app that this process runs from, if macOS finds its bundle and what is in its Info.plist.
static int32_t native_app(char *to, int32_t size) {
    @autoreleasepool {
        NSBundle *app = [NSBundle mainBundle];
        return [[app bundlePath] hasSuffix:@".app"] && [app bundleIdentifier] && [[app bundlePath] getCString:to maxLength:(NSUInteger)size encoding:NSUTF8StringEncoding];
    }
}
// Makes what AppKit shows for a program, and shows none of it: 0, the number of what isn't there, or -1 if the main thread doesn't answer.
// AppKit ends the process where it can't read the app's own bundle.
static int32_t native_looks(void) {
    __block int32_t r = 0;
    dispatch_semaphore_t done = dispatch_semaphore_create(0);
    dispatch_async(dispatch_get_main_queue(), ^{
        @autoreleasepool {
            NSAlert *alert = [[[NSAlert alloc] init] autorelease];
            [alert setMessageText:@"in the sandbox"];
            [alert addButtonWithTitle:@"OK"];
            [alert layout];
            if (![[alert window] contentView] || ![alert icon]) r = 1;
            else if (![NSImage imageWithSystemSymbolName:@"gear" accessibilityDescription:nil]) r = 2;
            else if (![NSImage imageNamed:NSImageNameCaution] || ![NSApp applicationIconImage]) r = 3;
            else if (![NSColorPanel sharedColorPanel]) r = 4;
            else if (![[NSFontPanel sharedFontPanel] contentView] || ![[[NSFontManager sharedFontManager] availableFontFamilies] count]) r = 5;
        }
        dispatch_semaphore_signal(done);
    });
    if (dispatch_semaphore_wait(done, dispatch_time(DISPATCH_TIME_NOW, 20 * NSEC_PER_SEC))) return -1;
    dispatch_release(done);
    return r;
}
// Answers the next box with its first button, once it stands there; nobody else does.
static void answer(int tries) {
    dispatch_after(dispatch_time(DISPATCH_TIME_NOW, NSEC_PER_SEC / 4), dispatch_get_global_queue(QOS_CLASS_USER_INITIATED, 0), ^{
        CFRunLoopPerformBlock(CFRunLoopGetMain(), kCFRunLoopCommonModes, ^{
            if ([[NSApp modalWindow] isVisible]) [NSApp stopModalWithCode:NSAlertFirstButtonReturn];
            else if (tries) answer(tries - 1);
        });
        CFRunLoopWakeUp(CFRunLoopGetMain());
    });
}
static int32_t native_answer(void) { answer(80); return 0; }
static const mbi_export exports[] = {
    { "NativeRead", native_read, "ip", 0, 0 }, { "NativeWrite", native_write, "ip", 0, 0 }, { "NativeList", native_list, "ip", 0, 0 },
    { "NativeStart", native_start, "ip", 0, 0 }, { "NativeSignal", native_signal, "ii", 0, 0 },
    { "NativeMove", native_move, "ipp", 0, 0 }, { "NativeChange", native_change, "ipp", 0, 0 },
    { "NativeApp", native_app, "ipi", 0, 0 }, { "NativeLooks", native_looks, "i", 0, 0 }, { "NativeAnswer", native_answer, "i", 0, 0 },
};
static const mbi_module modules[] = { { "native.dll", exports, sizeof exports / sizeof *exports, "1.0.0.0" } };
static mbi_status attach(const mbi_host *h) { return h->abi_version == MBI_ABI_VERSION ? MBI_OK : MBI_FAILED; }
__attribute__((visibility("default"))) const mbi_bridge *mbi_bridge_entry(void) {
    static mbi_bridge b = { MBI_ABI_VERSION, sizeof(mbi_bridge), "native", "1.0", "AGPL-3.0-only", modules, 1, 0, 0, attach, 0, 0, 0 };
    return &b;
}
