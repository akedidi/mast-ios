// SPDX-License-Identifier: AGPL-3.0-only
// Functional checks for the original Mast cache packing and quota logic,
// compiled for the simulator with the iOS platform adapter.
#include <fcntl.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <unistd.h>

uint64_t mast_translations_pack(uint8_t *, uint64_t);
uint64_t mast_translations_room(uint64_t, const char *, uint64_t);
uint64_t (*x86_unpacker)(uint8_t *, uint64_t, const uint8_t *, uint64_t);
enum { TEST_DESCRIPTOR_OFFSET = 100000 };
int mast_ios_real(int fd) { return fd >= TEST_DESCRIPTOR_OFFSET ? fd - TEST_DESCRIPTOR_OFFSET : fd; }
char *mast_ios_getenv(const char *name) { return getenv(name); }

const char *exercise_translation_cache(void) {
    enum { INDEX = 112, BYTES = 4096, SIZE = INDEX + BYTES };
    uint8_t *data = calloc(1, SIZE), *decoded = calloc(1, BYTES);
    if (!data || !decoded) { free(data); free(decoded); return "cache test allocation failed"; }
    uint64_t *header = (uint64_t *)data;
    header[3] = 1; header[4] = INDEX; header[5] = BYTES;
    memset(data + INDEX, 0x5a, BYTES);
    uint64_t packed = mast_translations_pack(data, SIZE);
    const char *error = NULL;
    if (packed >= SIZE || header[6] != 1 || !x86_unpacker) error = "original cache packer did not compress";
    if (!error) {
        const uint32_t *piece = (const uint32_t *)(data + INDEX);
        if (piece[1] != BYTES || x86_unpacker(decoded, BYTES, data + header[4], piece[3]) != BYTES)
            error = "cache unpacker failed";
        else for (int i = 0; i < BYTES; i++) if (decoded[i] != 0x5a) { error = "cache round-trip changed bytes"; break; }
    }
    if (!error && mast_translations_pack(data, packed) != packed) error = "already packed cache was packed again";
    free(data); free(decoded);
    if (error) return error;
    uint8_t empty[64] = {0};
    if (mast_translations_pack(empty, sizeof empty) != sizeof empty) return "empty cache changed";

    char directory[1024];
    const char *temporary = getenv("TMPDIR");
    if (!temporary || snprintf(directory, sizeof directory, "%s/mast-cache-XXXXXX", temporary) >= sizeof directory || !mkdtemp(directory))
        return "temporary cache folder failed";
    int folder = open(directory, O_RDONLY | O_DIRECTORY);
    if (folder < 0) { rmdir(directory); return "cache folder open failed"; }
    uint64_t handed = (uint64_t)(folder + TEST_DESCRIPTOR_OFFSET);
    const char *key = "0123456789abcdef0123456789abcdef0123456789abcdef0123456789abcdef-v1";
    char *old_limit = getenv("MAST_TRANSLATIONS_LIMIT");
    char *saved_limit = old_limit ? strdup(old_limit) : NULL;
    setenv("MAST_TRANSLATIONS_LIMIT", "1", 1);
    if (mast_translations_room(handed, "invalid-name", 1) != 0) error = "invalid cache name accepted";
    if (!error && mast_translations_room(handed, key, 2 << 20) != 0) error = "quota accepted oversized translation";
    if (!error && mast_translations_room(handed, key, 4096) != 1) error = "quota refused small translation";
    int fd = openat(folder, "unrelated-save.dat", O_CREAT | O_WRONLY, 0600);
    if (fd < 0) error = "unrelated file fixture failed";
    else { write(fd, "save", 4); close(fd); }
    mast_translations_room(handed, key, 2 << 20);
    struct stat st;
    if (!error && fstatat(folder, "unrelated-save.dat", &st, AT_SYMLINK_NOFOLLOW)) error = "quota removed unrelated file";
    unlinkat(folder, "unrelated-save.dat", 0);
    close(folder); rmdir(directory);
    if (saved_limit) { setenv("MAST_TRANSLATIONS_LIMIT", saved_limit, 1); free(saved_limit); }
    else unsetenv("MAST_TRANSLATIONS_LIMIT");
    return error;
}
