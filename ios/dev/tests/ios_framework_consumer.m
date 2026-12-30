// SPDX-License-Identifier: AGPL-3.0-only
// Link-only interoperability probe. Do not run this executable on the host.
#import <MastRuntime/MastRuntime.h>
int main(void) {
    if (!mast_addon_name("MSVCP140.dll", 0x8664)) return 1;
    mast_container *shared = NULL;
    if (mast_folder_container("/unused.exe", &shared) == MAST_OK) mast_container_free(shared);
    mast_lack **missing = NULL;
    size_t count = 0;
    mast_lacks("/unused.exe", NULL, 0, &missing, &count);
    mast_lacks_free(missing, count);
    mast_lacks_answer("/unused.exe", NULL, NULL);
    mast_lack_install("/unused.exe", NULL, NULL, 0, NULL, NULL);
    mast_lack_fetch(NULL, NULL, NULL);
    int status = 0;
    mast_ios_microphone(0);
    mast_ios_translate(0);
    return mast_ios_run("/unused", "/unused", "/unused.exe", 0, 0, &status);
}
