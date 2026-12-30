// SPDX-License-Identifier: AGPL-3.0-only
// Run interpreted with MAST_AUDIO=null and MAST_AUDIO_FILE set by the host.
#include <windows.h>
#include <mmsystem.h>
#include <stdio.h>

int main(void)
{
    HMIDIOUT output;
    if (!midiOutGetNumDevs() || midiOutOpen(&output, MIDI_MAPPER, 0, 0, CALLBACK_NULL))
        return 1;
    Sleep(100);
    if (midiOutShortMsg(output, 0x643C90))
        return 2;
    Sleep(250);
    if (midiOutShortMsg(output, 0x3C80) || midiOutReset(output) || midiOutClose(output))
        return 3;

    HMIDISTRM stream;
    UINT device = MIDI_MAPPER;
    // Change the instrument on channel 2 and play a note for half a beat.
    DWORD events[] = {0, 0, 0x28C1, 0, 0, 0x644391, 48, 0, 0x4381};
    MIDIHDR header = {
        .lpData = (char *)events,
        .dwBufferLength = sizeof events,
        .dwBytesRecorded = sizeof events,
    };
    if (midiStreamOpen(&stream, &device, 1, 0, 0, CALLBACK_NULL) ||
        midiOutPrepareHeader((HMIDIOUT)stream, &header, sizeof header) ||
        midiStreamOut(stream, &header, sizeof header) || midiStreamRestart(stream))
        return 4;
    for (int tick = 0; tick < 40 && !(header.dwFlags & MHDR_DONE); ++tick)
        Sleep(25);
    if (!(header.dwFlags & MHDR_DONE) ||
        midiOutUnprepareHeader((HMIDIOUT)stream, &header, sizeof header) ||
        midiStreamClose(stream))
        return 5;
    puts("MIDI: short messages and timed MIDI stream completed");
    return 0;
}
