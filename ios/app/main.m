// Copyright 2026 MetalSharp
// SPDX-License-Identifier: AGPL-3.0-only

// Mast as an app for iPhone and iPad, for who works on it: a list of the Windows programs in its folder, and the screen of the one
// that runs, with touch, keyboards and mice. What programs print is on the screen too, and in Documents/mast.txt. docs/ios.md has how to
// build it and how it is used.

#import <UIKit/UIKit.h>
#ifdef MAST_APPLE_SDK
#import <AVFAudio/AVFAudio.h>
#import <GameController/GameController.h>
#import <Metal/Metal.h>
#import <QuartzCore/QuartzCore.h>
#include <mach/mach.h>
#include <os/proc.h>
#else
typedef NSUInteger UIInterfaceOrientationMask;
typedef NSUInteger UIRectEdge;
typedef NSInteger UITextAutocorrectionType;
typedef NSInteger UITextAutocapitalizationType;
typedef NSInteger UITextSpellCheckingType;
#endif

#include "../desktop.h"
#include "../ios.h"
#include "../jit.h"
#include "../layers.h"
#include "front.h"
#ifdef MAST_APPLE_SDK
#import "Frontend.h"
#import "Statistics.h"
#import "Graphics.h"
#import "MiniPlayer.h"
#import "LaunchDiagnostics.h"
#import "Haptics.h"
#import "NativeServices.h"
#include "FrameTiming.h"
extern void *MastCreateLibraryController(void);
static void frontend_apply(NSString *program);
static void frontend_refresh_policy(void);
static NSString *frontend_localized(NSString *key);
static BOOL microphone_session;
static BOOL prefer_legacy_direct3d;
#endif
static BOOL launch_cancelled;

#include <dirent.h>
#include <dlfcn.h>
#include <fcntl.h>
#include <errno.h>
#include <mach/mach_time.h>
#include <objc/runtime.h>
#include <pthread.h>
#include <sys/stat.h>
#include <sys/mman.h>
#include <unistd.h>

// What programs print and what Mast and the app tell: all of it goes to the file by descriptors 1 and 2, so that the last words before an end
// are there too. The end of the file is on the screen.

static UITextView *text;
static void say(const char *format, ...) __attribute__((format(printf, 1, 2)));
static void say(const char *format, ...) {
    va_list more;
    va_start(more, format);
    vdprintf(1, format, more);
    va_end(more);
}
static void show_text(void) {
    static off_t shown;
    struct stat about;
    if (fstat(1, &about) || about.st_size == shown) return;
    char end[6000];
    shown = about.st_size;
    ssize_t have = pread(1, end, sizeof end - 1, shown < (off_t)sizeof end ? 0 : shown - (off_t)sizeof end + 1), n = 0;
    // A character may be cut at the beginning, and a program may print what is no UTF-8.
    for (ssize_t i = 0; i < have; i++) if (end[i] == '\n' || (end[i] >= 32 && end[i] < 127)) end[n++] = end[i];
    end[n] = 0;
    text.text = [NSString stringWithUTF8String:end];
    if (n) [text scrollRangeToVisible:NSMakeRange((NSUInteger)n - 1, 1)];
}
static void why_it_stops(NSException *e) { say("The app stops: %s: %s\n", e.name.UTF8String, e.reason.UTF8String); }

// Memory for translated code, see ios/jit.h.

// Who gives it: StikDebug, or a debugger that somebody attaches from a computer. Without it programs are interpreted.
enum { STIKDEBUG, COMPUTER, NOBODY, GIVERS };
static NSString *const givers[] = {@"Translated, by StikDebug", @"Translated, by a computer's debugger", @"Interpreted"};
static int giver;
static BOOL translated;
#ifdef MAST_APPLE_SDK
static int display_preset;
static NSString *const displays[] = {@"Écran Windows : 960 × 540", @"Écran Windows : 1280 × 720"};
#endif
static BOOL open_stikdebug(void) {
    NSData *script = [NSData dataWithContentsOfFile:[NSBundle.mainBundle.bundlePath stringByAppendingPathComponent:@"debugger.js"]];
    const char *data = [script base64EncodedStringWithOptions:0].UTF8String;
    NSMutableString *url = [[NSMutableString alloc] init];
    [url appendFormat:@"stikdebug://enable-jit?bundle-id=%s&pid=%d&script-data=", NSBundle.mainBundle.bundleIdentifier.UTF8String, getpid()];
    if (!data) return NO;
    // In a URL's query these three mean something else.
    for (size_t n; *data; data += n) {
        n = strcspn(data, "+/=");
        [url appendFormat:@"%.*s", (int)n, data];
        if (data[n]) [url appendFormat:@"%%%02X", data[n++]];
    }
    __block BOOL opened = NO;
    dispatch_semaphore_t done = dispatch_semaphore_create(0);
    dispatch_async(dispatch_get_main_queue(), ^{
        [UIApplication.sharedApplication openURL:[NSURL URLWithString:url] options:@{} completionHandler:^(BOOL good) {
            opened = good;
            dispatch_semaphore_signal(done);
        }];
    });
    dispatch_semaphore_wait(done, dispatch_time(DISPATCH_TIME_NOW, 60 * NSEC_PER_SEC));
    return opened;
}
static void get_jit(void) {
    static const char *const why[] = {
        "The program is translated.\n", "no debugger is attached", "the debugger gave no memory", "the memory can't be written", "code doesn't run in the memory",
        "the processor lacks what the translated code needs",
    };
    int error = mast_ios_get_jit();
    if (error == 1 && giver == STIKDEBUG && !open_stikdebug()) say("StikDebug couldn't be opened.\n");
    else if (error == 1) {
        say(giver == STIKDEBUG ? "Waiting for StikDebug. Come back here when it is done.\n" : "Waiting for a debugger, for process %d.\n", getpid());
        // A debugger that is attached has to go on before it can answer.
        int ticks = 300;
        const char *test_wait = getenv("MAST_IOS_TEST_JIT_WAIT_SECONDS");
        if (test_wait && getenv("MAST_IOS_TEST_TOKEN")) {
            int seconds = atoi(test_wait);
            ticks = (seconds < 0 ? 0 : seconds > 30 ? 30 : seconds) * 10;
        }
        for (int i = 0; i < ticks && !mast_ios_debugged() && !launch_cancelled; i++) usleep(100000);
        if (mast_ios_debugged()) usleep(1500000);
        error = mast_ios_get_jit();
    }
    if (error) say("JIT not available: %s. The requested JIT launch is cancelled.\n", why[error]);
    else say("%s", why[0]);
    translated = error == 0;
}

// The programs: those of 64 bits in Documents/Programs, up to four folders deep.

static NSMutableArray<NSString *> *programs;
static NSString *folder;
#ifdef MAST_APPLE_SDK
static BOOL shell_console_mode, shell_show_fps = YES, shell_ready, shell_profile_launch, shell_chrome_hidden;
static double shell_fps;
static NSString *active_program, *profile_note;
static NSString *last_session_message;
static NSDictionary *active_settings;
static NSArray<NSString *> *launch_arguments;
static NSString *launch_container_root;
static NSDictionary *launch_request;
static UIViewController *shell_controller;
static CADisplayLink *graphics_display_link;
static int host_link_observed_hz = 60;
static MastMiniPlayerHost *mini_player_host;
#endif
static int is_program(const char *path) {
    unsigned char head[64], signature[6] = "";
    int f = open(path, O_RDONLY | O_CLOEXEC);
    if (f < 0) return 0;
    if (pread(f, head, sizeof head, 0) == sizeof head && head[0] == 'M' && head[1] == 'Z') pread(f, signature, sizeof signature, *(uint32_t *)(head + 60));
    close(f);
    return !memcmp(signature, "PE\0\0\x64\x86", 6);
}
#ifdef MAST_APPLE_SDK
#import "StorePaths.h"
#endif
static void look_in(NSString *path, NSString *name, int deeper) {
    DIR *d = opendir(path.fileSystemRepresentation);
    if (!d) return;
    for (struct dirent *e; (e = readdir(d));) {
        NSString *part = e->d_name[0] == '.' ? nil : [NSString stringWithUTF8String:e->d_name];
        if (!part || [part isEqualToString:@"MastInstallers"]) continue;
        NSString *one = [path stringByAppendingPathComponent:part], *called = [name stringByAppendingPathComponent:part];
        struct stat about;
        if (lstat(one.fileSystemRepresentation, &about) || S_ISLNK(about.st_mode)) continue;
        size_t n = strlen(e->d_name);
        if (S_ISDIR(about.st_mode)) { if (deeper) look_in(one, called, deeper - 1); }
        else if (n > 4 && ((!strcasecmp(e->d_name + n - 4, ".exe") && is_program(one.fileSystemRepresentation))
#ifdef MAST_APPLE_SDK
            || (!strcasecmp(e->d_name + n - 4, ".msi") && frontend_is_msi(one.fileSystemRepresentation))
#endif
            )) [programs addObject:called];
    }
    closedir(d);
}
static void look(void) {
    [programs removeAllObjects];
    look_in(folder, @"", 12);
#ifdef MAST_APPLE_SDK
    NSString *windows = [folder.stringByDeletingLastPathComponent stringByAppendingPathComponent:@"Windows"];
    look_in(windows, @"@windows", 12);
    NSString *containers = [folder.stringByDeletingLastPathComponent stringByAppendingPathComponent:@"Containers"];
    for (NSString *identifier in [NSFileManager.defaultManager contentsOfDirectoryAtPath:containers error:nil]) {
        NSString *root = frontend_container_root(identifier);
        if (root && ![identifier isEqualToString:@"legacy"]) look_in(root, [@"@container" stringByAppendingPathComponent:identifier], 12);
    }
    if (is_program(frontend_program_path(@"@system/msiexec.exe").fileSystemRepresentation)) [programs addObject:@"@system/msiexec.exe"];
#endif
    [programs sortUsingComparator:^(NSString *a, NSString *b) {
        int order = strcasecmp(a.UTF8String, b.UTF8String);
        return (NSComparisonResult)(order > 0) - (NSComparisonResult)(order < 0);
    }];
}

