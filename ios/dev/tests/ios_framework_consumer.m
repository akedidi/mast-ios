// SPDX-License-Identifier: AGPL-3.0-only
// Link-only interoperability probe. Do not run this executable on the host.
#import <MastRuntime/MastRuntime.h>
int main(void) {
    int status = 0;
    mast_ios_microphone(0);
    mast_ios_translate(0);
    return mast_ios_run("/unused", "/unused", "/unused.exe", 0, 0, &status);
}
