// Copyright 2026 MetalSharp
// SPDX-License-Identifier: AGPL-3.0-only

// The Mac's Security for the runtime: the trust in chains of certificates, keys of two parts, and AES-GCM; and TLS,
// which host/tls.c does. One call for all, by the numbers of runtime/src/secure.rt.
// Nothing here waits for a socket or the main thread. Asking for trust can take as long as the network does, so the
// runtime lets its lock go around it.

#include <CommonCrypto/CommonCrypto.h>
#include <Security/Security.h>
#include <arpa/inet.h>
#include <errno.h>
#include <fcntl.h>
#include <netdb.h>
#include <poll.h>
#include <pthread.h>
#include <stdatomic.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <sys/socket.h>
#include <time.h>
#include <unistd.h>
#include "issuers.h"
#include "microsoft-roots.h"
#include "tls.h"

#ifdef MAST_IOS
#include "ios/held.h"
#endif

#define P(x) ((void *)(uintptr_t)(x))
#define N(x) ((uint64_t)(uintptr_t)(x))

// Trust.

// `old`: a root that the Mac takes for no root, after `below` of its chain, see `join`.
typedef struct { SecTrustRef trust; uint64_t error; SecCertificateRef old; CFIndex below; } verdict;

// What a certificate's trust settings of the user 0 or the administrator 1 say: -1 that it isn't to be trusted, be it for one use, 1 that it
// is a root, 0 nothing. An empty list, or an entry without a result, means a trusted root.
static int setting(SecCertificateRef c, SecTrustSettingsDomain of) {
    CFArrayRef all = NULL;
    if (SecTrustSettingsCopyTrustSettings(c, of, &all)) return 0;
    CFIndex n = all ? CFArrayGetCount(all) : 0;
    int r = n == 0;
    for (CFIndex i = 0; i < n && r >= 0; i++) {
        CFNumberRef number = CFDictionaryGetValue(CFArrayGetValueAtIndex(all, i), kSecTrustSettingsResult);
        SInt32 result = kSecTrustSettingsResultTrustRoot;
        if (number) CFNumberGetValue(number, kCFNumberSInt32Type, &result);
        if (result == kSecTrustSettingsResultDeny) r = -1;
        else if (result == kSecTrustSettingsResultTrustRoot || result == kSecTrustSettingsResultTrustAsRoot) r = 1;
    }
    if (all) CFRelease(all);
    return r;
}
// The Mac's own roots. SecTrustCopyAnchorCertificates asks a service of macOS, and a program with a TLS of its own that gets no root
// trusts no server at all. So if it has none twice, they come from the file that macOS keeps them in, which has the same: of the
// certificates in there, those that name themselves as issuer. MAST_ROOTS is for tests: with "file" the service has none, with "late"
// there are none at all the first time. What went wrong is said, for a report.
static CFArrayRef roots_of_file(void) {
    int fd = open("/System/Library/Keychains/SystemRootCertificates.keychain", O_RDONLY | O_CLOEXEC);
    struct stat s;
    if (fd < 0) return NULL;
    size_t size = fstat(fd, &s) || s.st_size <= 0 || s.st_size > 64 << 20 ? 0 : (size_t)s.st_size;
    uint8_t *all = size ? malloc(size) : NULL;
    ssize_t got = all ? pread(fd, all, size, 0) : 0;
    close(fd);
    CFMutableArrayRef list = CFArrayCreateMutable(NULL, 0, &kCFTypeArrayCallBacks);
    // Each is there as it is: a sequence with a size of two bytes that starts with a sequence.
    for (size_t i = 0, n = got > 0 ? (size_t)got : 0; i + 5 < n; i++) {
        if (all[i] != 0x30 || all[i + 1] != 0x82 || all[i + 4] != 0x30) continue;
        size_t whole = 4 + ((size_t)all[i + 2] << 8 | all[i + 3]);
        if (whole > n - i) continue;
        CFDataRef d = CFDataCreate(NULL, all + i, (CFIndex)whole);
        SecCertificateRef c = SecCertificateCreateWithData(NULL, d);
        CFRelease(d);
        if (!c) continue;
        CFDataRef subject = SecCertificateCopyNormalizedSubjectSequence(c), issuer = SecCertificateCopyNormalizedIssuerSequence(c);
        if (subject && issuer && CFEqual(subject, issuer)) CFArrayAppendValue(list, c);
        if (subject) CFRelease(subject);
        if (issuer) CFRelease(issuer);
        CFRelease(c);
        i += whole - 1;
    }
    free(all);
    return list;
}
static OSStatus own_roots(CFArrayRef *out) {
    static atomic_int asked;
    const char *test = getenv("MAST_ROOTS");
    if (test && !strcmp(test, "late") && !atomic_fetch_add(&asked, 1)) { *out = NULL; return errSecNotAvailable; }
    OSStatus e = errSecNotAvailable;
    for (int i = 0; i < 2 && !(test && !strcmp(test, "file")); i++) {
        *out = NULL;
        e = SecTrustCopyAnchorCertificates(out);
        if (!e && *out && CFArrayGetCount(*out)) {
            if (getenv("MAST_WATCH")) fprintf(stderr, "mast: %ld root certificates of this Mac\n", (long)CFArrayGetCount(*out));
            return 0;
        }
        if (*out) CFRelease(*out);
    }
    *out = roots_of_file();
    long n = *out ? (long)CFArrayGetCount(*out) : 0;
    fprintf(stderr, "mast: macOS gave no root certificates (error %d), its file has %ld\n", (int)e, n);
    if (n) return 0;
    if (*out) CFRelease(*out);
    *out = NULL;
    return e ? e : errSecNotAvailable;
}
// The certificates that the Mac trusts as roots: its own 0, and those of the settings of the user 1 and the administrator 2. Those that
// somebody set to "Never Trust" are in none, though the Mac's functions list them: a program with a TLS of its own trusts what it gets.
OSStatus mast_trusted(uint64_t from, CFArrayRef *out) {
    CFArrayRef all = NULL;
    OSStatus e = from == 0 ? own_roots(&all) : SecTrustSettingsCopyCertificates((SecTrustSettingsDomain)(from - 1), &all);
    *out = NULL;
    if (e || !all) return e;
    // Most people have set nothing, and asking for each certificate takes long.
    CFArrayRef set[2] = { NULL, NULL };
    for (int k = 0; k < 2; k++) if (SecTrustSettingsCopyCertificates((SecTrustSettingsDomain)k, &set[k])) set[k] = NULL;
    CFMutableArrayRef good = CFArrayCreateMutable(NULL, 0, &kCFTypeArrayCallBacks);
    for (CFIndex i = 0; i < CFArrayGetCount(all); i++) {
        SecCertificateRef c = (SecCertificateRef)CFArrayGetValueAtIndex(all, i);
        int says[2] = { 0, 0 };
        for (int k = 0; k < 2; k++) if (set[k] && CFArrayContainsValue(set[k], CFRangeMake(0, CFArrayGetCount(set[k])), c)) says[k] = setting(c, (SecTrustSettingsDomain)k);
        if (says[0] >= 0 && says[1] >= 0 && (from == 0 || says[0] + says[1] > 0)) CFArrayAppendValue(good, c);
    }
    for (int k = 0; k < 2; k++) if (set[k]) CFRelease(set[k]);
    if (getenv("MAST_WATCH")) fprintf(stderr, "mast: %ld of %ld certificates are trusted (%s)\n", (long)CFArrayGetCount(good), (long)CFArrayGetCount(all), from == 0 ? "macOS" : from == 1 ? "the user's settings" : "the administrator's settings");
    CFRelease(all);
    *out = good;
    return 0;
}