static BOOL running;
static int across, down;
static void show_menu(void);
static void *run(void *given) {
    @autoreleasepool {
        NSString *program = CFBridgingRelease(given);
        NSString *home = NSHomeDirectory(), *bundle = NSBundle.mainBundle.bundlePath;
        NSString *programPath = [folder stringByAppendingPathComponent:program];
        int argumentCount = 0;
        const char *argumentValues[57] = {0};
#ifdef MAST_APPLE_SDK
        programPath = frontend_program_path(program);
        NSString *containerPath = [launch_container_root copy] ?: [home stringByAppendingPathComponent:@"Documents/Windows"];
        if (!programPath) {
            dispatch_async(dispatch_get_main_queue(), ^{ last_session_message = @"Le programme à ouvrir est introuvable."; running = NO; show_menu(); });
            return 0;
        }
        NSString *gameFolder = frontend_game_folder(active_settings[@"gameFolder"], programPath);
        NSArray<NSString *> *arguments = [launch_arguments copy] ?: @[];
        for (NSString *argument in arguments) if (argumentCount < 57) argumentValues[argumentCount++] = argument.UTF8String;
#endif
#ifdef MAST_APPLE_SDK
        say("Mast iOS — essai local. Mode %s.\n", giver == NOBODY ? "interprété" : "JIT demandé");
        say("Écran Windows : %d × %d.\n", across, down);
#endif
        say("%s\n", program.UTF8String);
        translated = NO;
#ifdef MAST_APPLE_SDK
        mast_launch_phase(giver == NOBODY ? "engine" : "jit");
#endif
        if (giver != NOBODY) get_jit();
#ifdef MAST_APPLE_SDK
        if (launch_cancelled || (giver != NOBODY && !translated)) {
            mast_launch_end(launch_cancelled ? "cancelled" : "jit-unavailable", 0, 0);
            dispatch_async(dispatch_get_main_queue(), ^{
                if (!launch_cancelled) last_session_message = frontend_localized(@"Le JIT n’a pas été activé. Activez-le avec le Mac ou StikDebug, puis relancez le jeu. Le mode Interprétation reste un choix explicite dans les réglages.");
                running = NO; show_menu();
            });
            return 0;
        }
        mast_launch_phase("engine");
#endif
        mast_ios_translate(giver != NOBODY);
        int status = 0, error = 0, completed = 0, repetitions = 1;
#ifdef MAST_APPLE_SDK
        const char *repeat = getenv("MAST_IOS_TEST_REPEATS");
        if (repeat) { int asked = atoi(repeat); if (asked >= 1 && asked <= 3) repetitions = asked; }
        const char *original = prefer_legacy_direct3d ? getenv("MAST_BRIDGES") : NULL;
        char *saved_bridges = original ? strdup(original) : NULL;
        BOOL changed_bridges = prefer_legacy_direct3d && (!original || saved_bridges) && !setenv("MAST_BRIDGES", "DXVK", 1);
#endif
        for (int attempt = 0; attempt < repetitions; attempt++) {
        error = mast_ios_run_in_folder(
#ifdef MAST_APPLE_SDK
                                 containerPath.fileSystemRepresentation,
#else
                                 [home stringByAppendingPathComponent:@"Documents/Windows"].fileSystemRepresentation,
#endif
#ifdef MAST_APPLE_SDK
                                 [bundle stringByAppendingPathComponent:@"MastResources"].fileSystemRepresentation,
#else
                                 [bundle stringByAppendingPathComponent:@"mast"].fileSystemRepresentation,
#endif
                                 programPath.fileSystemRepresentation,
#ifdef MAST_APPLE_SDK
                                 gameFolder.fileSystemRepresentation,
#else
                                 NULL,
#endif
                                 argumentCount, argumentValues, &status);
        completed++;
        if (error || status) break;
        }
#ifdef MAST_APPLE_SDK
        if (changed_bridges) {
            if (saved_bridges) setenv("MAST_BRIDGES", saved_bridges, 1);
            else unsetenv("MAST_BRIDGES");
        }
        free(saved_bridges);
#endif
        (void)completed;
        // A bootstrapper can finish after handing its window to a client or a
        // game in another Mast copy. Keep that session visible until its children
        // have finished or the user stops the session through normal cleanup.
        int observed_children = mast_ios_others();
        (void)observed_children;
        while (!error && mast_ios_others() > 0) usleep(50000);
#ifdef MAST_APPLE_SDK
        mast_launch_end(launch_cancelled ? "cancelled" : "ended", status, error);
#endif
        if (error) say("The program couldn't be run: %s.\n\n", strerror(error));
        else say("The program ended with %d (0x%x).\n\n", status, (unsigned)status);
#ifdef MAST_APPLE_SDK
        NSDictionary *result = @{@"program": program, @"runtimeError": @(error), @"exitStatus": @(status), @"translated": @(translated),
                                 @"width": @(across), @"height": @(down), @"completed": @(completed), @"system": UIDevice.currentDevice.systemVersion,
                                 @"testToken": NSProcessInfo.processInfo.environment[@"MAST_IOS_TEST_TOKEN"] ?: @"",
                                 @"finishedAt": @([NSDate.date timeIntervalSince1970]), @"observedChildren": @(observed_children), @"container": containerPath.lastPathComponent ?: @""};
        NSData *json = [NSJSONSerialization dataWithJSONObject:result options:NSJSONWritingPrettyPrinted error:nil];
        [json writeToFile:[home stringByAppendingPathComponent:@"Documents/last-run.json"] atomically:YES];
#endif
        dispatch_async(dispatch_get_main_queue(), ^{
#ifdef MAST_APPLE_SDK
            last_session_message = error ? [NSString stringWithFormat:frontend_localized(@"Le programme n’a pas pu être ouvert (%s). Consultez le journal Mast pour les détails."), strerror(error)] :
                status && status != 143 && status != 3010 ? [NSString stringWithFormat:frontend_localized(@"Le programme s’est fermé avec le code %d. Consultez le journal Mast pour identifier une dépendance ou une fonction manquante."), status] : nil;
#endif
            running = NO; show_menu();
        });
    }
    return 0;
}

// The screen of the programs: its size in their points, and where the app's view has it.

static UIViewController *controller;
static UIView *desktop;
static double scale_of(double *left, double *top) {
    CGSize all = desktop.bounds.size;
    if (across <= 0 || down <= 0) { *left = *top = 0; return 0; }
    double scale = all.width / across < all.height / down ? all.width / across : all.height / down;
    *left = (all.width - across * scale) / 2;
    *top = (all.height - down * scale) / 2;
    return scale;
}

