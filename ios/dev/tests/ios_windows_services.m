// SPDX-License-Identifier: AGPL-3.0-only
// Real iOS runtime + Windows probe. Native inspection drives test-only actions.
#import "ios/app/NativeServices.m"
#include "ios/ios.h"
#include "ios/jit.h"
#include <fcntl.h>
static NSString *documents;
static int phase;
static BOOL clicked,picker,withNetwork,withFolders;
static NSString *gameFolder;
static void step(void);
static void observe(void) {
    if(phase==1 && !clicked) for(MastNativeSession *s in active_sessions()) for(NSNumber *window in s.windows) {
        voice_event(s,window.unsignedLongLongValue,1|((atomic_fetch_add(&voice_requests,1)+1)<<8),0,0);
        for(NSArray *elements in s.voice.allValues) for(MastNativeElement *e in elements)
            if([e.accessibilityLabel containsString:@"Native accessibility action"]){clicked=[e accessibilityActivate];return;}
    }
    if(phase==2 && !picker) {
        UIViewController *top=presenter.presentedViewController;
        if([top isKindOfClass:UIDocumentPickerViewController.class]) {
            picker=YES;UIDocumentPickerViewController *view=(id)top;
            [view.delegate documentPickerWasCancelled:view];[view dismissViewControllerAnimated:NO completion:nil];
        }
    }
}
static void step(void) {
    int index=phase; NSString *base=NSBundle.mainBundle.bundlePath;
    dispatch_async(dispatch_get_global_queue(QOS_CLASS_USER_INITIATED,0), ^{
        NSString *container=[documents stringByAppendingPathComponent:@"Windows"];
        int firstFolder = 4 + withNetwork;
        BOOL folderTest = withFolders && index >= firstFolder;
        BOOL isolated = folderTest && index != firstFolder;
        NSString *program = folderTest ? [gameFolder stringByAppendingPathComponent:@"Tools/folder-probe.exe"] :
            [container stringByAppendingPathComponent:index==4?@"socket-tables.exe":index==3?@"webview.exe":@"probe.exe"];
        const char *args[]={isolated?"--isolated":index==1?"voice":"picker"};int status=-1;
        int error=mast_ios_run_in_folder(container.fileSystemRepresentation,
            [base stringByAppendingPathComponent:@"MastResources"].fileSystemRepresentation,program.fileSystemRepresentation,
            folderTest && !isolated ? gameFolder.fileSystemRepresentation : NULL,(index==1 || index==2 || isolated)?1:0,args,&status);
        dispatch_async(dispatch_get_main_queue(), ^{
            NSString *report=[documents stringByAppendingPathComponent:@"results.json"];
            NSMutableArray *results=[[NSArray arrayWithContentsOfFile:[documents stringByAppendingPathComponent:@"results.plist"]] mutableCopy]?:[NSMutableArray new];
            NSUInteger pages=0;
            if(index==0) {
                NSString *path=[container stringByAppendingPathComponent:@"service-probe.pdf"];
                CGPDFDocumentRef pdf=CGPDFDocumentCreateWithURL((__bridge CFURLRef)[NSURL fileURLWithPath:path]);
                if(pdf){pages=CGPDFDocumentGetNumberOfPages(pdf);CGPDFDocumentRelease(pdf);}
            }
            [results addObject:@{@"pdfPages":@(pages),@"phase":@(index),@"runtimeError":@(error),@"exitStatus":@(status),@"accessibilityActivated":@(clicked),@"pickerCancelled":@(picker)}];
            [results writeToFile:[documents stringByAppendingPathComponent:@"results.plist"] atomically:YES];
            [[NSJSONSerialization dataWithJSONObject:results options:NSJSONWritingPrettyPrinted error:nil] writeToFile:report atomically:YES];
            phase++;if(phase<4+withNetwork+2*withFolders) [NSTimer scheduledTimerWithTimeInterval:.2 repeats:NO block:^(NSTimer *t){step();}];
        });
    });
}
@interface WindowsServicesTests:UIResponder<UIApplicationDelegate,UIWindowSceneDelegate>
@property(nonatomic,strong)UIWindow *window;
@end
@implementation WindowsServicesTests
- (UISceneConfiguration *)application:(UIApplication *)a configurationForConnectingSceneSession:(UISceneSession *)s options:(UISceneConnectionOptions *)o {UISceneConfiguration *c=[[UISceneConfiguration alloc]initWithName:@"Default" sessionRole:s.role];c.delegateClass=self.class;return c;}
- (void)scene:(UIScene *)scene willConnectToSession:(UISceneSession *)session options:(UISceneConnectionOptions *)options {
    self.window=[[UIWindow alloc]initWithWindowScene:(UIWindowScene *)scene];UIViewController *host=[UIViewController new];self.window.rootViewController=host;[self.window makeKeyAndVisible];
    mast_native_services_install(host,host.view);mast_ios_screen(640,480);mast_ios_translate(0);
    documents=NSSearchPathForDirectoriesInDomains(NSDocumentDirectory,NSUserDomainMask,YES).firstObject;
    NSString *container=[documents stringByAppendingPathComponent:@"Windows"];[NSFileManager.defaultManager createDirectoryAtPath:container withIntermediateDirectories:YES attributes:nil error:nil];
    withNetwork = [NSProcessInfo.processInfo.arguments containsObject:@"--with-network"];
    if (withNetwork) {
        NSString *networkProbe = [container stringByAppendingPathComponent:@"socket-tables.exe"];
        [NSFileManager.defaultManager removeItemAtPath:networkProbe error:nil];
        [NSFileManager.defaultManager copyItemAtPath:[NSBundle.mainBundle pathForResource:@"socket-tables" ofType:@"exe"]
                                              toPath:networkProbe error:nil];
    }
    withFolders = [NSProcessInfo.processInfo.arguments containsObject:@"--with-folders"];
    if (withFolders) {
        NSFileManager *files = NSFileManager.defaultManager;
        gameFolder = [documents stringByAppendingPathComponent:@"MastFolderFixture"];
        NSString *nested = [gameFolder stringByAppendingPathComponent:@"Tools/Nested"];
        [files createDirectoryAtPath:nested withIntermediateDirectories:YES attributes:nil error:nil];
        [@"D" writeToFile:[gameFolder stringByAppendingPathComponent:@"shared.txt"] atomically:YES encoding:NSUTF8StringEncoding error:nil];
        NSString *binary = [NSBundle.mainBundle pathForResource:@"folder-probe" ofType:@"exe"];
        for (NSString *path in @[@"Tools/folder-probe.exe", @"Tools/Nested/folder-child.exe"]) {
            NSString *target = [gameFolder stringByAppendingPathComponent:path];
            [files removeItemAtPath:target error:nil];
            [files copyItemAtPath:binary toPath:target error:nil];
        }
    }
    for(NSString *name in @[@"service-probe.pdf",@"voice-pressed.txt"])
        [NSFileManager.defaultManager removeItemAtPath:[container stringByAppendingPathComponent:name] error:nil];
    [NSFileManager.defaultManager removeItemAtPath:[container stringByAppendingPathComponent:@"probe.exe"] error:nil];
    [NSFileManager.defaultManager copyItemAtPath:[NSBundle.mainBundle.bundlePath stringByAppendingPathComponent:@"probe.exe"] toPath:[container stringByAppendingPathComponent:@"probe.exe"] error:nil];
    [NSFileManager.defaultManager removeItemAtPath:[container stringByAppendingPathComponent:@"webview.exe"] error:nil];
    [NSFileManager.defaultManager copyItemAtPath:[NSBundle.mainBundle.bundlePath stringByAppendingPathComponent:@"webview.exe"] toPath:[container stringByAppendingPathComponent:@"webview.exe"] error:nil];
    [NSFileManager.defaultManager removeItemAtPath:[documents stringByAppendingPathComponent:@"results.plist"] error:nil];
    [NSFileManager.defaultManager removeItemAtPath:[documents stringByAppendingPathComponent:@"results.json"] error:nil];
    NSString *log=[documents stringByAppendingPathComponent:@"windows.log"];int fd=open(log.fileSystemRepresentation,O_CREAT|O_TRUNC|O_WRONLY,0600);dup2(fd,1);dup2(fd,2);close(fd);
    [NSTimer scheduledTimerWithTimeInterval:.2 repeats:YES block:^(NSTimer *timer){observe();}];
    [NSTimer scheduledTimerWithTimeInterval:1 repeats:NO block:^(NSTimer *timer){step();}];
}
@end
int main(int argc,char **argv){@autoreleasepool{return UIApplicationMain(argc,argv,nil,NSStringFromClass(WindowsServicesTests.class));}}