// Certificates one after the other in memory: 8 bytes with the size, then the DER, up to the next multiple of 8.
static CFMutableArrayRef certificates(const uint8_t *at, uint64_t count) {
    CFMutableArrayRef list = CFArrayCreateMutable(NULL, 0, &kCFTypeArrayCallBacks);
    for (uint64_t i = 0; i < count; i++) {
        uint64_t size;
        memcpy(&size, at, 8);
        CFDataRef d = CFDataCreate(NULL, at + 8, (CFIndex)size);
        SecCertificateRef c = SecCertificateCreateWithData(NULL, d);
        CFRelease(d);
        if (c) { CFArrayAppendValue(list, c); CFRelease(c); }
        else if (i == 0) { CFRelease(list); return NULL; }
        at += 8 + ((size + 7) & ~7ull);
    }
    return list;
}
static void join(verdict *v, int trusted);
// Judges the first of the certificates with the help of the others. `how`: 1 for a TLS server, 2 for a signer of code,
// 0 for any use; 16 if it may ask the network; 32 if only the given roots count; 64 if it may not fetch issuers; from bit 32 on the time in seconds since 1970, or 0 for now.
// For host/signer.c: puts the certificates that a chain leaves out into it, from where they say they are.
void mast_complete(SecTrustRef *trust, CFMutableArrayRef list, SecPolicyRef policy) { complete(trust, list, policy); }
// Microsoft's own roots, for host/signer.c.
CFArrayRef mast_roots_of_windows(void) {
    CFMutableArrayRef list = CFArrayCreateMutable(NULL, 0, &kCFTypeArrayCallBacks);
    for (size_t i = 0; i < sizeof microsoft_roots / sizeof *microsoft_roots; i++) {
        CFDataRef d = CFDataCreate(NULL, microsoft_roots[i].at, microsoft_roots[i].size);
        SecCertificateRef c = SecCertificateCreateWithData(NULL, d);
        if (c) { CFArrayAppendValue(list, c); CFRelease(c); }
        CFRelease(d);
    }
    return list;
}
static verdict *judge(const uint8_t *at, uint64_t count, const char *host, uint64_t how, const uint8_t *roots, uint64_t root_count) {
    CFMutableArrayRef list = certificates(at, count);
    if (!list) return NULL;
    // Signatures leave Microsoft's roots out. They only help to build the chain here; `chains.rt` says which of them to trust.
    if ((how & 15) != 1) for (size_t i = 0; i < sizeof microsoft_roots / sizeof *microsoft_roots; i++) {
        CFDataRef d = CFDataCreate(NULL, microsoft_roots[i].at, microsoft_roots[i].size);
        SecCertificateRef c = SecCertificateCreateWithData(NULL, d);
        if (c) { CFArrayAppendValue(list, c); CFRelease(c); }
        CFRelease(d);
    }
    SecPolicyRef policy = NULL;
    if ((how & 15) == 1) {
        CFStringRef name = host && *host ? CFStringCreateWithCString(NULL, host, kCFStringEncodingUTF8) : NULL;
        policy = SecPolicyCreateSSL(true, name);
        if (name) CFRelease(name);
    } else if ((how & 15) == 2) policy = SecPolicyCreateWithProperties(kSecPolicyAppleCodeSigning, NULL);
    if (!policy) policy = SecPolicyCreateBasicX509();
    verdict *v = calloc(1, sizeof *v);
    OSStatus r = SecTrustCreateWithCertificates(list, policy, &v->trust);
    if (r) { CFRelease(list); CFRelease(policy); free(v); return NULL; }
    if ((how & 80) == 16) complete(&v->trust, list, policy);
    CFRelease(list);
    CFRelease(policy);
    int oldest = 0;
    if (root_count) {
        CFMutableArrayRef anchors = certificates(roots, root_count);
        uint64_t size;
        memcpy(&size, roots, 8);
        oldest = root_count == 1 && (how & 32) && size == sizeof root_3 && !memcmp(roots + 8, root_3, size);
        if (anchors) { SecTrustSetAnchorCertificates(v->trust, anchors); SecTrustSetAnchorCertificatesOnly(v->trust, (how & 32) != 0); CFRelease(anchors); }
    }
    SecTrustSetNetworkFetchAllowed(v->trust, (how & 16) != 0);
    if (how >> 32) {
        CFDateRef when = CFDateCreate(NULL, (double)(how >> 32) - kCFAbsoluteTimeIntervalSince1970);
        SecTrustSetVerifyDate(v->trust, when);
        CFRelease(when);
    }
    CFErrorRef why = NULL;
    if (!SecTrustEvaluateWithError(v->trust, &why)) {
        v->error = why ? (uint32_t)CFErrorGetCode(why) : (uint32_t)errSecNotTrusted;
        if (!v->error) v->error = (uint32_t)errSecNotTrusted;
    }
    if (why) CFRelease(why);
    if (v->error && (how & 15) != 1) join(v, oldest);
    return v;
}
static uint64_t certificate(const verdict *v, uint64_t i, void *to, uint64_t room) {
    if (!v || !v->trust) return 0;
    CFArrayRef chain = SecTrustCopyCertificateChain(v->trust);
    if (!chain) return 0;
    uint64_t size = 0;
    int last = v->old && (CFIndex)i == v->below;
    if (last || (CFIndex)i < (v->old ? v->below : CFArrayGetCount(chain))) {
        CFDataRef d = SecCertificateCopyData(last ? v->old : (SecCertificateRef)CFArrayGetValueAtIndex(chain, (CFIndex)i));
        size = (uint64_t)CFDataGetLength(d);
        if (to && size <= room) memcpy(to, CFDataGetBytePtr(d), size);
        CFRelease(d);
    }
    CFRelease(chain);
    return size;
}

