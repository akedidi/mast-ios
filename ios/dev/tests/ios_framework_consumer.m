// SPDX-License-Identifier: AGPL-3.0-only
// Link-only interoperability probe. Do not run this executable on the host.
#import <MastRuntime/MastRuntime.h>
int main(void) {
    if (!mast_addon_name("MSVCP140.dll", 0x8664)) return 1;
    mast_container *shared = NULL;
    if (mast_folder_container("/unused.exe", &shared) == MAST_OK) mast_container_free(shared);
    int status = 0;
    mast_ios_microphone(0);
    mast_ios_translate(0);
    return mast_ios_run("/unused", "/unused", "/unused.exe", 0, 0, &status);
}
