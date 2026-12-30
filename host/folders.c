// Copyright 2026 MetalSharp
// SPDX-License-Identifier: AGPL-3.0-only
//
// Game folders that the person added in Mast's app: several programs with names of their own, such as Launcher.exe, bin/Game.exe and
// tools/Settings.exe, that are one game. The app writes them down in `folders.conf`, beside the folder of containers, see app/CORE.md, and
// whoever opens a program in one of them, from the Finder, the app, an app of ~/Applications/Mast or `mast run`, comes through here.
// Every program in the folder has the folder's container and sees the whole folder as D:. One that is listed has its own arguments, and the
// folder in there that it starts in. Of folders in each other the innermost counts.
//
// Folders are compared by what they are and not by their names, so links and the size of letters make no difference. A folder that holds more
// than a game, such as the home, Downloads or a whole disk, is never one, whatever the file says: in the sandbox its programs could read and
// write all of it. This runs in the process that starts a program, and mast-host hears of the folder by MAST_FOLDER, see host/confine.c.

#include <fcntl.h>
#include <limits.h>
#include <pwd.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <unistd.h>
#include "include/mast.h"
#include "folders.h"

// host/confine.c: whether a folder, with its slash, may be a single program's, and how much of a program's path is D: in a folder that was added.
#ifndef MAST_IOS
extern size_t mast_folder_of_one(const char *path, size_t size);
extern size_t mast_folder_drive(const char *program, size_t size);
#endif

enum { MOST = 0x40000 };
enum { FITS = 0, NO_FOLDER = 1, TOO_WIDE = 2, IN_CONTAINER = 3 };

static const char *home(void) {
    const char *h = getenv("HOME");
    if (h && *h) return h;
    struct passwd *p = getpwuid(getuid());
    return p ? p->pw_dir : NULL;
}
// The folder of containers, as `containers` in runtime/src/launch.rt has it.
static int containers(char *to) {
    const char *given = getenv("MAST_CONTAINERS"), *h = home();
    int n = given && *given ? snprintf(to, PATH_MAX, "%s", given) : h ? snprintf(to, PATH_MAX, "%s/Library/Application Support/Mast/Containers", h) : -1;
    if (n < 1 || n >= PATH_MAX) return 0;
    while (n > 1 && to[n - 1] == '/') to[--n] = 0;
    return 1;
}
// The file's bytes with a zero after them, or NULL. Only the user's own file counts: a folder for tests may lie where others write.
static char *read_records(void) {
    char path[PATH_MAX + 16];
    if (!containers(path)) return NULL;
    char *slash = strrchr(path, '/');
    snprintf(slash ? slash + 1 : path, 16, "folders.conf");
    int f = open(path, O_RDONLY | O_CLOEXEC | O_NONBLOCK);
    if (f < 0) return NULL;
    struct stat st;
    char *text = NULL;
    if (!fstat(f, &st) && S_ISREG(st.st_mode) && st.st_uid == getuid() && st.st_size > 0 && st.st_size <= MOST && (text = malloc((size_t)st.st_size + 1))) {
        ssize_t n = read(f, text, (size_t)st.st_size);
        text[n > 0 ? n : 0] = 0;
    }
    close(f);
    return text;
}
// The next line that says something, cut in two at its first space, or NULL. Spaces at its end are a name's or an argument's.
static char *next_line(char **at, char **value) {
    while (**at) {
        char *line = *at, *end = line + strcspn(line, "\n");
        *at = *end ? end + 1 : end;
        if (end > line && end[-1] == '\r') end--;
        *end = 0;
        if (!*line || *line == '#') continue;
        char *space = strchr(line, ' ');
        *value = space ? space + 1 : end;
        if (space) *space = 0;
        return line;
    }
    return NULL;
}
static int version_one(char **at) {
    char *value, *word = next_line(at, &value);
    return word && !strcmp(word, "folders") && !strcmp(value, "1");
}
// An id as they are made for a program: 32 hexadecimal digits. So no file leads to `shared`.
static int made_id(const char *id) { return strlen(id) == 32 && strspn(id, "0123456789abcdef") == 32; }
// A path from the folder on that stays in it.
static int stays_in(const char *path) {
    if (!*path || *path == '/' || strlen(path) > 1024 || strpbrk(path, "\\:")) return 0;
    for (const char *p = path; p; p = strchr(p, '/'), p = p ? p + 1 : NULL) if (!strncmp(p, "..", 2)) return 0;
    return 1;
}