// Whether something else is wrong with a chain than its dates and what was revoked. The Mac's error names one thing alone, and a
// program that lets an old certificate pass must hear that nobody trusts its root either.
static uint64_t untrusted(SecTrustRef trust) {
    CFDictionaryRef result = SecTrustCopyResult(trust);
    CFTypeRef all = result ? CFDictionaryGetValue(result, CFSTR("TrustResultDetails")) : NULL;
    uint64_t r = !all || CFGetTypeID(all) != CFArrayGetTypeID();
    for (CFIndex i = 0; !r && i < CFArrayGetCount(all); i++) {
        CFDictionaryRef one = CFArrayGetValueAtIndex(all, i);
        CFIndex n = CFGetTypeID(one) == CFDictionaryGetTypeID() ? CFDictionaryGetCount(one) : 0;
        static const CFStringRef known[] = { CFSTR("StatusCodes"), CFSTR("TemporalValidity"), CFSTR("Revocation"), CFSTR("RevocationResponseRequired") };
        for (size_t k = 0; k < sizeof known / sizeof *known && n; k++) n -= CFDictionaryContainsKey(one, known[k]);
        r = n != 0;
    }
    if (result) CFRelease(result);
    return r;
}

// Microsoft Root Authority of 1997 has no basic constraints, and no identifier of its key, so that the Mac makes no chain with it.
// Whether a certificate is signed by it, sha1WithRSAEncryption or by its older number 1.3.14.3.2.29, is looked at here. If it is the one to trust, what it signed stands
// for it with the Mac, which judges all below.
static int signed_by(SecCertificateRef c, SecCertificateRef root) {
    CFDataRef a = SecCertificateCopyNormalizedIssuerSequence(c), b = SecCertificateCopyNormalizedSubjectSequence(root), d = SecCertificateCopyData(c);
    int good = a && b && CFEqual(a, b);
    const uint8_t *p = CFDataGetBytePtr(d);
    der all, body, kind, name, bits;
    good = good && next(p, p + CFDataGetLength(d), &all) && next(all.at, all.end, &body) && next(body.end, all.end, &kind) && next(kind.at, kind.end, &name)
        && (is(name, "\x2a\x86\x48\x86\xf7\x0d\x01\x01\x05", 9) || is(name, "\x2b\x0e\x03\x02\x1d", 5)) && next(kind.end, all.end, &bits) && bits.tag == 3 && bits.end - bits.at > 1;
    if (good) {
        SecKeyRef key = SecCertificateCopyKey(root);
        CFDataRef text = CFDataCreate(NULL, body.start, body.end - body.start), mark = CFDataCreate(NULL, bits.at + 1, bits.end - bits.at - 1);
        good = key && SecKeyVerifySignature(key, kSecKeyAlgorithmRSASignatureMessagePKCS1v15SHA1, text, mark, NULL);
        CFRelease(text);
        CFRelease(mark);
        if (key) CFRelease(key);
    }
    if (a) CFRelease(a);
    if (b) CFRelease(b);
    CFRelease(d);
    return good;
}
// The same for a chain of host/signer.c's, whose anchors it sets. Whether that root is above it.
int mast_below_oldest(SecTrustRef trust) {
    CFArrayRef chain = SecTrustCopyCertificateChain(trust);
    CFIndex n = chain ? CFArrayGetCount(chain) : 0;
    CFDataRef d = CFDataCreate(NULL, root_3, sizeof root_3);
    SecCertificateRef root = SecCertificateCreateWithData(NULL, d);
    CFRelease(d);
    int good = 0;
    // The first is the signer's own, which is never what stands for the root.
    if (n > 1 && root) {
        SecCertificateRef top = (SecCertificateRef)CFArrayGetValueAtIndex(chain, n - 1);
        if (!CFEqual(top, root) && signed_by(top, root)) {
            CFArrayRef one = CFArrayCreate(NULL, (const void **)&top, 1, &kCFTypeArrayCallBacks);
            SecTrustSetAnchorCertificates(trust, one);
            SecTrustSetAnchorCertificatesOnly(trust, true);
            CFRelease(one);
            good = 1;
        }
    }
    if (root) CFRelease(root);
    if (chain) CFRelease(chain);
    return good;
}
static void join(verdict *v, int trusted) {
    CFArrayRef chain = SecTrustCopyCertificateChain(v->trust);
    CFIndex n = chain ? CFArrayGetCount(chain) : 0;
    CFDataRef d = CFDataCreate(NULL, root_3, sizeof root_3);
    SecCertificateRef root = SecCertificateCreateWithData(NULL, d);
    CFRelease(d);
    if (n > 1 && root && CFEqual(CFArrayGetValueAtIndex(chain, n - 1), root)) n--;
    if (n && root) {
        SecCertificateRef top = (SecCertificateRef)CFArrayGetValueAtIndex(chain, n - 1);
        if (!CFEqual(top, root) && signed_by(top, root)) {
            v->old = (SecCertificateRef)CFRetain(root);
            v->below = n;
            if (trusted) {
                CFArrayRef one = CFArrayCreate(NULL, (const void **)&top, 1, &kCFTypeArrayCallBacks);
                SecTrustSetAnchorCertificates(v->trust, one);
                SecTrustSetAnchorCertificatesOnly(v->trust, true);
                CFRelease(one);
                CFErrorRef why = NULL;
                v->error = 0;
                if (!SecTrustEvaluateWithError(v->trust, &why)) { v->error = why ? (uint32_t)CFErrorGetCode(why) : 0; if (!v->error) v->error = (uint32_t)errSecNotTrusted; }
                if (why) CFRelease(why);
            }
        }
    }
    if (root) CFRelease(root);
    if (chain) CFRelease(chain);
}
// Keys. Their bytes: for RSA the PKCS #1 key, for a curve X9.63's point and, for a private key, its number after it.

