// SPDX-License-Identifier: AGPL-3.0-only
#import <Foundation/Foundation.h>
#include <fcntl.h>
#include <unistd.h>
#include <string.h>
static NSString *fixtureHome;
static NSString *StoreFixtureHome(void) { return fixtureHome; }
#define NSHomeDirectory StoreFixtureHome
#import "../../app/StorePaths.h"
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
    NSString *game = [documents stringByAppendingPathComponent:@"Programs/Game"];
    NSString *tool = [game stringByAppendingPathComponent:@"Tools/Tool.exe"];
    [fm createDirectoryAtPath:tool.stringByDeletingLastPathComponent withIntermediateDirectories:YES attributes:nil error:nil];
    [@"program" writeToFile:tool atomically:YES encoding:NSUTF8StringEncoding error:nil];
    NSCAssert([frontend_game_folder(@"Game", tool) isEqual:game.stringByResolvingSymlinksInPath], @"Imported game root rejected");
    NSCAssert(frontend_game_folder(@"../Windows", tool) == nil && frontend_game_folder(@"Game", [root stringByAppendingPathComponent:@"Games/Game/Game.exe"]) == nil, @"Unrelated roots cannot share a drive");
    [fm createSymbolicLinkAtPath:[documents stringByAppendingPathComponent:@"Programs/escape"] withDestinationPath:outside error:nil];
    NSCAssert(frontend_game_folder(@"escape", [outside stringByAppendingPathComponent:@"evil.exe"]) == nil, @"Game folder escaped the Programs root");
    NSString *choices = [fixtureHome stringByAppendingPathComponent:@"Library/Application Support/Mast/LauncherChoices/fixture/choices.conf"];
    [fm createDirectoryAtPath:choices.stringByDeletingLastPathComponent withIntermediateDirectories:YES attributes:nil error:nil];
    [@"choices 1\n" writeToFile:choices atomically:YES encoding:NSUTF8StringEncoding error:nil];
    NSString *msi = [root stringByAppendingPathComponent:@"Setup.msi"];
    const unsigned char compound[] = {0xd0,0xcf,0x11,0xe0,0xa1,0xb1,0x1a,0xe1};
    [[NSData dataWithBytes:compound length:sizeof compound] writeToFile:msi atomically:YES];
    NSCAssert(frontend_is_msi(msi.fileSystemRepresentation) && !frontend_is_msi(choices.fileSystemRepresentation), @"MSI boundary detection");
    NSCAssert(frontend_choices_file(choices), @"Valid choices file rejected");
    NSCAssert(!frontend_choices_file(outside) && !frontend_choices_file(@42), @"Invalid choices file accepted");
    NSString *link = [choices.stringByDeletingLastPathComponent stringByAppendingPathComponent:@"link.conf"];
    [fm createSymbolicLinkAtPath:link withDestinationPath:[outside stringByAppendingPathComponent:@"evil.exe"] error:nil];
    NSCAssert(!frontend_choices_file(link), @"Escaping choices link accepted");
    setenv("MAST_CHOICES", "caller-original", 1);
    frontend_apply_choices(choices);
    NSCAssert(!strcmp(getenv("MAST_CHOICES"), choices.UTF8String), @"Child choices path not applied");
    frontend_apply_choices(nil);
    NSCAssert(!strcmp(getenv("MAST_CHOICES"), "caller-original"), @"Caller choices not restored");
    [fm removeItemAtPath:fixtureHome error:nil];
    puts("PASS: native environment and executable boundary, missing roots, traversal and symlink escape rejection; native child choices validation and caller environment restoration");
} return 0; }