static int within(const char *path, const char *folder) { size_t n = strlen(folder); return !strncmp(path, folder, n) && (path[n] == '/' || !path[n]); }
// Whether a folder may be a game's. `real` is without links.
static int64_t fits(const char *real) {
    char at[PATH_MAX], other[PATH_MAX];
    struct stat st;
    if (stat(real, &st) || !S_ISDIR(st.st_mode)) return NO_FOLDER;
    size_t size = strlen(real);
    if (size + 2 > sizeof at) return TOO_WIDE;
    if (containers(at) && realpath(at, other)) { if (within(real, other)) return IN_CONTAINER; if (within(other, real)) return TOO_WIDE; }
    if (within(real, "/System")) return TOO_WIDE;
#ifdef MAST_IOS
    const char *app_home = home();
    if (!app_home || !realpath(app_home, other) || !within(real, other)) return TOO_WIDE;
#else
    snprintf(at, sizeof at, "%s/", real);
    if (!mast_folder_of_one(at, size + 1)) return TOO_WIDE;
#endif
    // The person's folders may be links to another disk, and nothing above one of them is a game's either.
    static const char *const shared[] = { "", "/Desktop", "/Documents", "/Downloads", "/Movies", "/Music", "/Pictures", "/Public", "/Library", "/Applications",
        "/Library/Mobile Documents/com~apple~CloudDocs", "/Library/Mobile Documents/com~apple~CloudDocs/Desktop", "/Library/Mobile Documents/com~apple~CloudDocs/Documents",
        "/Library/Mobile Documents/com~apple~CloudDocs/Downloads" };
    const char *h = home();
    for (size_t i = 0; h && i < sizeof shared / sizeof *shared; i++)
        if (snprintf(at, sizeof at, "%s%s", h, shared[i]) < (int)sizeof at && realpath(at, other) && within(other, real)) return TOO_WIDE;
    // What apps keep in the Library has a folder for each app, with others' below that: Library/Application Support/Steam is no game.
    if (h && snprintf(at, sizeof at, "%s/Library", h) < (int)sizeof at && realpath(at, other) && within(real, other)) {
        int below = 0;
        for (const char *p = real + strlen(other); *p; p++) below += *p == '/';
        if (below < 3) return TOO_WIDE;
    }
    return FITS;
}
// 0 if a folder may be added as a game's, or why not, see above.
int64_t mast_folder_fits(const char *path) {
    char real[PATH_MAX];
    return path && realpath(path, real) ? fits(real) : NO_FOLDER;
}

static int is_same(const struct stat *a, const struct stat *b) { return a->st_dev == b->st_dev && a->st_ino == b->st_ino; }