static CFMutableDictionaryRef key_facts(uint64_t kind, uint64_t bits) {
    CFMutableDictionaryRef d = CFDictionaryCreateMutable(NULL, 0, &kCFTypeDictionaryKeyCallBacks, &kCFTypeDictionaryValueCallBacks);
    int32_t b = (int32_t)bits;
    CFNumberRef n = CFNumberCreate(NULL, kCFNumberSInt32Type, &b);
    CFDictionarySetValue(d, kSecAttrKeyType, kind & 2 ? kSecAttrKeyTypeECSECPrimeRandom : kSecAttrKeyTypeRSA);
    CFDictionarySetValue(d, kSecAttrKeyClass, kind & 1 ? kSecAttrKeyClassPrivate : kSecAttrKeyClassPublic);
    CFDictionarySetValue(d, kSecAttrKeySizeInBits, n);
    CFRelease(n);
    return d;
}
// How a digest is signed: the hash (0 none, 2 SHA-1, 3 SHA-256, 4 SHA-384, 5 SHA-512), and 16 for PSS, 32 for a curve
// with the two numbers side by side, 48 for a curve in DER.
static SecKeyAlgorithm signing(uint64_t how) {
    switch (how) {
    case 0: return kSecKeyAlgorithmRSASignatureDigestPKCS1v15Raw;
    case 2: return kSecKeyAlgorithmRSASignatureDigestPKCS1v15SHA1;
    case 3: return kSecKeyAlgorithmRSASignatureDigestPKCS1v15SHA256;
    case 4: return kSecKeyAlgorithmRSASignatureDigestPKCS1v15SHA384;
    case 5: return kSecKeyAlgorithmRSASignatureDigestPKCS1v15SHA512;
    case 16 + 2: return kSecKeyAlgorithmRSASignatureDigestPSSSHA1;
    case 16 + 3: return kSecKeyAlgorithmRSASignatureDigestPSSSHA256;
    case 16 + 4: return kSecKeyAlgorithmRSASignatureDigestPSSSHA384;
    case 16 + 5: return kSecKeyAlgorithmRSASignatureDigestPSSSHA512;
    case 32: return kSecKeyAlgorithmECDSASignatureDigestRFC4754;
    case 48: return kSecKeyAlgorithmECDSASignatureDigestX962;
    }
    return NULL;
}
// How RSA encrypts: 0 as it is, 1 PKCS #1, or 16 and a hash for OAEP.
static SecKeyAlgorithm encrypting(uint64_t how) {
    switch (how) {
    case 0: return kSecKeyAlgorithmRSAEncryptionRaw;
    case 1: return kSecKeyAlgorithmRSAEncryptionPKCS1;
    case 16 + 2: return kSecKeyAlgorithmRSAEncryptionOAEPSHA1;
    case 16 + 3: return kSecKeyAlgorithmRSAEncryptionOAEPSHA256;
    case 16 + 4: return kSecKeyAlgorithmRSAEncryptionOAEPSHA384;
    case 16 + 5: return kSecKeyAlgorithmRSAEncryptionOAEPSHA512;
    }
    return NULL;
}
// Gives the bytes of `d` and lets go of it: its size, and the bytes if they fit.
static uint64_t give(CFDataRef d, void *to, uint64_t room) {
    if (!d) return 0;
    uint64_t size = (uint64_t)CFDataGetLength(d);
    if (to && size <= room) memcpy(to, CFDataGetBytePtr(d), size);
    CFRelease(d);
    return size;
}
static CFDataRef bytes(uint64_t at, uint64_t size) { return CFDataCreateWithBytesNoCopy(NULL, P(at), (CFIndex)size, kCFAllocatorNull); }

