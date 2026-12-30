// SPDX-License-Identifier: AGPL-3.0-only
// Verify a software key across guest launches. The file contains a signature.
#include <windows.h>
#include <ncrypt.h>
#include <stdio.h>
#include <string.h>

static const WCHAR key_name[] = L"Mast simulator named key";
static const char signature_path[] = "C:\\named-key.signature";
static BYTE digest[32] = {1, 2, 3, 4};

static int status_is(SECURITY_STATUS got, SECURITY_STATUS want) {
    if (got == want) return 1;
    printf("Named key: returned %08lx, expected %08lx\n", (unsigned long)got, (unsigned long)want);
    return 0;
}

int main(int argc, char **argv) {
    if (argc != 2) return 1;
    NCRYPT_PROV_HANDLE provider = 0;
    NCRYPT_KEY_HANDLE key = 0;
    if (!status_is(NCryptOpenStorageProvider(&provider, MS_KEY_STORAGE_PROVIDER, 0), 0)) return 2;
    BYTE signature[64];
    if (!strcmp(argv[1], "create")) {
        DWORD size = 0;
        if (!status_is(NCryptCreatePersistedKey(provider, &key, BCRYPT_ECDSA_P256_ALGORITHM, key_name, 0, 0), 0) ||
            !status_is(NCryptFinalizeKey(key, 0), 0) ||
            !status_is(NCryptSignHash(key, NULL, digest, sizeof(digest), signature, sizeof(signature), &size, 0), 0) ||
            size != sizeof(signature)) return 3;
        FILE *file = fopen(signature_path, "wb");
        if (!file) return 4;
        size_t written = fwrite(signature, 1, sizeof(signature), file);
        if (fclose(file) || written != sizeof(signature)) return 4;
        NCryptFreeObject(key);
        puts("NAMED KEY: created and signed");
    } else if (!strcmp(argv[1], "reopen")) {
        FILE *file = fopen(signature_path, "rb");
        if (!file) return 5;
        size_t size = fread(signature, 1, sizeof(signature), file);
        fclose(file);
        if (size != sizeof(signature) ||
            !status_is(NCryptOpenKey(provider, &key, key_name, 0, 0), 0) ||
            !status_is(NCryptVerifySignature(key, NULL, digest, sizeof(digest), signature, sizeof(signature), 0), 0)) return 6;
        DWORD needed = 0;
        if (!status_is(NCryptExportKey(key, 0, BCRYPT_ECCPRIVATE_BLOB, NULL, NULL, 0, &needed, 0), NTE_NOT_SUPPORTED) ||
            !status_is(NCryptDeleteKey(key, 0), 0)) return 7;
        puts("NAMED KEY: reopened, verified and deleted");
    } else if (strcmp(argv[1], "absent")) {
        return 1;
    } else {
        puts("NAMED KEY: checked absence");
    }
    if (strcmp(argv[1], "create") && !status_is(NCryptOpenKey(provider, &key, key_name, 0, 0), NTE_BAD_KEYSET)) return 8;
    NCryptFreeObject(provider);
    return 0;
}
