// Copyright 2026 MetalSharp
// SPDX-License-Identifier: AGPL-3.0-only

// Core Audio's devices for bridges/audio/engine.cpp, backed by the iOS routes through RemoteIO.
// Windows sees stereo output and, when the host opts in and iOS permits it, mono input.

#include <AudioToolbox/AudioToolbox.h>
#include <CoreMIDI/MIDIServices.h>
#include <dlfcn.h>
#include <pthread.h>
#include <stdatomic.h>
#include <stdlib.h>
#include <string.h>

enum { SPEAKERS = 2, MICROPHONE = 3, RATE = 48000, CHANNELS = 2, MAX_FRAMES = 4096 };

@interface NSString : NSObject
- (signed char)isEqualToString:(NSString *)other;
@end
@interface AVAudioSession : NSObject
+ (AVAudioSession *)sharedInstance;
- (NSString *)category;
- (signed char)setCategory:(NSString *)category error:(id *)error;
- (signed char)setCategory:(NSString *)category withOptions:(unsigned long)options error:(id *)error;
- (signed char)setActive:(signed char)on error:(id *)error;
- (signed char)setPreferredIOBufferDuration:(double)seconds error:(id *)error;
- (signed char)isInputAvailable;
- (double)IOBufferDuration;
- (double)inputLatency;
- (double)outputLatency;
@end
@interface AVAudioApplication : NSObject
+ (AVAudioApplication *)sharedInstance;
- (long)recordPermission;
@end
@interface NSNumber : NSObject
- (unsigned long)unsignedIntegerValue;
@end
@interface NSDictionary : NSObject
- (id)objectForKey:(id)key;
@end
@interface NSNotification : NSObject
- (NSDictionary *)userInfo;
@end
@interface NSNotificationCenter : NSObject
+ (NSNotificationCenter *)defaultCenter;
- (void)removeObserver:(id)observer;
- (id)addObserverForName:(NSString *)name object:(id)object queue:(id)queue usingBlock:(void (^)(NSNotification *))block;
@end
extern NSString *const AVAudioSessionCategoryPlayback, *const AVAudioSessionCategoryPlayAndRecord;
extern NSString *const AVAudioSessionInterruptionNotification, *const AVAudioSessionInterruptionTypeKey;
extern NSString *const UIApplicationWillResignActiveNotification, *const UIApplicationDidBecomeActiveNotification;
extern Class objc_getClass(const char *name);
#define named(name) ((Class)objc_getClass(#name))

struct MastSound {
    struct MastSound *next;
    AudioUnit unit;
    AudioDeviceIOProc proc;
    void *client;
    AudioObjectID device;
    int wanted, started;
    atomic_bool capturing;
    float samples[];
};
static pthread_mutex_t lock = PTHREAD_MUTEX_INITIALIZER;
static struct MastSound *sounds;
static int over;                        // the program has ended
static int microphone, inactive, interrupted;
static const void *observers[4];
static MIDIClientRef midi;
static _Atomic UInt32 turn = RATE / 100;