// The layers that bridges draw in. What a thread without a run loop changes needs a transaction, or it isn't shown.
static id<MTLDevice> gpu(void) {
    static id<MTLDevice> device;
    static dispatch_once_t once;
    dispatch_once(&once, ^{ device = MTLCreateSystemDefaultDevice(); });
    return device;
}
#ifdef MAST_APPLE_SDK
static void probe_heaps(const char *phase) {
    task_vm_info_data_t memory = {0};
    mach_msg_type_number_t count = TASK_VM_INFO_COUNT;
    kern_return_t result = task_info(mach_task_self(), TASK_VM_INFO, (task_info_t)&memory, &count);
    say("Memory probe %s: status=%d virtual=%llu resident=%llu footprint=%llu regions=%d available=%zu\n", phase,
        result, memory.virtual_size, memory.resident_size, memory.phys_footprint, memory.region_count, os_proc_available_memory());
    say("Memory address bounds %s: min=0x%llx max=0x%llx\n", phase, memory.min_address, memory.max_address);
    void *mapping = mmap(NULL, 16 * 1024 * 1024, PROT_READ | PROT_WRITE, MAP_PRIVATE | MAP_ANON, -1, 0);
    say("Native VM probe %s: 16MiB created=%d errno=%d\n", phase, mapping != MAP_FAILED, mapping == MAP_FAILED ? errno : 0);
    if (mapping != MAP_FAILED) munmap(mapping, 16 * 1024 * 1024);
    if (@available(iOS 26.0, *)) {
        id<MTLDevice> device = gpu();
        const MTLStorageMode modes[] = {MTLStorageModeShared, MTLStorageModePrivate};
        const MTLSparsePageSize pages[] = {0, MTLSparsePageSize16, MTLSparsePageSize64};
        for (unsigned m = 0; m < 2; m++) for (unsigned p = 0; p < 3; p++) {
            MTLHeapDescriptor *desc = [[MTLHeapDescriptor alloc] init];
            desc.resourceOptions = (MTLResourceOptions)(modes[m] << MTLResourceStorageModeShift);
            desc.type = MTLHeapTypePlacement;
            if (pages[p]) desc.maxCompatiblePlacementSparsePageSize = pages[p];
            desc.size = 16 * 1024 * 1024;
            id<MTLHeap> heap = [device newHeapWithDescriptor:desc];
            say("Native Metal heap probe %s: storage=%lu sparse=%lu created=%d\n", phase, (unsigned long)modes[m],
                (unsigned long)pages[p], heap != nil);
        }
    }
}
#endif
static void changing(void) {
    [CATransaction begin];
    [CATransaction setDisableActions:YES];
}
static void changed(void) {
    [CATransaction commit];
    if (!pthread_main_np()) [CATransaction flush];
}
#ifdef MAST_APPLE_SDK
// Count drawable presentation notifications, not display-link callbacks or
// command buffers. Apple's presentedTime is zero for an unpresented drawable.
typedef struct { uint64_t count; double time; } PresentedFrames;
static PresentedFrames presented_frames;
static pthread_mutex_t presented_lock = PTHREAD_MUTEX_INITIALIZER;
// Test-only bounded capture. It never filters or changes live touch events.
static BOOL benchmark_active;
static double benchmark_began, benchmark_times[8192];
static unsigned benchmark_count, benchmark_dropped;
static PresentedFrames frame_sample(void) {
    pthread_mutex_lock(&presented_lock);
    PresentedFrames sample = presented_frames;
    pthread_mutex_unlock(&presented_lock);
    return sample;
}
@interface MastMeasuredMetalLayer : CAMetalLayer
@end
@implementation MastMeasuredMetalLayer
- (id<CAMetalDrawable>)nextDrawable {
    id<CAMetalDrawable> drawable = [super nextDrawable];
    if (drawable && (getenv("MAST_IOS_TEST_TOKEN") || shell_ready)) {
        uint64_t launch_generation = mast_launch_generation();
        [drawable addPresentedHandler:^(id<MTLDrawable> shown) {
            double time = shown.presentedTime;
            if (time <= 0) return;
            mast_launch_presented(launch_generation, time);
            pthread_mutex_lock(&presented_lock);
            presented_frames.count++;
            if (time > presented_frames.time) presented_frames.time = time;
            if (benchmark_active && time >= benchmark_began) {
                if (benchmark_count < 8192) benchmark_times[benchmark_count++] = time;
                else benchmark_dropped++;
            }
            pthread_mutex_unlock(&presented_lock);
        }];
    }
    return drawable;
}
@end
#endif
static void *make_layer(int width, int height) {
    changing();
#ifdef MAST_APPLE_SDK
    CAMetalLayer *l = [[MastMeasuredMetalLayer alloc] init];
#else
    CAMetalLayer *l = [[CAMetalLayer alloc] init];
#endif
    l.device = gpu();
    l.opaque = YES;
    l.contentsGravity = @"resize";
    l.drawableSize = (CGSize){width, height};
    changed();
    return (__bridge_retained void *)l;
}
static void configure_layer(void *layer, const mbi_layer_config *config) {
    CAMetalLayer *l = (__bridge CAMetalLayer *)layer;
    changing();
    if (config->pixel_format) l.pixelFormat = (MTLPixelFormat)config->pixel_format;
    if (config->drawable_width && config->drawable_height) l.drawableSize = (CGSize){config->drawable_width, config->drawable_height};
    if (config->drawable_count == 2 || config->drawable_count == 3) l.maximumDrawableCount = config->drawable_count;
    l.opaque = config->opaque != 0;
    CFStringRef name = kCGColorSpaceSRGB;
    switch (config->color_space) {
    case MBI_COLOR_SCRGB_LINEAR: name = kCGColorSpaceExtendedLinearSRGB; break;
    case MBI_COLOR_HDR10_PQ: name = kCGColorSpaceITUR_2100_PQ; break;
    case MBI_COLOR_BT2020: name = kCGColorSpaceITUR_2020; break;
    case MBI_COLOR_SRGB_LINEAR: name = kCGColorSpaceLinearSRGB; break;
    default: break;
    }
    CGColorSpaceRef space = CGColorSpaceCreateWithName(name);
    l.colorspace = space;
    CGColorSpaceRelease(space);
#ifdef MAST_APPLE_SDK
    mast_graphics_configure(l, config);
#endif
    changed();
}
static void keep_layer(void *layer) { CFRetain(layer); }
static void let_layer_go(void *layer) { CFRelease(layer); }
static uint64_t gpu_number(void) { return [gpu() registryID]; }
static void place_layer(void *layer, const MastLayerPlace *p) {
    CAMetalLayer *l = (__bridge CAMetalLayer *)layer;
    if (p->gone) { [l removeFromSuperlayer]; return; }
    double left, top, scale = scale_of(&left, &top);
    if (![l superlayer]) [desktop.layer addSublayer:l];
    l.hidden = !p->visible;
    if (p->visible) l.frame = CGRectMake(left + p->x * scale, top + p->y * scale, p->width * scale, p->height * scale);
}

// Every engine hands its work to Metal by the same few methods. The app puts its own before them, which wait while it is in the
// background: see front.h.
static void (*commit_buffer)(id, SEL), (*commit_some)(id, SEL, const id __unsafe_unretained *, NSUInteger);
static void (*commit_with)(id, SEL, const id __unsafe_unretained *, NSUInteger, id);
static void buffer_committed(id self, SEL s) {
    front_begin(!pthread_main_np());
#ifdef MAST_APPLE_SDK
    mast_statistics_record((id<MTLCommandBuffer>)self);
#endif
    [(id<MTLCommandBuffer>)self addScheduledHandler:^(id<MTLCommandBuffer> b) { front_end(); }];
    commit_buffer(self, s);
}
// The two Metal 4 entry points may delegate to each other. Instrument once per submission.
#ifdef MAST_APPLE_SDK
static _Thread_local unsigned metal4_commit_depth;
#endif
static void some_committed(id self, SEL s, const id __unsafe_unretained *all, NSUInteger n) {
    front_begin(!pthread_main_np());
#ifdef MAST_APPLE_SDK
    BOOL outer = metal4_commit_depth++ == 0;
    if (outer && n && commit_with) {
        id options = mast_statistics_metal4_options(nil);
        if (options) commit_with(self, NSSelectorFromString(@"commit:count:options:"), all, n, options);
        else commit_some(self, s, all, n);
    } else {
        if (outer && n) mast_statistics_metal4_submission();
        commit_some(self, s, all, n);
    }
    metal4_commit_depth--;
#else
    commit_some(self, s, all, n);
#endif
    front_end();
}
static void with_committed(id self, SEL s, const id __unsafe_unretained *all, NSUInteger n, id options) {
    front_begin(!pthread_main_np());
#ifdef MAST_APPLE_SDK
    if (metal4_commit_depth++ == 0 && n) options = mast_statistics_metal4_options(options);
#endif
    commit_with(self, s, all, n, options);
#ifdef MAST_APPLE_SDK
    metal4_commit_depth--;
#endif
    front_end();
}
static void *put_before(id object, NSString *method, void *ours, void *theirs) {
    Method m = class_getInstanceMethod(object_getClass(object), NSSelectorFromString(method));
    if (!m) return 0;
    *(void **)theirs = (void *)method_getImplementation(m);
    return (void *)method_setImplementation(m, (IMP)ours);
}
static void mind_the_front(void) {
    static dispatch_once_t once;
    dispatch_once(&once, ^{
        put_before([[gpu() newCommandQueue] commandBuffer], @"commit", (void *)buffer_committed, &commit_buffer);
        if (![(id)gpu() respondsToSelector:NSSelectorFromString(@"newMTL4CommandQueue")]) return;
        // Keep both original entry points; wrappers suppress nested instrumentation.
        if (@available(iOS 26.0, *)) {
            id queue = [gpu() newMTL4CommandQueue];
            put_before(queue, @"commit:count:options:", (void *)with_committed, &commit_with);
            put_before(queue, @"commit:count:", (void *)some_committed, &commit_some);
        }
    });
}