// The folder that a program is in, if the person added it: how much of the program's path it is, without the slash, or 0. The path is one
// without links. `to`, which may be NULL, has `size` bytes and gets the address of the container's id, that of the folder to start in as the
// program sees it, or 0, and those of its arguments up to a 0. The texts are behind them.
uint64_t mast_folder_find(const char *program, uint64_t *to, uint64_t size) {
    if (to && size < MAST_FOLDER_SLOTS * sizeof *to + 33) return 0;
    char *text = program ? read_records() : NULL, *at = text, *word, *value;
    if (!text) return 0;
    // `next_line` cuts what it reads, and the lines of the folder that counts are read once more.
    char *whole = strdup(text);
    if (!whole) { free(text); return 0; }
    char path[PATH_MAX];
    size_t found = 0;
    char *record = NULL; // the lines after the one that names the folder
    // For each record, how deep on the program's way it is. Those above the best so far needn't be looked at.
    if (version_one(&at) && strlen(program) < sizeof path) while ((word = next_line(&at, &value))) {
        struct stat folder, above;
        if (strcmp(word, "folder") || *value != '/' || stat(value, &folder)) continue;
        for (size_t n = strlen(program); n > found + 1;) {
            while (--n > found && program[n] != '/') {}
            if (n <= found) break;
            memcpy(path, program, n);
            path[n] = 0;
            if (stat(path, &above) || !is_same(&folder, &above)) continue;
            // One without a container says nothing, and one that is too wide neither.
            char *look = at;
            size_t skip = strspn(look, "\r\n");
            if (!strncmp(look + skip, "container ", 10) && fits(path) == FITS) { found = n; record = whole + (at - text); }
            break;
        }
    }
    if (!found) { free(text); free(whole); return 0; }

    char *id = NULL, *work = NULL, *arguments[MAST_FOLDER_ARGUMENTS];
    int count = 0, own = 0;
    struct stat it, listed;
    int there = !stat(program, &it);
    memcpy(path, program, found);
    at = record;
    while ((word = next_line(&at, &value)) && strcmp(word, "folder")) {
        if (!strcmp(word, "container")) { if (!id) id = value; }
        else if (!strcmp(word, "program")) own = there && stays_in(value) && found + strlen(value) + 2 < sizeof path && (snprintf(path + found, sizeof path - found, "/%s", value), !stat(path, &listed)) && is_same(&it, &listed);
        else if (own && !strcmp(word, "work") && stays_in(value)) work = value;
        else if (own && !strcmp(word, "argument") && count < MAST_FOLDER_ARGUMENTS) arguments[count++] = value;
    }
    if (!id || !made_id(id)) found = 0;
    if (found && to) {
        uint64_t *slot = to;
        char *into = (char *)(to + MAST_FOLDER_SLOTS), *end = (char *)to + size;
        #define PUT(...) ({ int n_ = snprintf(into, (size_t)(end - into), __VA_ARGS__); char *was_ = into; int whole_ = n_ >= 0 && n_ < end - into; if (whole_) into += n_ + 1; whole_ ? (uint64_t)(uintptr_t)was_ : 0; })
        memset(to, 0, MAST_FOLDER_SLOTS * sizeof *to);
        *slot++ = PUT("%s", id);
        if (work) {
            // D: may begin above the folder, and then has its name.
            size_t top = found + 1;
#ifndef MAST_IOS
            top = mast_folder_drive(program, top);
#endif
            uint64_t seen = PUT("D:\\%.*s%s", top <= found ? (int)(found + 1 - top) : 0, program + top, strcmp(work, ".") ? work : "");
            for (char *c = seen ? (char *)(uintptr_t)seen : ""; *c; c++) if (*c == '/') *c = '\\';
            *slot = seen;
        }
        slot++;
        for (int i = 0; i < count; i++) { uint64_t one = PUT("%s", arguments[i]); if (one) *slot++ = one; }
        #undef PUT
    }
    free(text);
    free(whole);
    return found;
}

#ifndef MAST_IOS
mast_status mast_folder_container(const char *exe_path, mast_container **out) {
    char real[PATH_MAX];
    if (!exe_path || !out) return MAST_INVALID_ARGUMENT;
    *out = NULL;
    return realpath(exe_path, real) && mast_folder_find(real, NULL, 0) ? mast_container_for(real, out) : MAST_NOT_FOUND;
}
#endif

// `mast folders`: a line for each, with its container, its place, and why it doesn't count, if so.
int64_t mast_folders_tell(void) {
    char *text = read_records(), *at = text, *word, *value, *folder = NULL;
    if (text && version_one(&at)) while ((word = next_line(&at, &value))) {
        if (!strcmp(word, "folder")) folder = value;
        if (strcmp(word, "container") || !folder) continue;
        int64_t why = mast_folder_fits(folder);
        printf("%s  %s%s\n", value, folder, why == NO_FOLDER ? "  (isn't there)" : why || !made_id(value) ? "  (not used: it is no single game's folder)" : "");
        folder = NULL;
    }
    fflush(stdout);
    free(text);
    return 0;
}
