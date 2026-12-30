// SPDX-License-Identifier: AGPL-3.0-only
// Exercise the real device shim with synthetic RemoteIO callbacks and permission states.
#import <Foundation/Foundation.h>
#include <objc/runtime.h>
#define ComponentInstanceRecord TestAudioUnit
#include <AudioToolbox/AudioToolbox.h>
#include <assert.h>

NSString *const AVAudioSessionCategoryPlayback = @"playback", *const AVAudioSessionCategoryPlayAndRecord = @"playAndRecord";
NSString *const AVAudioSessionInterruptionNotification = @"interruption", *const AVAudioSessionInterruptionTypeKey = @"type";
NSString *const UIApplicationWillResignActiveNotification = @"inactive", *const UIApplicationDidBecomeActiveNotification = @"active";

static BOOL permitted, allowed;
static NSString *category;
@interface TestAudioSession : NSObject
@end
@implementation TestAudioSession
+ (instancetype)sharedInstance { static TestAudioSession *s; if (!s) s = [self new]; return s; }
- (NSString *)category { return category; }
- (BOOL)setCategory:(NSString *)value error:(NSError **)error { category = value; return YES; }
- (BOOL)setCategory:(NSString *)value withOptions:(NSUInteger)options error:(NSError **)error { category = value; return YES; }
- (BOOL)setActive:(BOOL)active error:(NSError **)error { return YES; }
- (BOOL)isInputAvailable { return category == AVAudioSessionCategoryPlayAndRecord; }
- (NSInteger)recordPermission { return permitted ? 'grnt' : 'deny'; }
@end

Class mast_test_get_class(const char *name) {
    if (!strcmp(name, "AVAudioSession") || !strcmp(name, "AVAudioApplication")) return TestAudioSession.class;
    return objc_getClass(name);
}
int mast_ios_microphone_allowed(void) { return allowed; }

struct TestAudioUnit {
    AURenderCallbackStruct callback;
    BOOL input, outputDisabled, started;
};
static AudioUnit speaker, microphone;
static int captured, played;
static BOOL failStop;

AudioComponent AudioComponentFindNext(AudioComponent previous, const AudioComponentDescription *description) {
    assert(description->componentSubType == kAudioUnitSubType_RemoteIO);
    return (AudioComponent)description;
}
OSStatus AudioComponentInstanceNew(AudioComponent component, AudioComponentInstance *out) {
    *out = calloc(1, sizeof **out);
    return 0;
}
OSStatus AudioComponentInstanceDispose(AudioComponentInstance unit) { free(unit); return 0; }
OSStatus AudioUnitInitialize(AudioUnit unit) {
    assert(unit->callback.inputProc);
    if (unit->input) { assert(unit->outputDisabled); microphone = unit; }
    else speaker = unit;
    return 0;
}
OSStatus AudioUnitUninitialize(AudioUnit unit) { assert(!unit->started); return 0; }
OSStatus AudioUnitSetProperty(AudioUnit unit, AudioUnitPropertyID property, AudioUnitScope scope, AudioUnitElement bus, const void *data, UInt32 size) {
    switch (property) {
    case kAudioOutputUnitProperty_EnableIO:
        if (bus == 1) { assert(scope == kAudioUnitScope_Input && *(const UInt32 *)data); unit->input = YES; }
        else { assert(bus == 0 && scope == kAudioUnitScope_Output && !*(const UInt32 *)data); unit->outputDisabled = YES; }
        break;
    case kAudioUnitProperty_StreamFormat: {
        const AudioStreamBasicDescription *format = data;
        assert((unit->input && scope == kAudioUnitScope_Output && bus == 1) ||
               (!unit->input && scope == kAudioUnitScope_Input && bus == 0));
        assert(format->mSampleRate == 48000 && format->mChannelsPerFrame == (unit->input ? 1 : 2));
        break;
    }
    case kAudioUnitProperty_MaximumFramesPerSlice: break;
    case kAudioOutputUnitProperty_SetInputCallback:
        assert(unit->input && scope == kAudioUnitScope_Global);
        unit->callback = *(const AURenderCallbackStruct *)data;
        break;
    case kAudioUnitProperty_SetRenderCallback:
        assert(!unit->input && scope == kAudioUnitScope_Input && !bus);
        unit->callback = *(const AURenderCallbackStruct *)data;
        break;
    default: assert(0);
    }
    return 0;
}
OSStatus AudioUnitRender(AudioUnit unit, AudioUnitRenderActionFlags *flags, const AudioTimeStamp *at, UInt32 bus, UInt32 frames, AudioBufferList *buffers) {
    assert(unit == microphone && unit->started && bus == 1 && frames == 2);
    assert(buffers->mNumberBuffers == 1 && buffers->mBuffers[0].mNumberChannels == 1);
    assert(buffers->mBuffers[0].mDataByteSize == 2 * sizeof(float));
    float *samples = buffers->mBuffers[0].mData;
    samples[0] = 0.25f;
    samples[1] = -0.5f;
    return 0;
}
OSStatus AudioOutputUnitStart(AudioUnit unit) { unit->started = YES; return 0; }
OSStatus AudioOutputUnitStop(AudioUnit unit) { if (failStop) return -1; unit->started = NO; return 0; }
static OSStatus io(AudioObjectID device, const AudioTimeStamp *at, const AudioBufferList *input, const AudioTimeStamp *inTime, AudioBufferList *output, const AudioTimeStamp *outTime, void *client) {
    if (device == 3) {
        const float *samples = input->mBuffers[0].mData;
        assert(!output && samples[0] == 0.25f && samples[1] == -0.5f);
        captured++;
    } else {
        assert(device == 2 && !input && output);
        played++;
    }
    return 0;
}
static void render(AudioUnit unit, UInt32 frames, AudioBufferList *buffers) {
    AudioTimeStamp at = {0};
    AudioUnitRenderActionFlags flags = 0;
    assert(!unit->callback.inputProc(unit->callback.inputProcRefCon, &flags, &at, unit->input, frames, buffers));
}
extern void mast_sound_over(void);
extern int mast_engine_over(void);