static AVAudioSession *session(void) { return [named(AVAudioSession) sharedInstance]; }
static OSStatus start(struct MastSound *s) {
    if (s->device == MICROPHONE) atomic_store(&s->capturing, 1);
    OSStatus e = AudioOutputUnitStart(s->unit);
    s->started = !e;
    if (e) atomic_store(&s->capturing, 0);
    return e;
}
static OSStatus stop(struct MastSound *s) {
    atomic_store(&s->capturing, 0);
    if (!s->started) return 0;
    OSStatus e = AudioOutputUnitStop(s->unit);
    if (!e) s->started = 0;
    return e;
}
static void resume(int active) {
    pthread_mutex_lock(&lock);
    if (over) { pthread_mutex_unlock(&lock); return; }
    if (active) inactive = 0;
    interrupted = 0;
    pthread_mutex_unlock(&lock);
    if (![session() setActive:1 error:0]) return;
    pthread_mutex_lock(&lock);
    if (!over && !interrupted)
        for (struct MastSound *s = sounds; s; s = s->next)
            if (s->wanted && (s->device != MICROPHONE || !inactive)) start(s);
    pthread_mutex_unlock(&lock);
}
static void suspend(int all) {
    pthread_mutex_lock(&lock);
    if (all) interrupted = 1;
    else inactive = 1;
    for (struct MastSound *s = sounds; s; s = s->next)
        if (all || s->device == MICROPHONE) stop(s);
    pthread_mutex_unlock(&lock);
}
static const void *observe(NSString *name, void (^block)(NSNotification *)) {
    const void *token = (const void *)[[named(NSNotificationCenter) defaultCenter] addObserverForName:name object:0 queue:0 usingBlock:block];
    return token ? CFRetain(token) : 0;
}
static void prepare(void) {
    int (*allowed)(void) = dlsym(RTLD_DEFAULT, "mast_ios_microphone_allowed");
    microphone = allowed && allowed() &&
                 [(AVAudioApplication *)[named(AVAudioApplication) sharedInstance] recordPermission] == 'grnt';
    NSString *category = microphone ? AVAudioSessionCategoryPlayAndRecord : AVAudioSessionCategoryPlayback;
    // Keep speaker and Bluetooth stereo playback when the app also allows recording.
    if (![[session() category] isEqualToString:category]) {
        enum { DefaultToSpeaker = 1 << 3, AllowBluetoothA2DP = 1 << 5 };
        if (microphone) microphone = [session() setCategory:category withOptions:DefaultToSpeaker | AllowBluetoothA2DP error:0];
        if (!microphone) [session() setCategory:AVAudioSessionCategoryPlayback error:0];
    }
    [session() setActive:1 error:0];
    // A call or an alarm stops the units, and says so when it ends. An app that iOS had put to sleep isn't told of an end.
    observers[0] = observe(AVAudioSessionInterruptionNotification, ^(NSNotification *n) {
        if ([(NSNumber *)[[n userInfo] objectForKey:AVAudioSessionInterruptionTypeKey] unsignedIntegerValue]) suspend(1);
        else resume(0);
    });
    observers[1] = observe((NSString *)CFSTR("MastIsBack"), ^(NSNotification *n) { resume(0); });
    if (microphone) {
        observers[2] = observe(UIApplicationWillResignActiveNotification, ^(NSNotification *n) { suspend(0); });
        observers[3] = observe(UIApplicationDidBecomeActiveNotification, ^(NSNotification *n) { resume(1); });
    }
}
static void ready(void) { static pthread_once_t once = PTHREAD_ONCE_INIT; pthread_once(&once, prepare); }

