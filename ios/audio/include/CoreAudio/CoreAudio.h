// Copyright 2026 MetalSharp
// SPDX-License-Identifier: AGPL-3.0-only
#pragma once

// What bridges/audio uses of Core Audio, declared after Apple's documentation, so that building it needs no SDK. iOS has
// no list of devices and no procedures on them: ios/audio/device.m has these functions, on the output unit that it has.

#include <CoreFoundation/CoreFoundation.h>
#include <Block.h>
#include <dispatch/dispatch.h>
#include <mach/mach_time.h>
#include <stdint.h>

typedef int32_t OSStatus;
typedef uint32_t UInt32, AudioObjectID, AudioObjectPropertySelector, AudioObjectPropertyScope, AudioObjectPropertyElement, AudioFormatID, AudioFormatFlags;
typedef int16_t SInt16;
typedef int64_t SInt64;
typedef uint64_t UInt64;
typedef float Float32;
typedef double Float64;
typedef struct AudioObjectPropertyAddress { AudioObjectPropertySelector mSelector; AudioObjectPropertyScope mScope; AudioObjectPropertyElement mElement; } AudioObjectPropertyAddress;
typedef struct AudioValueRange { Float64 mMinimum, mMaximum; } AudioValueRange;
typedef struct AudioBuffer { UInt32 mNumberChannels, mDataByteSize; void *mData; } AudioBuffer;
typedef struct AudioBufferList { UInt32 mNumberBuffers; AudioBuffer mBuffers[1]; } AudioBufferList;
typedef struct SMPTETime { SInt16 mSubframes, mSubframeDivisor; UInt32 mCounter, mType, mFlags; SInt16 mHours, mMinutes, mSeconds, mFrames; } SMPTETime;
typedef struct AudioTimeStamp { Float64 mSampleTime; UInt64 mHostTime; Float64 mRateScalar; UInt64 mWordClockTime; SMPTETime mSMPTETime; UInt32 mFlags, mReserved; } AudioTimeStamp;
typedef struct AudioStreamBasicDescription {
    Float64 mSampleRate;
    AudioFormatID mFormatID;
    AudioFormatFlags mFormatFlags;
    UInt32 mBytesPerPacket, mFramesPerPacket, mBytesPerFrame, mChannelsPerFrame, mBitsPerChannel, mReserved;
} AudioStreamBasicDescription;
#ifndef __MACTYPES__
enum { noErr = 0 };
#endif
enum : AudioFormatID { kAudioFormatLinearPCM = 'lpcm' };
enum : AudioFormatFlags { kAudioFormatFlagIsFloat = 1, kAudioFormatFlagIsBigEndian = 2, kAudioFormatFlagIsSignedInteger = 4, kAudioFormatFlagIsPacked = 8, kAudioFormatFlagIsNonInterleaved = 32, kAudioFormatFlagsNativeFloatPacked = 9 };
enum { kAudioTimeStampSampleTimeValid = 1 };

enum { kAudioObjectSystemObject = 1 };
enum { kAudioObjectPropertyScopeGlobal = 'glob', kAudioObjectPropertyScopeInput = 'inpt', kAudioObjectPropertyScopeOutput = 'outp', kAudioObjectPropertyElementMain = 0 };
enum {
    kAudioObjectPropertyName = 'lnam', kAudioObjectPropertyManufacturer = 'lmak',
    kAudioHardwarePropertyDevices = 'dev#', kAudioHardwarePropertyDefaultInputDevice = 'dIn ', kAudioHardwarePropertyDefaultOutputDevice = 'dOut',
    kAudioDevicePropertyDeviceUID = 'uid ', kAudioDevicePropertyTransportType = 'tran', kAudioDevicePropertyDeviceIsAlive = 'livn',
    kAudioDevicePropertyLatency = 'ltnc', kAudioDevicePropertySafetyOffset = 'saft', kAudioDevicePropertyNominalSampleRate = 'nsrt',
    kAudioDevicePropertyIsHidden = 'hidn', kAudioDevicePropertyStreamConfiguration = 'slay', kAudioDevicePropertyBufferFrameSize = 'fsiz',
    kAudioDevicePropertyBufferFrameSizeRange = 'fsz#',
};
enum { kAudioDeviceTransportTypeBuiltIn = 'bltn', kAudioDeviceTransportTypeBluetooth = 'blue', kAudioDeviceTransportTypeBluetoothLE = 'blea', kAudioDeviceTransportTypeHDMI = 'hdmi', kAudioDeviceTransportTypeDisplayPort = 'dprt' };

typedef OSStatus (*AudioDeviceIOProc)(AudioObjectID device, const AudioTimeStamp *now, const AudioBufferList *in, const AudioTimeStamp *in_at, AudioBufferList *out, const AudioTimeStamp *out_at, void *client);
typedef struct MastSound *AudioDeviceIOProcID;
typedef void (^AudioObjectPropertyListenerBlock)(UInt32 count, const AudioObjectPropertyAddress *what);

__BEGIN_DECLS
OSStatus AudioObjectGetPropertyDataSize(AudioObjectID, const AudioObjectPropertyAddress *, UInt32, const void *, UInt32 *size);
OSStatus AudioObjectGetPropertyData(AudioObjectID, const AudioObjectPropertyAddress *, UInt32, const void *, UInt32 *size, void *to);
OSStatus AudioObjectSetPropertyData(AudioObjectID, const AudioObjectPropertyAddress *, UInt32, const void *, UInt32 size, const void *from);
OSStatus AudioObjectAddPropertyListenerBlock(AudioObjectID, const AudioObjectPropertyAddress *, dispatch_queue_t, AudioObjectPropertyListenerBlock);
OSStatus AudioObjectRemovePropertyListenerBlock(AudioObjectID, const AudioObjectPropertyAddress *, dispatch_queue_t, AudioObjectPropertyListenerBlock);
OSStatus AudioDeviceCreateIOProcID(AudioObjectID, AudioDeviceIOProc, void *client, AudioDeviceIOProcID *to);
OSStatus AudioDeviceDestroyIOProcID(AudioObjectID, AudioDeviceIOProcID);
OSStatus AudioDeviceStart(AudioObjectID, AudioDeviceIOProcID);
OSStatus AudioDeviceStop(AudioObjectID, AudioDeviceIOProcID);
__END_DECLS
