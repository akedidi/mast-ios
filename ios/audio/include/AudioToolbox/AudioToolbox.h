// Copyright 2026 MetalSharp
// SPDX-License-Identifier: AGPL-3.0-only
#pragma once

// What bridges/audio and ios/audio use of Audio Toolbox, declared after Apple's documentation.

#include <CoreAudio/CoreAudio.h>

typedef struct OpaqueAudioComponent *AudioComponent;
typedef struct ComponentInstanceRecord *AudioComponentInstance, *AudioUnit;
typedef struct AudioComponentDescription { UInt32 componentType, componentSubType, componentManufacturer, componentFlags, componentFlagsMask; } AudioComponentDescription;
typedef UInt32 AudioUnitRenderActionFlags, AudioUnitPropertyID, AudioUnitScope, AudioUnitElement;
typedef OSStatus (*AURenderCallback)(void *client, AudioUnitRenderActionFlags *flags, const AudioTimeStamp *at, UInt32 bus, UInt32 frames, AudioBufferList *data);
typedef struct AURenderCallbackStruct { AURenderCallback inputProc; void *inputProcRefCon; } AURenderCallbackStruct;
enum { kAudioUnitType_Output = 'auou', kAudioUnitType_MusicDevice = 'aumu', kAudioUnitSubType_RemoteIO = 'rioc', kAudioUnitSubType_MIDISynth = 'msyn', kAudioUnitManufacturer_Apple = 'appl' };
enum { kAudioUnitProperty_StreamFormat = 8, kAudioUnitProperty_MaximumFramesPerSlice = 14, kAudioUnitProperty_SetRenderCallback = 23 };
enum { kAudioOutputUnitProperty_EnableIO = 2003, kAudioOutputUnitProperty_SetInputCallback = 2005 };
enum { kAudioUnitScope_Global = 0, kAudioUnitScope_Input = 1, kAudioUnitScope_Output = 2 };

typedef struct OpaqueAudioFileID *AudioFileID;
typedef struct OpaqueExtAudioFile *ExtAudioFileRef;
typedef OSStatus (*AudioFile_ReadProc)(void *client, SInt64 at, UInt32 wanted, void *to, UInt32 *got);
typedef OSStatus (*AudioFile_WriteProc)(void *client, SInt64 at, UInt32 wanted, const void *from, UInt32 *done);
typedef SInt64 (*AudioFile_GetSizeProc)(void *client);
typedef OSStatus (*AudioFile_SetSizeProc)(void *client, SInt64 size);
enum { kExtAudioFileProperty_FileDataFormat = 'ffmt', kExtAudioFileProperty_ClientDataFormat = 'cfmt', kAudioFileWAVEType = 'WAVE' };

__BEGIN_DECLS
AudioComponent AudioComponentFindNext(AudioComponent, const AudioComponentDescription *);
OSStatus AudioComponentInstanceNew(AudioComponent, AudioComponentInstance *);
OSStatus AudioComponentInstanceDispose(AudioComponentInstance);
OSStatus AudioUnitInitialize(AudioUnit);
OSStatus AudioUnitUninitialize(AudioUnit);
OSStatus AudioUnitSetProperty(AudioUnit, AudioUnitPropertyID, AudioUnitScope, AudioUnitElement, const void *, UInt32);
OSStatus AudioUnitRender(AudioUnit, AudioUnitRenderActionFlags *, const AudioTimeStamp *, UInt32 bus, UInt32 frames, AudioBufferList *);
OSStatus AudioOutputUnitStart(AudioUnit);
OSStatus AudioOutputUnitStop(AudioUnit);
OSStatus MusicDeviceMIDIEvent(AudioUnit, UInt32 status, UInt32 one, UInt32 two, UInt32 offset);
OSStatus MusicDeviceSysEx(AudioUnit, const UInt8 *, UInt32 size);
OSStatus AudioFileOpenWithCallbacks(void *client, AudioFile_ReadProc, AudioFile_WriteProc, AudioFile_GetSizeProc, AudioFile_SetSizeProc, UInt32 kind, AudioFileID *);
OSStatus AudioFileClose(AudioFileID);
OSStatus ExtAudioFileOpenURL(CFURLRef, ExtAudioFileRef *);
OSStatus ExtAudioFileWrapAudioFileID(AudioFileID, Boolean writing, ExtAudioFileRef *);
OSStatus ExtAudioFileGetProperty(ExtAudioFileRef, UInt32, UInt32 *size, void *);
OSStatus ExtAudioFileSetProperty(ExtAudioFileRef, UInt32, UInt32 size, const void *);
OSStatus ExtAudioFileRead(ExtAudioFileRef, UInt32 *frames, AudioBufferList *);
OSStatus ExtAudioFileDispose(ExtAudioFileRef);
__END_DECLS
