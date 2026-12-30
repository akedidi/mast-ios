// SPDX-License-Identifier: AGPL-3.0-only
// Persistent authentication key for Mast's own translated-code cache. Uses the
// app's iOS Keychain access group, never a plaintext or temporary fallback.
// Apple documentation: SecItemCopyMatching, SecItemAdd, SecRandomCopyBytes,
// kSecUseAuthenticationUIFail and kSecAttrAccessibleAfterFirstUnlockThisDeviceOnly.
#include <Security/Security.h>
#include <stdint.h>
#include <string.h>

#ifndef MAST_IOS_CACHE_KEY_SERVICE
#define MAST_IOS_CACHE_KEY_SERVICE "fr.aniskedidi.mastios.translation-cache"
#endif

static void erase(uint8_t *bytes, size_t size) {
    volatile uint8_t *p = bytes;
    while (size--) *p++ = 0;
}

static _Thread_local int64_t quiet;
int64_t mast_keychain_quiet(int64_t on) {
    int64_t previous = quiet;
    quiet = !!on;
    return previous;
}

static CFMutableDictionaryRef query(void) {
    CFMutableDictionaryRef q = CFDictionaryCreateMutable(NULL, 0,
        &kCFTypeDictionaryKeyCallBacks, &kCFTypeDictionaryValueCallBacks);
    if (!q) return NULL;
    CFDictionarySetValue(q, kSecClass, kSecClassGenericPassword);
    CFDictionarySetValue(q, kSecAttrService, CFSTR(MAST_IOS_CACHE_KEY_SERVICE));
    CFDictionarySetValue(q, kSecAttrAccount, CFSTR("cache-integrity-v1"));
    CFDictionarySetValue(q, kSecAttrSynchronizable, kCFBooleanFalse);
    // Runtime worker threads must never show a Keychain authentication dialog.
    CFDictionarySetValue(q, kSecUseAuthenticationUI, kSecUseAuthenticationUIFail);
    return q;
}

static OSStatus read_key(CFMutableDictionaryRef q, uint8_t *key) {
    CFTypeRef value = NULL;
    CFDictionarySetValue(q, kSecReturnData, kCFBooleanTrue);
    CFDictionarySetValue(q, kSecMatchLimit, kSecMatchLimitOne);
    OSStatus status = SecItemCopyMatching(q, &value);
    if (status == errSecSuccess) {
        if (!value || CFGetTypeID(value) != CFDataGetTypeID() || CFDataGetLength(value) != 32)
            status = errSecDecode;
        else memcpy(key, CFDataGetBytePtr(value), 32);
    }
    if (value) CFRelease(value);
    CFDictionaryRemoveValue(q, kSecReturnData);
    CFDictionaryRemoveValue(q, kSecMatchLimit);
    return status;
}

// Same contract as host/confine.c: 1 supplies 32 bytes, -1 refuses the cache.
// Duplicate creation is a normal race between the app's runtime copies.
int64_t mast_own_key(uint8_t *key) {
    if (!key) return -1;
    memset(key, 0, 32);
    CFMutableDictionaryRef q = query();
    if (!q) return -1;
    OSStatus status = read_key(q, key);
    if (status == errSecItemNotFound) {
        uint8_t candidate[32];
        status = SecRandomCopyBytes(kSecRandomDefault, sizeof candidate, candidate);
        if (status == errSecSuccess) {
            CFDataRef data = CFDataCreate(NULL, candidate, sizeof candidate);
            if (data) {
                CFDictionarySetValue(q, kSecValueData, data);
                CFDictionarySetValue(q, kSecAttrAccessible, kSecAttrAccessibleAfterFirstUnlockThisDeviceOnly);
                status = SecItemAdd(q, NULL);
                CFDictionaryRemoveValue(q, kSecValueData);
                CFDictionaryRemoveValue(q, kSecAttrAccessible);
                CFRelease(data);
                if (status == errSecSuccess || status == errSecDuplicateItem) status = read_key(q, key);
            } else status = errSecAllocate;
        }
        erase(candidate, sizeof candidate);
    }
    CFRelease(q);
    if (status == errSecSuccess) return 1;
    erase(key, 32);
    return -1;
}