// AES-GCM, from NIST SP 800-38D: the counter's stream by CommonCrypto's AES, and the hash of the field of 2^128 here.

typedef struct { uint64_t high, low; } block;
static block load(const uint8_t *p, size_t n) {
    uint8_t b[16] = { 0 };
    memcpy(b, p, n < 16 ? n : 16);
    block r = { 0, 0 };
    for (int i = 0; i < 8; i++) { r.high = r.high << 8 | b[i]; r.low = r.low << 8 | b[8 + i]; }
    return r;
}
// The product with each of the 16 values of four bits, Shoup's tables.
static void prepare(block h, block t[16]) {
    t[0].high = t[0].low = 0;
    t[8] = h;
    for (int i = 4; i; i >>= 1) {
        block v = t[2 * i];
        uint64_t carry = v.low & 1;
        v.low = v.high << 63 | v.low >> 1;
        v.high = v.high >> 1 ^ (carry ? 0xE100000000000000ull : 0);
        t[i] = v;
    }
    for (int i = 2; i < 16; i <<= 1) for (int j = 1; j < i; j++) { t[i + j].high = t[i].high ^ t[j].high; t[i + j].low = t[i].low ^ t[j].low; }
}
static block times(block x, const block t[16]) {
    static const uint16_t last[16] = { 0, 0x1C20, 0x3840, 0x2460, 0x7080, 0x6CA0, 0x48C0, 0x54E0, 0xE100, 0xFD20, 0xD940, 0xC560, 0x9180, 0x8DA0, 0xA9C0, 0xB5E0 };
    block z = { 0, 0 };
    for (int i = 0; i < 32; i++) {
        uint64_t nibble = (i < 16 ? x.low >> 4 * i : x.high >> 4 * (i - 16)) & 15;
        if (i) {
            uint64_t rest = z.low & 15;
            z.low = z.high << 60 | z.low >> 4;
            z.high = z.high >> 4 ^ (uint64_t)last[rest] << 48;
        }
        z.high ^= t[nibble].high;
        z.low ^= t[nibble].low;
    }
    return z;
}
static block absorb(block y, const uint8_t *p, size_t n, const block t[16]) {
    for (size_t i = 0; i < n; i += 16) { block b = load(p + i, n - i); y.high ^= b.high; y.low ^= b.low; y = times(y, t); }
    return y;
}
static void put(block b, uint8_t *p) { for (int i = 7; i >= 0; i--) { p[i] = (uint8_t)b.high; p[8 + i] = (uint8_t)b.low; b.high >>= 8; b.low >>= 8; } }