int main(int argc, char **argv) {
    @autoreleasepool {
        assert(argc == 2);
        allowed = strcmp(argv[1], "off") != 0;
        permitted = strcmp(argv[1], "denied") != 0;
        AudioObjectPropertyAddress address = { kAudioHardwarePropertyDevices, kAudioObjectPropertyScopeGlobal, 0 };
        AudioObjectID devices[2] = {0};
        UInt32 size = sizeof devices;
        assert(!AudioObjectGetPropertyData(1, &address, 0, NULL, &size, devices));
        assert(devices[0] == 2 && size == (allowed && permitted ? sizeof devices : sizeof devices[0]));
        AudioDeviceIOProcID play, record;
        assert(!AudioDeviceCreateIOProcID(2, io, NULL, &play));
        assert(!AudioDeviceStart(2, play));
        AudioBufferList output = {1};
        render(speaker, 2, &output);
        assert(played == 1);
        failStop = YES;
        assert(AudioDeviceStop(2, play) == -1 && speaker->started);
        failStop = NO;
        assert(!AudioDeviceStop(2, play) && !speaker->started);
        assert(!AudioDeviceStart(2, play));
        if (!allowed || !permitted) {
            assert(category == AVAudioSessionCategoryPlayback && !devices[1]);
            assert(AudioDeviceCreateIOProcID(3, io, NULL, &record));
        } else {
            assert(category == AVAudioSessionCategoryPlayAndRecord && devices[1] == 3);
            assert(!AudioDeviceCreateIOProcID(3, io, NULL, &record));
            assert(!AudioDeviceStart(3, record));
            render(microphone, 2, NULL);
            render(microphone, 8192, NULL);
            assert(captured == 1);
            NSNotificationCenter *center = NSNotificationCenter.defaultCenter;
            [center postNotificationName:UIApplicationWillResignActiveNotification object:nil];
            assert(speaker->started && !microphone->started);
            render(microphone, 2, NULL);
            assert(captured == 1);
            [center postNotificationName:UIApplicationDidBecomeActiveNotification object:nil];
            render(microphone, 2, NULL);
            assert(captured == 2);
            [center postNotificationName:AVAudioSessionInterruptionNotification object:nil userInfo:@{ AVAudioSessionInterruptionTypeKey: @1 }];
            assert(!speaker->started && !microphone->started);
            [center postNotificationName:AVAudioSessionInterruptionNotification object:nil userInfo:@{ AVAudioSessionInterruptionTypeKey: @0 }];
            assert(speaker->started && microphone->started);
            mast_sound_over();
            [center postNotificationName:UIApplicationDidBecomeActiveNotification object:nil];
            render(microphone, 2, NULL);
            assert(!microphone->started && captured == 2);
        }
        assert(mast_engine_over());
        puts(argv[1]);
    }
}
