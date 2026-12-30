// SPDX-License-Identifier: AGPL-3.0-only
#import <Foundation/Foundation.h>
#include <fcntl.h>
#include <unistd.h>
#include <string.h>
static NSString *fixtureHome;
static NSString *StoreFixtureHome(void) { return fixtureHome; }
#define NSHomeDirectory StoreFixtureHome
#import "../upstream/mast/ios/app/StorePaths.h"
#undef NSHomeDirectory
int main(void) { @autoreleasepool {
    NSFileManager *fm = NSFileManager.defaultManager;
    fixtureHome = [NSTemporaryDirectory() stringByAppendingPathComponent:[@"mast-native-store-" stringByAppendingString:NSUUID.UUID.UUIDString]];
    NSString *documents = [fixtureHome stringByAppendingPathComponent:@"Documents"], *root = [documents stringByAppendingPathComponent:@"Containers/fixture"];
    [fm createDirectoryAtPath:[root stringByAppendingPathComponent:@"Games/Game"] withIntermediateDirectories:YES attributes:nil error:nil];
    [fm createDirectoryAtPath:[documents stringByAppendingPathComponent:@"Windows"] withIntermediateDirectories:YES attributes:nil error:nil];
    [@"program" writeToFile:[root stringByAppendingPathComponent:@"Games/Game/Game.exe"] atomically:YES encoding:NSUTF8StringEncoding error:nil];
    NSCAssert(frontend_environment_id(@"legacy") && frontend_environment_id(@"abc-123"), @"Valid identifiers refused");
    NSCAssert(!frontend_environment_id(@"../bad") && !frontend_environment_id(@"a/b") && !frontend_environment_id(@"a.b"), @"Bad identifier accepted");
    NSCAssert([frontend_container_root(@"fixture") isEqual:root], @"Wrong environment");
    NSCAssert(frontend_container_root(@"missing") == nil, @"Missing environment accepted");
    NSCAssert([frontend_program_path(@"@container/fixture/Games/Game/Game.exe") isEqual:[root stringByAppendingPathComponent:@"Games/Game/Game.exe"]], @"Bad program path");
    for (NSString *path in @[@"@windows/../bad.exe",@"@container/fixture/../bad.exe",@"@container/../bad.exe",@"/outside.exe",@"file\\evil.exe",@"@unknown/foo.exe"]) NSCAssert(frontend_program_path(path) == nil, @"Escaped boundary: %@",path);
    NSString *outside = [fixtureHome stringByAppendingPathComponent:@"outside"];
    [fm createDirectoryAtPath:outside withIntermediateDirectories:YES attributes:nil error:nil];
    [@"outside" writeToFile:[outside stringByAppendingPathComponent:@"evil.exe"] atomically:YES encoding:NSUTF8StringEncoding error:nil];
    [fm createSymbolicLinkAtPath:[root stringByAppendingPathComponent:@"Escape"] withDestinationPath:outside error:nil];
    NSCAssert(frontend_program_path(@"@container/fixture/Escape/evil.exe") == nil, @"Followed an escaping program link");
    [fm createSymbolicLinkAtPath:[documents stringByAppendingPathComponent:@"Containers/escaped"] withDestinationPath:outside error:nil];
    NSCAssert(frontend_container_root(@"escaped") == nil, @"Followed an escaping environment link");
    [fm removeItemAtPath:fixtureHome error:nil];
    puts("PASS: native environment and executable boundary, missing roots, traversal and symlink escape rejection");
} return 0; }