typedef struct { uint64_t key, key_size, nonce, nonce_size, extra, extra_size, from, size, to, tag, tag_size, open; } gcm_call;
// Encrypts and writes the tag, or if `open` checks the tag first and then decrypts: 0, 1 for a wrong tag, 2 for a wrong size.
static uint64_t gcm(const gcm_call *c) {
    CCCryptorRef aes;
    if (c->nonce_size == 0 || CCCryptorCreate(kCCEncrypt, kCCAlgorithmAES, kCCOptionECBMode, P(c->key), c->key_size, NULL, &aes)) return 2;
    uint8_t zero[16] = { 0 }, first[16] = { 0 }, mask[16], tag[16];
    size_t moved;
    CCCryptorUpdate(aes, zero, 16, tag, 16, &moved);
    block t[16];
    prepare(load(tag, 16), t);
    const uint8_t *nonce = P(c->nonce);
    if (c->nonce_size == 12) { memcpy(first, nonce, 12); first[15] = 1; }
    else {
        block y = absorb((block){ 0, 0 }, nonce, c->nonce_size, t);
        y.low ^= 8 * c->nonce_size;
        put(times(y, t), first);
    }
    CCCryptorUpdate(aes, first, 16, mask, 16, &moved);
    const uint8_t *from = P(c->from);
    uint8_t *to = P(c->to);
    block y = absorb((block){ 0, 0 }, P(c->extra), c->extra_size, t);
    uint32_t counter = (uint32_t)first[12] << 24 | first[13] << 16 | first[14] << 8 | first[15];
    if (c->open) y = absorb(y, from, c->size, t);
    uint64_t wrong = 0;
    if (c->open) {
        block z = { y.high ^ 8 * c->extra_size, y.low ^ 8 * c->size };
        put(times(z, t), tag);
        const uint8_t *given = P(c->tag);
        uint8_t differs = 0;
        for (uint64_t i = 0; i < c->tag_size && i < 16; i++) differs |= given[i] ^ tag[i] ^ mask[i];
        wrong = differs != 0;
    }
    for (uint64_t at = 0; at < c->size && !wrong;) {
        uint8_t counters[1024], stream[1024];
        size_t n = c->size - at < sizeof stream ? c->size - at : sizeof stream, whole = (n + 15) & ~(size_t)15;
        for (size_t i = 0; i < whole; i += 16) {
            counter++;
            memcpy(counters + i, first, 12);
            counters[i + 12] = (uint8_t)(counter >> 24); counters[i + 13] = (uint8_t)(counter >> 16);
            counters[i + 14] = (uint8_t)(counter >> 8); counters[i + 15] = (uint8_t)counter;
        }
        CCCryptorUpdate(aes, counters, whole, stream, sizeof stream, &moved);
        for (size_t i = 0; i < n; i++) to[at + i] = from[at + i] ^ stream[i];
        at += n;
    }
    CCCryptorRelease(aes);
    if (!c->open) {
        y = absorb(y, to, c->size, t);
        block z = { y.high ^ 8 * c->extra_size, y.low ^ 8 * c->size };
        put(times(z, t), tag);
        for (uint64_t i = 0; i < c->tag_size && i < 16; i++) ((uint8_t *)P(c->tag))[i] = tag[i] ^ mask[i];
    }
    return wrong;
}

