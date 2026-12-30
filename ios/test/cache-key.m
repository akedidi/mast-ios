// SPDX-License-Identifier: AGPL-3.0-only
#import <UIKit/UIKit.h>
#import <Security/Security.h>
#import <CommonCrypto/CommonDigest.h>
#include <pthread.h>
#include <string.h>

int64_t mast_own_key(uint8_t *key);
int64_t mast_keychain_quiet(int64_t on);
const char *exercise_translation_cache(void);
static NSString *const service = @"fr.aniskedidi.mast.component-tests.translation-cache";

static NSDictionary *identity(void) {
    return @{(__bridge id)kSecClass:(__bridge id)kSecClassGenericPassword,
        (__bridge id)kSecAttrService:service,
        (__bridge id)kSecAttrAccount:@"cache-integrity-v1",
        (__bridge id)kSecAttrSynchronizable:@NO};
}
static NSData *fingerprint(const uint8_t *key) {
    uint8_t hash[CC_SHA256_DIGEST_LENGTH];
    CC_SHA256(key, 32, hash);
    return [NSData dataWithBytes:hash length:sizeof hash];
}
static void *quiet_worker(void *context) {
    int *ok = context;
    *ok = mast_keychain_quiet(1) == 0 && mast_keychain_quiet(0) == 1;
    return NULL;
}
static NSString *exercise(void) {
    uint8_t key[32] = {0}, again[32] = {0};
    if (mast_own_key(NULL) != -1) return @"null pointer accepted";
    if (mast_own_key(key) != 1) return @"Keychain initial read failed";
    if (mast_own_key(again) != 1 || memcmp(key, again, 32)) return @"Keychain key changed between calls";
    NSUserDefaults *saved = NSUserDefaults.standardUserDefaults;
    NSData *previous = [saved dataForKey:@"cache-key-fingerprint"];
    if (previous && ![previous isEqual:fingerprint(key)]) return @"Keychain key changed across launches";
    if (mast_keychain_quiet(1) != 0 || mast_keychain_quiet(1) != 1 || mast_keychain_quiet(0) != 1)
        return @"quiet state restoration failed";
    int threadOK = 0;
    pthread_t worker;
    mast_keychain_quiet(1);
    if (pthread_create(&worker, NULL, quiet_worker, &threadOK)) return @"quiet worker did not start";
    pthread_join(worker, NULL);
    if (!threadOK || mast_keychain_quiet(0) != 1) return @"quiet state was shared between threads";

    // Malformed persistent items must refuse the cache, rather than silently
    // replace the key or authenticate old cache entries with a new value.
    NSData *bad = [NSData dataWithBytes:"short" length:5];
    OSStatus status = SecItemUpdate((__bridge CFDictionaryRef)identity(),
        (__bridge CFDictionaryRef)@{(__bridge id)kSecValueData:bad});
    if (status != errSecSuccess) return @"malformed fixture update failed";
    memset(again, 0xa5, 32);
    if (mast_own_key(again) != -1) return @"malformed key accepted";
    uint8_t zero[32] = {0};
    if (memcmp(again, zero, 32)) return @"failure retained key bytes";
    if (SecItemDelete((__bridge CFDictionaryRef)identity()) != errSecSuccess) return @"fixture cleanup failed";

    // All contenders must read the winner's key after simultaneous creation.
    uint8_t storage[16][32];
    uint8_t (*values)[32] = storage;
    int64_t statuses[16];
    int64_t *results = statuses;
    dispatch_apply(16, dispatch_get_global_queue(QOS_CLASS_USER_INITIATED, 0), ^(size_t i) {
        results[i] = mast_own_key(values[i]);
    });
    for (int i = 0; i < 16; i++)
        if (results[i] != 1 || memcmp(values[0], values[i], 32)) return @"concurrent creation disagreed";
    [saved setObject:fingerprint(values[0]) forKey:@"cache-key-fingerprint"];
    [saved synchronize];
    const char *cache_error = exercise_translation_cache();
    return cache_error ? [NSString stringWithUTF8String:cache_error] : nil;
}
@interface CacheKeyTests : UIResponder <UIApplicationDelegate, UIWindowSceneDelegate>
@property(nonatomic,strong) UIWindow *window;
@end
@implementation CacheKeyTests
- (void)scene:(UIScene *)scene willConnectToSession:(UISceneSession *)session options:(UISceneConnectionOptions *)options {
    self.window = [[UIWindow alloc] initWithWindowScene:(UIWindowScene *)scene];
    self.window.rootViewController = [UIViewController new];
    [self.window makeKeyAndVisible];
}
- (BOOL)application:(UIApplication *)app didFinishLaunchingWithOptions:(NSDictionary *)options {
    dispatch_async(dispatch_get_global_queue(QOS_CLASS_USER_INITIATED, 0), ^{
        NSString *error = exercise();
        NSUserDefaults *saved = NSUserDefaults.standardUserDefaults;
        NSInteger launches = [saved integerForKey:@"verified-launches"] + (error ? 0 : 1);
        if (!error) { [saved setInteger:launches forKey:@"verified-launches"]; [saved synchronize]; }
        NSDictionary *result = @{ @"passed":@(!error), @"verifiedLaunches":@(launches), @"error":error ?: @"",
            @"scope":@"Real iOS Keychain: repeat read, relaunch persistence, concurrent creation, malformed item rejection, thread-local quiet mode; original translation pack/unpack and quota on temporary files. No Windows runtime or persistent JIT cache execution claim." };
        NSData *data = [NSJSONSerialization dataWithJSONObject:result options:NSJSONWritingPrettyPrinted error:NULL];
        [data writeToFile:[NSHomeDirectory() stringByAppendingPathComponent:@"Documents/result.json"] atomically:YES];
    });
    return YES;
}
@end
int main(int argc, char **argv) {
    @autoreleasepool { return UIApplicationMain(argc, argv, nil, NSStringFromClass(CacheKeyTests.class)); }
}