static CGImageRef image_of(const uint32_t *pixels, int width, int height, uint32_t alpha) {
    static CGColorSpaceRef space;
    if (!space) space = CGColorSpaceCreateDeviceRGB();
    if (!space || !pixels || width <= 0 || height <= 0) return NULL;
    size_t row = 4 * (size_t)width;
    CFDataRef data = CFDataCreate(0, (const UInt8 *)pixels, (CFIndex)(row * (size_t)height));
    if (!data) return NULL;
    CGDataProviderRef from = CGDataProviderCreateWithCFData(data);
    if (!from) { CFRelease(data); return NULL; }
    CGImageRef image = CGImageCreate((size_t)width, (size_t)height, 8, 32, row, space, kCGBitmapByteOrder32Little | alpha, from, 0, 0, 0);
    CGDataProviderRelease(from);
    CFRelease(data);
    return image;
}

// A mouse. While a program is on the screen the app asks for the system's pointer: that one hides then and stays where it is, the mouse
// tells how far it went, and the program's pointer is drawn here.
static BOOL playing, has_mouse;
static BOOL playing_fullscreen(void) {
#ifdef MAST_APPLE_SDK
    return playing && !mini_player_host.active;
#else
    return playing;
#endif
}
static CALayer *pointer;
static BOOL is_locked(void) { return desktop.window.windowScene.pointerLockState.locked; }
// The parts of a movement that are less than one stay for the next.
static int whole(double *rest, double much) {
    *rest += much;
    int n = (int)*rest;
    *rest -= n;
    return n;
}
static void listen_to_button(GCControllerButtonInput *button, int number) {
    button.pressedChangedHandler = ^(GCControllerButtonInput *b, float value, BOOL pressed) { if (!pressed || is_locked()) mast_ios_mouse_button(number, pressed); };
}
static void watch_mouse(void) {
    static GCMouse *known;
    GCMouse *now = GCMouse.current;
    if (now == known) return;
    known = now;
    has_mouse = now != nil;
    GCMouseInput *input = now.mouseInput;
    input.mouseMovedHandler = ^(GCMouseInput *i, float right, float up) {
        static double x, y;
        if (is_locked()) mast_ios_mouse(whole(&x, right), whole(&y, -up));
    };
    listen_to_button(input.leftButton, 1);
    listen_to_button(input.rightButton, 2);
    listen_to_button(input.middleButton, 3);
    for (NSUInteger i = 0; i < input.auxiliaryButtons.count && i < 2; i++) listen_to_button(input.auxiliaryButtons[i], 4 + (int)i);
    // On iOS the first number is the wheel's, less than 0 away from the person, and the second is sideways.
    input.scroll.valueChangedHandler = ^(GCControllerDirectionPad *pad, float first, float second) {
        static double x, y;
        if (is_locked()) mast_ios_mouse_wheel(whole(&x, 120 * second), whole(&y, -120 * first));
    };
    [controller setNeedsUpdateOfPrefersPointerLocked];
}
static void show_pointer(void) {
    static MastCursor cursor;
    BOOL virtualMouse = NO;
#ifdef MAST_APPLE_SDK
    virtualMouse = playing && [active_settings[@"inputMode"] isEqualToString:@"trackpad"];
#endif
    int number = cursor.number, seen = ((has_mouse && is_locked()) || virtualMouse) && mast_ios_cursor(&cursor);
    if (!pointer) {
        pointer = [[CALayer alloc] init];
        pointer.zPosition = 1000;
        [desktop.layer addSublayer:pointer];
    }
    pointer.hidden = !seen;
    if (!seen) return;
    double left, top, scale = scale_of(&left, &top);
    if (cursor.number != number && cursor.pixels) {
        CGImageRef image = image_of(cursor.pixels, cursor.width, cursor.height, kCGImageAlphaPremultipliedFirst);
        if (image) pointer.contents = CFBridgingRelease(image);
    }
    pointer.frame = CGRectMake(left + (cursor.x - cursor.hot_x) * scale, top + (cursor.y - cursor.hot_y) * scale, cursor.width * scale, cursor.height * scale);
}

// The app's own controller. For a program the system's bars go, a swipe from an edge is the program's first, and the screen lies.
@interface Controller : UIViewController
@end
@implementation Controller
#ifdef MAST_APPLE_SDK
- (void)viewDidLayoutSubviews {
    [super viewDidLayoutSubviews];
    static CGRect previous;
    CGRect available = UIEdgeInsetsInsetRect(self.view.bounds, self.view.safeAreaInsets);
    if (running && ![active_settings[@"kind"] isEqualToString:@"game"]) {
        // Keep the Windows menu/title and document area clear of the native
        // desktop controls. The guest resolution itself remains unchanged.
        CGRect keyboard = self.view.keyboardLayoutGuide.layoutFrame;
        if (keyboard.size.height > self.view.safeAreaInsets.bottom + 20 && keyboard.origin.y > available.origin.y) {
            available.size.height = fmin(available.size.height, keyboard.origin.y - available.origin.y);
        }
        CGFloat bar = fmin(fmax(64, [UIFont preferredFontForTextStyle:UIFontTextStyleBody].lineHeight + 44), available.size.height / 3);
        available.origin.y += bar;
        available.size.height = fmax(1, available.size.height - 2 * bar);
    }
    if (desktop.superview == self.view) desktop.frame = available;
    // The Duo can change its available size without changing orientation.
    // Keep the guest resolution stable while its window is running.
    if (!running && !CGRectEqualToRect(previous, available)) {
        previous = available;
        across = display_preset ? 1280 : 960;
        down = display_preset ? 720 : 540;
        mast_ios_screen(across, down);
        show_menu();
    }
}
#endif
- (BOOL)prefersPointerLocked {
#ifdef MAST_APPLE_SDK
    if (mini_player_host.active) return NO;
#endif
    return playing && has_mouse;
}
- (BOOL)prefersStatusBarHidden { return playing_fullscreen(); }
- (BOOL)prefersHomeIndicatorAutoHidden { return playing_fullscreen(); }
- (UIInterfaceOrientationMask)supportedInterfaceOrientations {
#ifdef MAST_APPLE_SDK
    BOOL game = [active_settings[@"kind"] isEqualToString:@"game"];
    return (playing_fullscreen() && game) || (!running && shell_console_mode) ? UIInterfaceOrientationMaskLandscape : UIInterfaceOrientationMaskAll;
#else
    return playing ? UIInterfaceOrientationMaskLandscape : UIInterfaceOrientationMaskAll;
#endif
}
- (UIRectEdge)preferredScreenEdgesDeferringSystemGestures { return playing_fullscreen() ? UIRectEdgeAll : 0; }
@end