typedef struct { uint64_t password, password_size, salt, salt_size, hash, rounds, to, size; } derive_call;

/// A digest whose data comes in pieces. The state is the caller's, of 384 bytes, which has room for each kind of the Mac's, and a
/// copy of it goes on by itself. The kinds are the runtime's: MD5, SHA1, SHA256, SHA384 and SHA512 from 1.
_Static_assert(sizeof(CCHmacContext) <= 384 && sizeof(CC_SHA512_CTX) <= 384, "HASH_STATE in secure.rt");
static void hash_begin(uint64_t kind, uint64_t keyed, void *state, const void *key, size_t size) {
    static const CCHmacAlgorithm keys[] = { 0, kCCHmacAlgMD5, kCCHmacAlgSHA1, kCCHmacAlgSHA256, kCCHmacAlgSHA384, kCCHmacAlgSHA512 };
    if (kind < 1 || kind > 5) return;
    if (keyed) { CCHmacInit(state, keys[kind], key ? key : "", size); return; }
#pragma clang diagnostic push
#pragma clang diagnostic ignored "-Wdeprecated-declarations"
    switch (kind) {
    case 1: CC_MD5_Init(state); break;
    case 2: CC_SHA1_Init(state); break;
    case 3: CC_SHA256_Init(state); break;
    case 4: CC_SHA384_Init(state); break;
    case 5: CC_SHA512_Init(state); break;
    }
}
static void hash_more(uint64_t kind, uint64_t keyed, void *state, const void *data, uint64_t size) {
    if (keyed) { CCHmacUpdate(state, data, size); return; }
    while (size) {
        CC_LONG n = size > 1u << 30 ? 1u << 30 : (CC_LONG)size;
        switch (kind) {
        case 1: CC_MD5_Update(state, data, n); break;
        case 2: CC_SHA1_Update(state, data, n); break;
        case 3: CC_SHA256_Update(state, data, n); break;
        case 4: CC_SHA384_Update(state, data, n); break;
        case 5: CC_SHA512_Update(state, data, n); break;
        }
        data = (const char *)data + n;
        size -= n;
    }
}
static void hash_end(uint64_t kind, uint64_t keyed, void *state, void *to) {
    if (kind < 1 || kind > 5) return;
    if (keyed) { CCHmacFinal(state, to); return; }
    switch (kind) {
    case 1: CC_MD5_Final(to, state); break;
    case 2: CC_SHA1_Final(to, state); break;
    case 3: CC_SHA256_Final(to, state); break;
    case 4: CC_SHA384_Final(to, state); break;
    case 5: CC_SHA512_Final(to, state); break;
    }
#pragma clang diagnostic pop
}