static OSStatus give(void *to, UInt32 *size, const void *from, UInt32 n) {
    if (to) { if (*size < n) return -50; memcpy(to, from, n); }
    *size = n;
    return 0;
}
static OSStatus get(AudioObjectID object, const AudioObjectPropertyAddress *a, UInt32 *size, void *to) {
#define GIVE(type, ...) do { type v_ = __VA_ARGS__; return give(to, size, &v_, sizeof v_); } while (0)
    int input = a->mScope == kAudioObjectPropertyScopeInput;
    if (object == kAudioObjectSystemObject) switch (a->mSelector) {
        case kAudioHardwarePropertyDevices: {
            ready();
            AudioObjectID ids[] = {SPEAKERS, MICROPHONE};
            return give(to, size, ids, microphone && [session() isInputAvailable] ? sizeof ids : sizeof ids[0]);
        }
        case kAudioHardwarePropertyDefaultOutputDevice: GIVE(AudioObjectID, SPEAKERS);
        case kAudioHardwarePropertyDefaultInputDevice: ready(); GIVE(AudioObjectID, microphone && [session() isInputAvailable] ? MICROPHONE : 0);
        default: return -50;
    }
    if (object == MICROPHONE) ready();
    if (object != SPEAKERS && (object != MICROPHONE || !microphone)) return -50;
    int capture = object == MICROPHONE;
    switch (a->mSelector) {
    case kAudioObjectPropertyName: GIVE(CFStringRef, capture ? CFSTR("Microphone") : CFSTR("Speakers"));
    case kAudioObjectPropertyManufacturer: GIVE(CFStringRef, CFSTR("Apple"));
    case kAudioDevicePropertyDeviceUID: GIVE(CFStringRef, capture ? CFSTR("mast-ios-input") : CFSTR("mast-ios-output"));
    case kAudioDevicePropertyStreamConfiguration: GIVE(AudioBufferList, { 1, { { capture != input ? 0 : capture ? 1 : CHANNELS, 0, 0 } } });
    case kAudioDevicePropertyIsHidden: GIVE(UInt32, 0);
    case kAudioDevicePropertyDeviceIsAlive: GIVE(UInt32, !capture || [session() isInputAvailable]);
    case kAudioDevicePropertyTransportType: GIVE(UInt32, kAudioDeviceTransportTypeBuiltIn);
    case kAudioDevicePropertyNominalSampleRate: GIVE(Float64, RATE);
    case kAudioDevicePropertyBufferFrameSizeRange: GIVE(AudioValueRange, { 256, MAX_FRAMES });
    case kAudioDevicePropertyBufferFrameSize: GIVE(UInt32, turn);
    case kAudioDevicePropertyLatency: ready(); GIVE(UInt32, (UInt32)((capture ? [session() inputLatency] : [session() outputLatency]) * RATE));
    case kAudioDevicePropertySafetyOffset: GIVE(UInt32, 0);
    }
    return -50;
}
OSStatus AudioObjectGetPropertyDataSize(AudioObjectID o, const AudioObjectPropertyAddress *a, UInt32 n, const void *with, UInt32 *size) { return get(o, a, size, 0); }
OSStatus AudioObjectGetPropertyData(AudioObjectID o, const AudioObjectPropertyAddress *a, UInt32 n, const void *with, UInt32 *size, void *to) { return get(o, a, size, to); }
OSStatus AudioObjectSetPropertyData(AudioObjectID o, const AudioObjectPropertyAddress *a, UInt32 n, const void *with, UInt32 size, const void *from) {
    if (a->mSelector != kAudioDevicePropertyBufferFrameSize || size != sizeof(UInt32)) return -50;
    ready();
    if (o != SPEAKERS && (o != MICROPHONE || !microphone)) return -50;
    // The system has the last word on it.
    [session() setPreferredIOBufferDuration:(double)*(const UInt32 *)from / RATE error:0];
    double got = [session() IOBufferDuration] * RATE;
    turn = got >= 64 && got <= MAX_FRAMES ? (UInt32)(got + 0.5) : *(const UInt32 *)from;
    return 0;
}
OSStatus AudioObjectAddPropertyListenerBlock(AudioObjectID o, const AudioObjectPropertyAddress *a, dispatch_queue_t q, AudioObjectPropertyListenerBlock b) { return 0; }
OSStatus AudioObjectRemovePropertyListenerBlock(AudioObjectID o, const AudioObjectPropertyAddress *a, dispatch_queue_t q, AudioObjectPropertyListenerBlock b) { return 0; }

