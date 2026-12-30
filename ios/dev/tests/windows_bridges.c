// SPDX-License-Identifier: AGPL-3.0-only
#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#include <mmsystem.h>
#include <xinput.h>
#include <winhttp.h>
#include <stdio.h>

int main(void) {
    XINPUT_STATE controller = {0};
    DWORD input = XInputGetState(0, &controller);
    if (input != ERROR_SUCCESS && input != ERROR_DEVICE_NOT_CONNECTED) return 1;
    printf("MAST_IOS_BRIDGES: input=%lu\n", input);
    HINTERNET session = WinHttpOpen(L"Mast-iOS-validation/1", WINHTTP_ACCESS_TYPE_NO_PROXY, NULL, NULL, 0);
    if (!session || !WinHttpCloseHandle(session)) return 2;
    puts("MAST_IOS_BRIDGES: WinHTTP session=ok");
    UINT devices = waveOutGetNumDevs();
    if (!devices) return 3;
    WAVEFORMATEX format = {WAVE_FORMAT_PCM, 2, 48000, 192000, 4, 16, 0};
    HWAVEOUT output = NULL;
    MMRESULT error = waveOutOpen(&output, WAVE_MAPPER, &format, 0, 0, CALLBACK_NULL);
    if (error) { printf("waveOutOpen=%u\n", error); return 4; }
    static short silence[9600];
    WAVEHDR buffer = {0};
    buffer.lpData = (LPSTR)silence;
    buffer.dwBufferLength = sizeof silence;
    if (waveOutPrepareHeader(output, &buffer, sizeof buffer) || waveOutWrite(output, &buffer, sizeof buffer)) return 5;
    DWORD started = GetTickCount();
    while (!(buffer.dwFlags & WHDR_DONE) && GetTickCount() - started < 5000) Sleep(10);
    if (!(buffer.dwFlags & WHDR_DONE)) return 6;
    if (waveOutUnprepareHeader(output, &buffer, sizeof buffer) || waveOutClose(output)) return 7;
    printf("MAST_IOS_BRIDGES: audio devices=%u; silent PCM buffer=completed\n", devices);
    puts("MAST_IOS_BRIDGES: passed");
    return 0;
}