// What the display has for programs. One of 120 Hz changes between that and less as it likes, and programs count on a rate.
enum { REFRESHES = 60 };
@interface Desktop : UIView <UIKeyInput>
@end
@implementation Desktop {
    double _x, _y;
    int _button, _wait;
    BOOL _held, _keyboard;
    UIView *_none;
    UIAlertController *_box;
    int _question;
    unsigned _times;
#ifdef MAST_APPLE_SDK
    UILabel *_fps;
    CFTimeInterval _fps_checked;
    PresentedFrames _fps_before;
#endif
}
#ifdef MAST_APPLE_SDK
// Local development tests use the same input functions as touch and keyboards.
// Only the current explicit test launch can consume a command; stale commands
// from another run are ignored. Nothing is read during ordinary app launches.
- (void)testInputAtTime:(CFTimeInterval)timestamp {
    const char *token = getenv("MAST_IOS_TEST_TOKEN");
    if (!token || !getenv("MAST_IOS_TEST_PROGRAM")) return;
    static CFTimeInterval checked;
    static NSString *last;
    if (timestamp - checked < 0.1) return;
    checked = timestamp;
    NSString *documents = folder.stringByDeletingLastPathComponent;
    NSData *data = [NSData dataWithContentsOfFile:[documents stringByAppendingPathComponent:@"test-input.json"]];
    NSDictionary *command = data ? [NSJSONSerialization JSONObjectWithData:data options:0 error:nil] : nil;
    if (![command isKindOfClass:NSDictionary.class] || ![command[@"testToken"] isEqualToString:[NSString stringWithUTF8String:token]]) return;
    NSString *identifier = command[@"id"], *action = command[@"action"];
    if (![identifier isKindOfClass:NSString.class] || [last isEqualToString:identifier] || ![action isKindOfClass:NSString.class]) return;
    last = identifier;
    double hold = fmax(0.02, fmin(10.0, [command[@"hold"] doubleValue]));
    NSMutableDictionary *answer = [@{@"testToken": [NSString stringWithUTF8String:token], @"id": identifier, @"action": action} mutableCopy];
    void (^done)(void) = ^{
        answer[@"frontend"] = [MastFrontend state];
        answer[@"handledAt"] = @([NSDate.date timeIntervalSince1970]);
        NSData *encoded = [NSJSONSerialization dataWithJSONObject:answer options:0 error:nil];
        [encoded writeToFile:[documents stringByAppendingPathComponent:@"test-input-result.json"] atomically:YES];
        // Unique names avoid an external file-transfer session retaining an old
        // inode when the shared acknowledgement is replaced atomically.
        if ([[NSUUID alloc] initWithUUIDString:identifier]) {
            NSString *resultName = [NSString stringWithFormat:@"test-input-%@-result.json", identifier];
            [encoded writeToFile:[documents stringByAppendingPathComponent:resultName] atomically:YES];
        }
        say("Mast test input completed: %s (%s)\n", identifier.UTF8String, action.UTF8String);
    };
    if ([action isEqualToString:@"shell"]) {
        NSString *name = command[@"name"];
        if ([name isEqualToString:@"state"]) { done(); return; }
        if ([name isEqualToString:@"graphics-probe"]) {
            dispatch_async(dispatch_get_global_queue(QOS_CLASS_UTILITY, 0), ^{
                NSDictionary *probe = mast_graphics_probe();
                dispatch_async(dispatch_get_main_queue(), ^{ answer[@"graphicsProbe"] = probe; done(); });
            });
            return;
        }
        NSMutableDictionary *info = [@{@"action": name ?: @""} mutableCopy];
        if ([name isEqualToString:@"launch-library"] && [command[@"program"] isKindOfClass:NSString.class]) info[@"program"] = command[@"program"];
        [NSNotificationCenter.defaultCenter postNotificationName:@"MastShellTestAction" object:nil userInfo:info];
        dispatch_after(dispatch_time(DISPATCH_TIME_NOW, 500 * NSEC_PER_MSEC), dispatch_get_main_queue(), done);
    } else if ([action isEqualToString:@"launch"]) {
        [MastFrontend startGame:command[@"program"]]; done();
    } else if ([action isEqualToString:@"text"]) {
        [MastFrontend typeText:command[@"text"] ?: @""]; done();
    } else if ([action isEqualToString:@"shortcut"]) {
        [MastFrontend shortcut:[command[@"usage"] intValue] modifiers:[command[@"modifiers"] intValue]]; done();
    } else if ([action isEqualToString:@"settings"]) {
        [MastFrontend saveSettings:command[@"settings"] forGame:command[@"program"]]; done();
    } else if ([action isEqualToString:@"pad"]) {
        int axis = [command[@"axis"] intValue];
        [MastFrontend axis:axis value:[command[@"value"] floatValue]];
        dispatch_after(dispatch_time(DISPATCH_TIME_NOW, (int64_t)(hold * NSEC_PER_SEC)), dispatch_get_main_queue(), ^{ [MastFrontend axis:axis value:0]; done(); });
    } else if ([action isEqualToString:@"benchmark"]) {
        pthread_mutex_lock(&presented_lock);
        BOOL busy = benchmark_active;
        pthread_mutex_unlock(&presented_lock);
        if (busy) { answer[@"error"] = @"A benchmark is already running"; done(); return; }
        double seconds = fmax(1.0, fmin(30.0, [command[@"seconds"] doubleValue]));
        int usage = [command[@"usage"] intValue];
        uint16_t character = (uint16_t)[command[@"character"] unsignedIntValue];
        NSMutableArray *axes = [NSMutableArray array];
        if ([command[@"axes"] isKindOfClass:NSArray.class]) for (id pair in command[@"axes"]) {
            if (![pair isKindOfClass:NSArray.class] || [pair count] != 2) continue;
            int index = [pair[0] intValue]; float value = [pair[1] floatValue];
            if (index >= 0 && index <= 5 && isfinite(value) && value >= -1 && value <= 1)
                [axes addObject:@[@(index), @(value)]];
        }
        PresentedFrames before = frame_sample();
        NSDictionary *statisticsBefore = mast_statistics_snapshot();
        NSDictionary *graphicsBefore = mast_graphics_snapshot();
        double begun = CACurrentMediaTime();
        pthread_mutex_lock(&presented_lock);
        benchmark_began = begun; benchmark_count = benchmark_dropped = 0; benchmark_active = YES;
        pthread_mutex_unlock(&presented_lock);
        if (usage >= 4 && usage <= 0xe7) mast_ios_key(usage, 1, 0, character, 0);
        if (command[@"axis"]) [MastFrontend axis:[command[@"axis"] intValue] value:[command[@"value"] floatValue]];
        for (NSArray *pair in axes) [MastFrontend axis:[pair[0] intValue] value:[pair[1] floatValue]];
        dispatch_after(dispatch_time(DISPATCH_TIME_NOW, (int64_t)(seconds * NSEC_PER_SEC)), dispatch_get_main_queue(), ^{
            if (usage >= 4 && usage <= 0xe7) mast_ios_key(usage, 0, 0, character, 0);
            if (command[@"axis"]) [MastFrontend axis:[command[@"axis"] intValue] value:0];
            for (NSArray *pair in axes) [MastFrontend axis:[pair[0] intValue] value:0];
            PresentedFrames after = frame_sample();
            double ended = CACurrentMediaTime();
            pthread_mutex_lock(&presented_lock);
            benchmark_active = NO;
            MastFrameTiming timing = mast_frame_timing(benchmark_times, benchmark_count);
            unsigned captured = benchmark_count, dropped = benchmark_dropped;
            pthread_mutex_unlock(&presented_lock);
            NSDictionary *statisticsAfter = mast_statistics_snapshot();
            NSDictionary *graphicsAfter = mast_graphics_snapshot();
            answer[@"statisticsBefore"] = statisticsBefore;
            answer[@"statisticsAfter"] = statisticsAfter;
            answer[@"graphicsBefore"] = graphicsBefore;
            answer[@"graphicsAfter"] = graphicsAfter;
            id cpuBefore = statisticsBefore[@"processCPUSeconds"], cpuAfter = statisticsAfter[@"processCPUSeconds"];
            if ([cpuBefore isKindOfClass:NSNumber.class] && [cpuAfter isKindOfClass:NSNumber.class])
                answer[@"cpuCoreEquivalents"] = @(fmax(0, [cpuAfter doubleValue] - [cpuBefore doubleValue]) / (ended - begun));
            answer[@"frameTiming"] = @{@"intervals": @(timing.intervals), @"medianMs": @(timing.medianMs),
                @"p95Ms": @(timing.p95Ms), @"p99Ms": @(timing.p99Ms), @"maximumMs": @(timing.maximumMs),
                @"over33ms": @(timing.over33ms), @"over50ms": @(timing.over50ms), @"fps": @(timing.fps),
                @"capturedPresentations": @(captured), @"droppedSamples": @(dropped), @"duplicateTimestamps": @(timing.duplicates)};
            NSDictionary *fgBefore = graphicsBefore[@"frameGeneration"], *fgAfter = graphicsAfter[@"frameGeneration"];
            double real = [fgAfter[@"realPresentedFrames"] doubleValue] - [fgBefore[@"realPresentedFrames"] doubleValue];
            double generated = [fgAfter[@"generatedPresentedFrames"] doubleValue] - [fgBefore[@"generatedPresentedFrames"] doubleValue];
            if (real > 0 && generated >= 0) {
                answer[@"renderedFPS"] = @(real / (ended - begun));
                answer[@"generatedFPS"] = @(generated / (ended - begun));
                answer[@"renderedFPSSource"] = @"Presented temporal drawable tags";
            } else if (![fgAfter[@"requested"] boolValue]) {
                answer[@"renderedFPS"] = @(timing.fps);
                answer[@"generatedFPS"] = @0;
                answer[@"renderedFPSSource"] = @"Physical presentations, frame generation disabled";
            }
            double elapsed = after.time - before.time;
            answer[@"presentedFrames"] = @(after.count - before.count);
            answer[@"presentedSeconds"] = @(elapsed);
            answer[@"wallSeconds"] = @(CACurrentMediaTime() - begun);
            answer[@"fps"] = @(elapsed > 0 ? (after.count - before.count) / elapsed : 0);
            answer[@"source"] = @"CAMetalDrawable.addPresentedHandler / presentedTime";
            answer[@"keyUsage"] = @(usage);
            answer[@"axes"] = axes;
            done();
        });
    } else if ([action isEqualToString:@"key"]) {
        int usage = [command[@"usage"] intValue];
        uint16_t character = (uint16_t)[command[@"character"] unsignedIntValue];
        if (usage < 4 || usage > 0xe7) return;
        mast_ios_key(usage, 1, 0, character, 0);
        dispatch_after(dispatch_time(DISPATCH_TIME_NOW, (int64_t)(hold * NSEC_PER_SEC)), dispatch_get_main_queue(), ^{
            mast_ios_key(usage, 0, 0, character, 0); done();
        });
    } else if ([action isEqualToString:@"tap"]) {
        double x = [command[@"x"] doubleValue], y = [command[@"y"] doubleValue];
        mast_ios_pointer(0, 1, x, y);
        mast_ios_pointer(1, 1, x, y);
        dispatch_after(dispatch_time(DISPATCH_TIME_NOW, (int64_t)(hold * NSEC_PER_SEC)), dispatch_get_main_queue(), ^{
            mast_ios_pointer(2, 1, x, y); done();
        });
    } else if ([action isEqualToString:@"wheel"]) {
        mast_ios_pointer(0, 1, [command[@"x"] doubleValue], [command[@"y"] doubleValue]);
        mast_ios_mouse_wheel([command[@"right"] intValue], [command[@"up"] intValue]);
        done();
    } else if ([action isEqualToString:@"hideKeyboard"]) {
        _keyboard = NO;
        [self reloadInputViews];
        [self resignFirstResponder];
        done();
    }
}
- (void)testInputTimer:(NSTimer *)timer {
    // Keep the local test channel responsive while a SwiftUI sheet is open.
    // The actual input remains on the main thread.
    [self testInputAtTime:CACurrentMediaTime()];
}
- (void)showFPS:(CADisplayLink *)link {
    if ((!getenv("MAST_IOS_TEST_TOKEN") && !running) || link.timestamp - _fps_checked < 1) return;
    _fps_checked = link.timestamp;
    PresentedFrames sample = frame_sample();
    if (!_fps) {
        _fps = [[UILabel alloc] initWithFrame:CGRectMake(12, 16, 230, 36)];
        _fps.backgroundColor = [UIColor colorWithWhite:0 alpha:0.75];
        _fps.textColor = UIColor.whiteColor;
        _fps.font = [UIFont monospacedDigitSystemFontOfSize:18 weight:UIFontWeightSemibold];
        _fps.layer.zPosition = 950;
        [self addSubview:_fps];
    }
    double seconds = sample.time - _fps_before.time;
    if (_fps_before.time > 0 && seconds > 0) {
        double fps = (sample.count - _fps_before.count) / seconds;
        shell_fps = fps;
        _fps.text = [NSString stringWithFormat:@"  %.1f FPS · Metal", fps];
        say("Mast Metal FPS: %llu frames / %.6f s = %.3f\n", (unsigned long long)(sample.count - _fps_before.count), seconds, fps);
    }
    _fps.hidden = shell_ready || !shell_show_fps;
    _fps_before = sample;
}
#endif
- (void)refresh:(CADisplayLink *)link {
#ifdef MAST_APPLE_SDK
    [self showFPS:link];
    double native_left, native_top;
    double native_scale = scale_of(&native_left, &native_top);
    mast_native_services_layout(native_left, native_top, native_scale);
    static CFTimeInterval display_checked;
    if (link.timestamp - display_checked >= 1) {
        display_checked = link.timestamp;
        mast_graphics_update_screen(self.window.screen);
        frontend_refresh_policy();
    }
#endif
    BOOL shown = mast_ios_windows() > 0;
    if (!shown && _times++ % 10 == 0) show_text();
    [self ask];
#ifdef MAST_APPLE_SDK
    CAFrameRateRange range = graphics_display_link.preferredFrameRateRange;
    host_link_observed_hz = mast_graphics_link_rate(link.timestamp, link.targetTimestamp, (int)(range.maximum ?: REFRESHES), (int)(range.preferred ?: REFRESHES));
    mast_graphics_note_display_rate(host_link_observed_hz);
    mast_ios_refreshed(mach_absolute_time(), host_link_observed_hz);
#else
    mast_ios_refreshed(mach_absolute_time(), REFRESHES);
#endif
    watch_mouse();
    changing();
    mast_ios_layers(place_layer);
    show_pointer();
    changed();
    if (shown != playing) {
        playing = shown;
        self.hidden = !shown;
        if (shown) [self becomeFirstResponder];
        [controller setNeedsUpdateOfPrefersPointerLocked];
        [controller setNeedsStatusBarAppearanceUpdate];
        [controller setNeedsUpdateOfHomeIndicatorAutoHidden];
        [controller setNeedsUpdateOfSupportedInterfaceOrientations];
        [controller setNeedsUpdateOfScreenEdgesDeferringSystemGestures];
        [controller.view setNeedsLayout];
    }
    if (_wait && !--_wait) [self press];
    int width, height;
    const uint32_t *pixels = shown ? mast_ios_frame(&width, &height) : 0;
    if (pixels) {
        CGImageRef image = image_of(pixels, width, height, kCGImageAlphaNoneSkipFirst);
        if (image) self.layer.contents = CFBridgingRelease(image);
    }
}
// A message box of the program's.
- (void)ask {
    MastQuestion q;
    int number = mast_ios_question(&q);
    if (number == _question) return;
    if (_box) [_box dismissViewControllerAnimated:NO completion:nil];
    _box = nil;
    _question = number;
    if (!number) return;
    _box = [UIAlertController alertControllerWithTitle:[NSString stringWithCharacters:q.title length:(NSUInteger)q.title_length]
                                               message:[NSString stringWithCharacters:q.text length:(NSUInteger)q.text_length] preferredStyle:UIAlertControllerStyleAlert];
    for (int i = 0; i < q.buttons; i++)
        [_box addAction:[UIAlertAction actionWithTitle:[NSString stringWithUTF8String:q.names[i]] style:0 handler:^(UIAlertAction *a) { mast_ios_answer(number, i); }]];
    [controller presentViewController:_box animated:NO completion:nil];
}