uint64_t mast_secure(uint64_t what, uint64_t a, uint64_t b, uint64_t c, uint64_t d, uint64_t e, uint64_t f) {
    if (what < 13) return mast_tls(what, a, b, c, d, e, f);
    verdict *v = P(a);
    SecKeyRef key = P(a);
    switch (what) {
    case 20: return N(judge(P(a), b, P(c), d, P(e), f));
    case 21: return v->error;
    case 22: return certificate(v, b, P(c), d);
    case 23: CFRelease(v->trust); if (v->old) CFRelease(v->old); free(v); return 0;
    case 24: return asked(v->trust, b);
    case 25: return untrusted(v->trust);
    // A key from its bytes: 0 RSA, 2 a curve, and 1 for a private one; and the number of its bits.
    case 30: {
        CFDictionaryRef facts = key_facts(a, d);
        CFDataRef data = CFDataCreate(NULL, P(b), (CFIndex)c);
        SecKeyRef k = SecKeyCreateWithData(data, facts, NULL);
        CFRelease(data);
        CFRelease(facts);
        return N(k);
    }
    case 31: {
        CFMutableDictionaryRef facts = key_facts(a | 1, b);
        // The older CDSA provider can't make a key in the sandbox. Keep it in memory. ncrypt saves its own named keys.
        CFDictionarySetValue(facts, kSecAttrIsPermanent, kCFBooleanFalse);
        CFDictionarySetValue(facts, kSecUseDataProtectionKeychain, kCFBooleanTrue);
        SecKeyRef k = SecKeyCreateRandomKey(facts, NULL);
        CFRelease(facts);
        return N(k);
    }
    case 32: return N(SecKeyCopyPublicKey(key));
    case 33: return give(SecKeyCopyExternalRepresentation(key, NULL), P(b), c);
    case 34: {
        SecKeyAlgorithm how = signing(b);
        if (!how) return 0;
        CFDataRef digest = bytes(c, d);
        uint64_t n = give(SecKeyCreateSignature(key, how, digest, NULL), P(e), f);
        CFRelease(digest);
        return n;
    }
    case 35: {
        SecKeyAlgorithm how = signing(b);
        if (!how) return 0;
        CFDataRef digest = bytes(c, d), signature = bytes(e, f);
        uint64_t good = SecKeyVerifySignature(key, how, digest, signature, NULL);
        CFRelease(digest);
        CFRelease(signature);
        return good;
    }
    case 36: case 37: {
        SecKeyAlgorithm how = encrypting(b);
        if (!how) return 0;
        CFDataRef from = bytes(c, d);
        uint64_t n = give(what == 36 ? SecKeyCreateEncryptedData(key, how, from, NULL) : SecKeyCreateDecryptedData(key, how, from, NULL), P(e), f);
        CFRelease(from);
        return n;
    }
    case 38: {
        CFDictionaryRef none = CFDictionaryCreate(NULL, NULL, NULL, 0, &kCFTypeDictionaryKeyCallBacks, &kCFTypeDictionaryValueCallBacks);
        uint64_t n = give(SecKeyCopyKeyExchangeResult(key, kSecKeyAlgorithmECDHKeyExchangeStandard, P(b), none, NULL), P(c), d);
        CFRelease(none);
        return n;
    }
    case 39: CFRelease(key); return 0;
    // The public key of a certificate's DER.
    case 40: {
        CFDataRef data = bytes(a, b);
        SecCertificateRef held = SecCertificateCreateWithData(NULL, data);
        CFRelease(data);
        if (!held) return 0;
        SecKeyRef k = SecCertificateCopyKey(held);
        CFRelease(held);
        return N(k);
    }
    case 52: hash_begin(a, b, P(c), P(d), e); return 0;
    case 53: hash_more(a, b, P(c), P(d), e); return 0;
    case 54: hash_end(a, b, P(c), P(d)); return 0;
    // A file with a secret is for its owner alone: whether it is now.
    case 60: {
        int fd = (int)a;
#ifdef MAST_IOS
        fd = mast_ios_real(fd);
#endif
        return fd >= 0 && fchmod(fd, 0600) == 0;
    }
    case 50: return gcm(P(a));
    case 51: {
        const derive_call *k = P(a);
        static const CCPseudoRandomAlgorithm hashes[] = { 0, 0, kCCPRFHmacAlgSHA1, kCCPRFHmacAlgSHA256, kCCPRFHmacAlgSHA384, kCCPRFHmacAlgSHA512 };
        if (k->hash < 2 || k->hash > 5 || k->rounds == 0 || k->rounds > 0xFFFFFFFF) return 1;
        return (uint32_t)CCKeyDerivationPBKDF(kCCPBKDF2, P(k->password), k->password_size, P(k->salt), k->salt_size, hashes[k->hash], (unsigned)k->rounds, P(k->to), k->size);
    }
    }
    return 0;
}