static OSStatus render(void *client, AudioUnitRenderActionFlags *flags, const AudioTimeStamp *at, UInt32 bus, UInt32 frames, AudioBufferList *data) {
    struct MastSound *s = client;
    return s->proc(SPEAKERS, at, 0, at, data, at, s->client);
}
static OSStatus record(void *client, AudioUnitRenderActionFlags *flags, const AudioTimeStamp *at, UInt32 bus, UInt32 frames, AudioBufferList *data) {
    struct MastSound *s = client;
    if (!atomic_load(&s->capturing) || !frames || frames > MAX_FRAMES) return 0;
    AudioBufferList input = { 1, {{ 1, frames * sizeof(float), s->samples }} };
    OSStatus e = AudioUnitRender(s->unit, flags, at, 1, frames, &input);
    if (!e && atomic_load(&s->capturing)) return s->proc(MICROPHONE, at, &input, at, 0, at, s->client);
    return e;
}
OSStatus AudioDeviceCreateIOProcID(AudioObjectID o, AudioDeviceIOProc proc, void *client, AudioDeviceIOProcID *to) {
    ready();
    int capture = o == MICROPHONE;
    if (o != SPEAKERS && (!capture || !microphone || ![session() isInputAvailable])) return -50;
    AudioComponentDescription what = { kAudioUnitType_Output, kAudioUnitSubType_RemoteIO, kAudioUnitManufacturer_Apple, 0, 0 };
    AudioComponent c = AudioComponentFindNext(0, &what);
    struct MastSound *s = calloc(1, sizeof *s + (capture ? MAX_FRAMES * sizeof(float) : 0));
    if (!c || !s) { free(s); return -50; }
    s->proc = proc;
    s->client = client;
    s->device = o;
    atomic_init(&s->capturing, 0);
    UInt32 channels = capture ? 1 : CHANNELS;
    AudioStreamBasicDescription f = { RATE, kAudioFormatLinearPCM, kAudioFormatFlagsNativeFloatPacked, 4 * channels, 1, 4 * channels, channels, 32, 0 };
    AURenderCallbackStruct r = { capture ? record : render, s };
    UInt32 most = MAX_FRAMES, enabled = 1, disabled = 0;
    OSStatus e = AudioComponentInstanceNew(c, &s->unit);
    if (!e && capture) e = AudioUnitSetProperty(s->unit, kAudioOutputUnitProperty_EnableIO, kAudioUnitScope_Input, 1, &enabled, sizeof enabled);
    if (!e && capture) e = AudioUnitSetProperty(s->unit, kAudioOutputUnitProperty_EnableIO, kAudioUnitScope_Output, 0, &disabled, sizeof disabled);
    if (!e) e = AudioUnitSetProperty(s->unit, kAudioUnitProperty_StreamFormat, capture ? kAudioUnitScope_Output : kAudioUnitScope_Input, capture ? 1 : 0, &f, sizeof f);
    if (!e) e = AudioUnitSetProperty(s->unit, kAudioUnitProperty_MaximumFramesPerSlice, kAudioUnitScope_Global, 0, &most, sizeof most);
    if (!e && capture) e = AudioUnitSetProperty(s->unit, kAudioOutputUnitProperty_SetInputCallback, kAudioUnitScope_Global, 0, &r, sizeof r);
    if (!e && !capture) e = AudioUnitSetProperty(s->unit, kAudioUnitProperty_SetRenderCallback, kAudioUnitScope_Input, 0, &r, sizeof r);
    if (!e) e = AudioUnitInitialize(s->unit);
    if (e) { if (s->unit) AudioComponentInstanceDispose(s->unit); free(s); return e; }
    pthread_mutex_lock(&lock);
    if (over) {
        pthread_mutex_unlock(&lock);
        AudioUnitUninitialize(s->unit);
        AudioComponentInstanceDispose(s->unit);
        free(s);
        return -50;
    }
    s->next = sounds;
    sounds = s;
    pthread_mutex_unlock(&lock);
    *to = s;
    return 0;
}
OSStatus AudioDeviceDestroyIOProcID(AudioObjectID o, AudioDeviceIOProcID s) {
    pthread_mutex_lock(&lock);
    for (struct MastSound **p = &sounds; *p; p = &(*p)->next) if (*p == s) { *p = s->next; break; }
    pthread_mutex_unlock(&lock);
    stop(s);
    AudioUnitUninitialize(s->unit);
    AudioComponentInstanceDispose(s->unit);
    free(s);
    return 0;
}
static OSStatus play(AudioDeviceIOProcID s, int on) {
    if (!s) return -50;
    pthread_mutex_lock(&lock);
    s->wanted = on && !over;
    OSStatus e = 0;
    if (!s->wanted) e = stop(s);
    else if (!interrupted && (s->device != MICROPHONE || !inactive)) e = start(s);
    pthread_mutex_unlock(&lock);
    return e;
}
OSStatus AudioDeviceStart(AudioObjectID o, AudioDeviceIOProcID s) { return play(s, 1); }
OSStatus AudioDeviceStop(AudioObjectID o, AudioDeviceIOProcID s) { return play(s, 0); }

// The app lives on when the program ends, and nothing may play what is no more.
void mast_sound_over(void) {
    pthread_mutex_lock(&lock);
    over = 1;
    for (struct MastSound *s = sounds; s; s = s->next) { s->wanted = 0; stop(s); }
    pthread_mutex_unlock(&lock);
}
// With the last thread of the engine gone, what the system would still call: see ios/ends.c.
int mast_engine_over(void) {
    mast_sound_over();
    for (unsigned i = 0; i < sizeof observers / sizeof *observers; i++) {
        if (!observers[i]) continue;
        [[named(NSNotificationCenter) defaultCenter] removeObserver:(id)observers[i]];
        CFRelease(observers[i]);
        observers[i] = 0;
    }
    // Its ports go with it, and what they call.
    if (midi) MIDIClientDispose(midi);
    while (sounds) AudioDeviceDestroyIOProcID(sounds->device, sounds);
    return 1;
}
OSStatus mast_midi_client(CFStringRef name, MIDIClientRef *to, MIDINotifyBlock block) { OSStatus e = MIDIClientCreateWithBlock(name, to, block); if (!e) midi = *to; return e; }