// Touch is the mouse: one finger is its left button, and two are the right one, so the first waits a little for a second.
- (void)take:(UITouch *)touch {
    CGPoint p = [touch locationInView:self];
    double left, top, scale = scale_of(&left, &top);
    if (scale <= 0) return;
    _x = (p.x - left) / scale;
    _y = (p.y - top) / scale;
}
- (void)press {
    _wait = 0;
    _held = YES;
    mast_ios_pointer(1, _button, _x, _y);
}
- (void)touchesBegan:(NSSet<UITouch *> *)touches withEvent:(UIEvent *)event {
    UITouch *touch = touches.anyObject;
    if (_held) return;
    // A mouse that the system kept.
    if (touch.type == UITouchTypeIndirectPointer) {
        [self take:touch];
        _button = event.buttonMask & UIEventButtonMaskSecondary ? 2 : 1;
        [self press];
        return;
    }
    if (!_wait) [self take:touch];
    _button = _wait || touches.count > 1 ? 2 : 1;
    if (_button == 2) [self press];
    else _wait = 6;
}
- (void)touchesMoved:(NSSet<UITouch *> *)touches withEvent:(UIEvent *)event {
    if (_button == 2) return;
    double x = _x, y = _y;
    [self take:touches.anyObject];
    if (_wait) {
        // It has gone far enough to be one finger that draws, from where it was put down.
        double to_x = _x, to_y = _y;
        _x = x;
        _y = y;
        if ((to_x - x) * (to_x - x) + (to_y - y) * (to_y - y) < 36) return;
        [self press];
        _x = to_x;
        _y = to_y;
    }
    if (_held) mast_ios_pointer(0, _button, _x, _y);
}
- (void)touchesEnded:(NSSet<UITouch *> *)touches withEvent:(UIEvent *)event {
    if (_wait) [self press];
    if (_held) mast_ios_pointer(2, _button, _x, _y);
    _held = NO;
}
- (void)touchesCancelled:(NSSet<UITouch *> *)touches withEvent:(UIEvent *)event { [self touchesEnded:touches withEvent:event]; }

// Keys, of a keyboard that is attached and of the one on the screen, which shows only while it is asked for.
- (BOOL)canBecomeFirstResponder { return YES; }
- (id)inputView {
    if (!_none) _none = [[UIView alloc] initWithFrame:CGRectMake(0, 0, 0, 0)];
    return _keyboard ? nil : _none;
}
- (void)toggle {
    _keyboard = !_keyboard;
    [self reloadInputViews];
    [self becomeFirstResponder];
}
- (BOOL)hasText { return YES; }
- (void)insertText:(NSString *)more {
#ifdef MAST_APPLE_SDK
    if (more.length > 1 && ![active_settings[@"kind"] isEqualToString:@"game"]) { [MastFrontend typeText:more]; return; }
#endif
    for (NSUInteger i = 0; i < more.length; i++) mast_ios_type([more characterAtIndex:i]);
}
- (void)deleteBackward { mast_ios_type(8); }
- (UITextAutocorrectionType)autocorrectionType { return 1; } // none, and none of the next two
- (UITextAutocapitalizationType)autocapitalizationType { return 0; }
- (UITextSpellCheckingType)spellCheckingType { return 1; }
- (void)keys:(NSSet<UIPress *> *)presses down:(BOOL)pressed {
    for (UIPress *press in presses) {
        UIKey *key = press.key;
        if (!key) continue;
        NSInteger held = key.modifierFlags;
        int modifiers = (held & UIKeyModifierShift ? 1 : 0) | (held & UIKeyModifierControl ? 2 : 0) | (held & UIKeyModifierAlternate ? 4 : 0);
        // For keys such as the arrows there is a name in place of a character: "UIKeyInputUpArrow".
        mast_ios_key((int)key.keyCode, pressed, 0, key.characters.length == 1 ? [key.characters characterAtIndex:0] : 0, modifiers);
    }
}
- (void)pressesBegan:(NSSet<UIPress *> *)presses withEvent:(UIPressesEvent *)event { [self keys:presses down:YES]; }
- (void)pressesEnded:(NSSet<UIPress *> *)presses withEvent:(UIPressesEvent *)event { [self keys:presses down:NO]; }
- (void)pressesCancelled:(NSSet<UIPress *> *)presses withEvent:(UIPressesEvent *)event { [self keys:presses down:NO]; }
@end

// The menu: the programs, who translates them, and a controller on the screen, which the system draws.

static UIScrollView *menu;
static GCVirtualController *pad;
enum { WHO, PAD, AGAIN,
#ifdef MAST_APPLE_SDK
       DISPLAY,
#endif
       FIRST }; // the lines of the menu, and then the programs
@interface Menu : NSObject
@end
@implementation Menu
- (void)chosen:(UIButton *)line {
    if (line.tag >= FIRST) {
        NSUInteger which = (NSUInteger)(line.tag - FIRST);
        if (running || which >= programs.count) return;
        running = YES;
#ifdef MAST_APPLE_SDK
        launch_cancelled = NO;
        active_program = launch_request[@"profile"] ?: programs[which];
        frontend_apply(active_program);
#endif
        pthread_t thread;
        void *program = (void *)CFBridgingRetain(programs[which]);
        if (pthread_create(&thread, 0, run, program)) { running = NO; CFRelease(program); }
        else pthread_detach(thread);
    } else if (line.tag == WHO) {
        giver = (giver + 1) % GIVERS;
#ifdef MAST_APPLE_SDK
        [NSUserDefaults.standardUserDefaults setInteger:giver forKey:@"executionMode"];
#endif
    }
#ifdef MAST_APPLE_SDK
    else if (line.tag == DISPLAY) {
        display_preset = !display_preset;
        [NSUserDefaults.standardUserDefaults setInteger:display_preset forKey:@"displayPreset"];
        across = display_preset ? 1280 : 960;
        down = display_preset ? 720 : 540;
        mast_ios_screen(across, down);
    }
#endif
    else if (line.tag == PAD && pad) {
        [pad disconnect];
        pad = nil;
    } else if (line.tag == PAD) {
        GCVirtualControllerConfiguration *how = [[GCVirtualControllerConfiguration alloc] init];
        NSMutableSet *parts = [NSMutableSet set];
        NSString *const all[] = {GCInputLeftThumbstick, GCInputRightThumbstick, GCInputButtonA, GCInputButtonB, GCInputButtonX, GCInputButtonY,
                                 GCInputLeftShoulder, GCInputRightShoulder, GCInputLeftTrigger, GCInputRightTrigger};
        for (size_t i = 0; i < sizeof all / sizeof *all; i++) [parts addObject:all[i]];
        how.elements = parts;
        pad = [[GCVirtualController alloc] initWithConfiguration:how];
        [pad connectWithReplyHandler:^(NSError *error) { if (error) say("The system has no controller for the screen: %s\n", error.localizedDescription.UTF8String); }];
    }
    show_menu();
}
@end
static void show_menu(void) {
    static Menu *target;
    if (!target) target = [[Menu alloc] init];
    [menu removeFromSuperview];
    menu = nil;
#ifdef MAST_APPLE_SDK
    if (!running && microphone_session) {
        microphone_session = NO;
        mast_ios_microphone(0);
        [AVAudioSession.sharedInstance setCategory:AVAudioSessionCategoryPlayback error:NULL];
    }
    if (shell_ready) { text.hidden = YES; if (!running) mast_frontend_pad_enable(0); return; }
#endif
    UIView *back = controller.view;
    CGSize all = back.bounds.size;
    UIEdgeInsets in = back.safeAreaInsets;
    // The text has the whole view while a program runs, and else what the menu leaves.
    double usable = all.width - in.left - in.right;
    double wide = usable < 540 ? usable - 32 : 500, top = in.top + 130;
    text.frame = CGRectMake(in.left + 16, in.top, all.width - in.left - in.right - 32, running ? all.height - in.top - in.bottom : 125);
    text.autoresizingMask = UIViewAutoresizingFlexibleWidth | (running ? UIViewAutoresizingFlexibleHeight : 0);
    if (running) return;
    look();
    menu = [[UIScrollView alloc] initWithFrame:CGRectMake((all.width - wide) / 2, top, wide, all.height - top - in.bottom)];
    menu.autoresizingMask = UIViewAutoresizingFlexibleLeftMargin | UIViewAutoresizingFlexibleRightMargin | UIViewAutoresizingFlexibleHeight;
    menu.backgroundColor = UIColor.blackColor;
    menu.contentSize = (CGSize){wide, 60 * (double)(FIRST + programs.count) + 100};
    for (NSUInteger i = 0; i < FIRST + programs.count; i++) {
        UIButton *line = [UIButton buttonWithType:0];
        line.frame = CGRectMake(0, 60 * (double)i, wide, 50);
        line.backgroundColor = [UIColor colorWithWhite:i < FIRST ? 0.15 : 0.3 alpha:1];
        line.tag = (NSInteger)i;
        [line setTitle:i == WHO ? givers[giver] : i == PAD ? (pad ? @"A controller on the screen: on" : @"A controller on the screen: off") : i == AGAIN ? @"Look for programs again" :
#ifdef MAST_APPLE_SDK
              i == DISPLAY ? displays[display_preset] :
#endif
              programs[i - FIRST]
              forState:0];
#ifdef MAST_APPLE_SDK
        if (i == DISPLAY) [line setTitle:displays[display_preset] forState:0];
        if (i == WHO) [line setTitle:(@[@"JIT avec StikDebug", @"JIT avec le débogueur du Mac", @"Interprétation — lente, sans JIT"])[giver] forState:0];
        if (i == PAD) [line setTitle:pad ? @"Manette tactile : activée" : @"Manette tactile : désactivée" forState:0];
        if (i == AGAIN) [line setTitle:@"Actualiser les programmes" forState:0];
        line.titleLabel.numberOfLines = 2;
        line.titleLabel.textAlignment = NSTextAlignmentCenter;
        line.accessibilityIdentifier = i == WHO ? @"executionMode" : i == PAD ? @"virtualController" : i == AGAIN ? @"refreshPrograms" : i == DISPLAY ? @"displayPreset" : @"windowsProgram";
#endif
        [line addTarget:target action:@selector(chosen:) forControlEvents:UIControlEventTouchUpInside];
        [menu addSubview:line];
    }
#ifdef MAST_APPLE_SDK
    UILabel *hint = [[UILabel alloc] initWithFrame:CGRectMake(0, 60 * (FIRST + programs.count), wide, 90)];
    hint.text = programs.count ? @"Version expérimentale. La présence d’un jeu ne garantit pas sa compatibilité." : @"Ajoutez le dossier complet d’un programme dans Fichiers → Sur mon iPhone → Mast iOS → Programs.";
    hint.textColor = UIColor.secondaryLabelColor;
    hint.numberOfLines = 0;
    hint.textAlignment = NSTextAlignmentCenter;
    hint.font = [UIFont systemFontOfSize:14];
    [menu addSubview:hint];
#endif
    [back addSubview:menu];
}

#ifdef MAST_APPLE_SDK
#include "Frontend.inc"
#endif

#ifdef MAST_APPLE_SDK
@interface MastTouchWindow : UIWindow
@end
@implementation MastTouchWindow
- (void)sendEvent:(UIEvent *)event { [super sendEvent:event]; MastObserveTouchEvent((__bridge void *)event); }
@end
#endif
@interface SceneDelegate : UIResponder <UIWindowSceneDelegate>
@property (nonatomic, strong) UIWindow *window;
@end
@implementation SceneDelegate
- (void)sceneDidEnterBackground:(UIScene *)scene { front_leave(1000); }
- (void)sceneWillEnterForeground:(UIScene *)scene {
    front_return();
    // ios/audio/device.m listens to this: the system may stop the sound and not say when it can go on.
    [NSNotificationCenter.defaultCenter postNotificationName:@"MastIsBack" object:nil];
}
- (void)scene:(UIWindowScene *)scene willConnectToSession:(id)session options:(id)options {
#ifdef MAST_APPLE_SDK
    static const MastLayerKind kind = {make_layer, configure_layer, keep_layer, let_layer_go, gpu_number, mast_graphics_display};
    mast_graphics_update_screen(((UIWindowScene *)scene).screen);
#else
    static const MastLayerKind kind = {make_layer, configure_layer, keep_layer, let_layer_go, gpu_number, 0};
#endif
#ifdef MAST_APPLE_SDK
    self.window = [[MastTouchWindow alloc] initWithWindowScene:scene];
#else
    self.window = [[UIWindow alloc] initWithWindowScene:scene];
#endif
#ifdef MAST_APPLE_SDK
    self.window.overrideUserInterfaceStyle = UIUserInterfaceStyleDark;
    shell_console_mode = [NSUserDefaults.standardUserDefaults boolForKey:@"mast.consoleMode"];
#endif
    controller = [[Controller alloc] init];
    self.window.rootViewController = controller;
    [self.window makeKeyAndVisible];
    UIView *back = controller.view;
    back.backgroundColor = UIColor.blackColor;
    UIEdgeInsets in = self.window.safeAreaInsets;
    CGRect all = back.bounds;
    all.origin.x += in.left;
    all.origin.y += in.top;
    all.size.width -= in.left + in.right;
    all.size.height -= in.top + in.bottom;
    // The screen lies on its side for programs, and a phone's is given as a larger one, as their windows need.
    double longer = all.size.width > all.size.height ? all.size.width : all.size.height, shorter = all.size.width + all.size.height - longer;
    double more = shorter < 640 ? 640 / shorter : 1;
    across = (int)(longer * more);
    down = (int)(shorter * more);
    mast_ios_screen(across, down);
    mast_ios_layer_kind(&kind);
    mind_the_front();

    text = [[UITextView alloc] initWithFrame:all]; // show_menu places it
    text.backgroundColor = UIColor.blackColor;
    text.textColor = UIColor.whiteColor;
    text.font = [UIFont monospacedSystemFontOfSize:13 weight:0];
    text.editable = NO;
    [back addSubview:text];

    Desktop *screen = [[Desktop alloc] initWithFrame:all];
    desktop = screen;
    screen.autoresizingMask = UIViewAutoresizingFlexibleWidth | UIViewAutoresizingFlexibleHeight;
    screen.backgroundColor = UIColor.blackColor;
    screen.contentMode = UIViewContentModeScaleAspectFit;
    screen.multipleTouchEnabled = YES;
    screen.clipsToBounds = YES;
    screen.hidden = YES;
    screen.layer.magnificationFilter = @"nearest";
    [back addSubview:screen];
#ifdef MAST_APPLE_SDK
    mast_native_services_install(controller, screen);
    mini_player_host = [[MastMiniPlayerHost alloc] initWithContent:screen parent:back];
#endif
    UIButton *keyboard = [UIButton buttonWithType:0];
    keyboard.frame = CGRectMake(all.size.width - 110, all.size.height - 40, 100, 36);
    keyboard.autoresizingMask = UIViewAutoresizingFlexibleLeftMargin | UIViewAutoresizingFlexibleTopMargin;
    keyboard.backgroundColor = [UIColor colorWithWhite:0.2 alpha:0.6];
    [keyboard setTitle:@"Keyboard" forState:0];
    [keyboard addTarget:screen action:@selector(toggle) forControlEvents:UIControlEventTouchUpInside];
    keyboard.layer.zPosition = 900; // above the layers of bridges
    [screen addSubview:keyboard];
#ifdef MAST_APPLE_SDK
    keyboard.hidden = YES;
#endif

    CADisplayLink *link = [CADisplayLink displayLinkWithTarget:screen selector:@selector(refresh:)];
    link.preferredFramesPerSecond = REFRESHES;
#ifdef MAST_APPLE_SDK
    graphics_display_link = link;
#endif
    [link addToRunLoop:NSRunLoop.mainRunLoop forMode:NSRunLoopCommonModes];
#ifdef MAST_APPLE_SDK
    if (getenv("MAST_IOS_TEST_TOKEN")) {
        NSTimer *testTimer = [NSTimer timerWithTimeInterval:0.1 target:screen selector:@selector(testInputTimer:) userInfo:nil repeats:YES];
        [NSRunLoop.mainRunLoop addTimer:testTimer forMode:NSRunLoopCommonModes];
    }
#endif
    UIApplication.sharedApplication.idleTimerDisabled = YES;
#ifdef MAST_APPLE_SDK
    say("Mast iOS — iPhone et Duo\nEssai local du moteur Mast. Sans débogueur, le code Windows est interprété.\n\n");
#else
    say("Mast. Put each program's folder into this app's folder Programs with the Files app.\n\n");
#endif
    show_menu();
#ifdef MAST_APPLE_SDK
    shell_controller = CFBridgingRelease(MastCreateLibraryController());
    [controller addChildViewController:shell_controller];
    shell_controller.view.frame = back.bounds;
    shell_controller.view.autoresizingMask = UIViewAutoresizingFlexibleWidth | UIViewAutoresizingFlexibleHeight;
    shell_controller.view.backgroundColor = UIColor.clearColor;
    [back addSubview:shell_controller.view];
    [shell_controller didMoveToParentViewController:controller];
    shell_ready = YES;
    show_menu();
    frontend_watch_controllers();
    const char *test_program = getenv("MAST_IOS_TEST_PROGRAM");
    if (getenv("MAST_IOS_HEAP_PROBE")) {
        probe_heaps("before-game");
        dispatch_after(dispatch_time(DISPATCH_TIME_NOW, 45 * NSEC_PER_SEC), dispatch_get_main_queue(), ^{ probe_heaps("after-startup"); });
    }
    if (test_program && !getenv("MAST_IOS_TEST_NO_AUTOSTART")) {
        NSString *requested = [NSString stringWithUTF8String:test_program];
        dispatch_after(dispatch_time(DISPATCH_TIME_NOW, NSEC_PER_SEC), dispatch_get_main_queue(), ^{
            NSUInteger index = [programs indexOfObject:requested];
            if (index == NSNotFound) { say("Test program not found: %s\n", requested.UTF8String); return; }
            UIButton *choice = [UIButton buttonWithType:0];
            choice.tag = FIRST + (NSInteger)index;
            [[[Menu alloc] init] chosen:choice];
        });
    }
#endif
}
@end

@interface AppDelegate : UIResponder <UIApplicationDelegate>
@end
@implementation AppDelegate
- (BOOL)application:(UIApplication *)application didFinishLaunchingWithOptions:(NSDictionary *)options { return YES; }
@end

int main(int count, char **arguments) {
    @autoreleasepool {
#ifdef MAST_APPLE_SDK
        [NSUserDefaults.standardUserDefaults registerDefaults:@{@"executionMode": @(NOBODY), @"displayPreset": @0}];
        giver = (int)[NSUserDefaults.standardUserDefaults integerForKey:@"executionMode"];
        if (giver < 0 || giver >= GIVERS) giver = NOBODY;
        display_preset = [NSUserDefaults.standardUserDefaults integerForKey:@"displayPreset"] == 1;
        const char *test_resolution = getenv("MAST_IOS_TEST_RESOLUTION");
        if (test_resolution) display_preset = !strcmp(test_resolution, "720p");
        const char *test_mode = getenv("MAST_IOS_TEST_MODE");
        if (test_mode) giver = !strcmp(test_mode, "jit") ? COMPUTER : NOBODY;
#endif
        NSString *documents = [NSHomeDirectory() stringByAppendingPathComponent:@"Documents"];
        folder = [documents stringByAppendingPathComponent:@"Programs"];
        programs = [NSMutableArray arrayWithCapacity:16];
        mkdir(documents.fileSystemRepresentation, 0700);
        mkdir(folder.fileSystemRepresentation, 0700);
        mkdir([documents stringByAppendingPathComponent:@"Windows"].fileSystemRepresentation, 0700);
        if (getenv("MAST_IOS_TEST_TOKEN") && getenv("MULLION_D3D12_DUMP_FRAMES")) {
            NSString *captures = [documents stringByAppendingPathComponent:@"FrameCaptures"];
            mkdir(captures.fileSystemRepresentation, 0700);
            setenv("MULLION_LOG_PATH", captures.fileSystemRepresentation, 1);
        }
        // Retain five process logs, including crashes, rather than replacing
        // the only previous log after a second relaunch.
        for (int i = 4; i >= 1; i--) {
            NSString *old = i == 1 ? @"mast-before.txt" : [NSString stringWithFormat:@"mast-before-%d.txt", i];
            NSString *next = [NSString stringWithFormat:@"mast-before-%d.txt", i + 1];
            rename([documents stringByAppendingPathComponent:old].fileSystemRepresentation,
                   [documents stringByAppendingPathComponent:next].fileSystemRepresentation);
        }
        const char *told = [documents stringByAppendingPathComponent:@"mast.txt"].fileSystemRepresentation;
        rename(told, [documents stringByAppendingPathComponent:@"mast-before.txt"].fileSystemRepresentation);
        int file = open(told, O_RDWR | O_CREAT | O_TRUNC | O_APPEND | O_CLOEXEC, 0600);
        if (file >= 0) {
            dup2(file, 1);
            dup2(file, 2);
            close(file);
        }
        NSSetUncaughtExceptionHandler(why_it_stops);
        return UIApplicationMain(count, arguments, nil, @"AppDelegate");
    }
}
