// SPDX-License-Identifier: AGPL-3.0-only
// End-to-end probe for the Windows guest. Public API contract:
// learn.microsoft.com/windows/win32/api/winbase/nf-winbase-readdirectorychangesw
// learn.microsoft.com/windows/win32/api/fileapi/nf-fileapi-findfirstchangenotificationw
#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#include <stdio.h>
#include <wchar.h>

static WCHAR root[MAX_PATH], first[MAX_PATH], second[MAX_PATH];
static int failed;
static void check(int ok, const char *what) {
    if (!ok) { fprintf(stderr, "FAIL %s (error %lu)\n", what, GetLastError()); failed = 1; }
}
static int put(const WCHAR *path, const char *text) {
    HANDLE file = CreateFileW(path, GENERIC_WRITE, FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE, NULL, CREATE_ALWAYS, 0, NULL);
    if (file == INVALID_HANDLE_VALUE) return 0;
    DWORD written = 0;
    int ok = WriteFile(file, text, (DWORD)strlen(text), &written, NULL) && written == strlen(text);
    CloseHandle(file);
    return ok;
}
static int contains(const BYTE *bytes, DWORD size, DWORD action, const WCHAR *name) {
    DWORD offset = 0;
    size_t n = wcslen(name) * sizeof(WCHAR);
    while (offset + 12 <= size) {
        const FILE_NOTIFY_INFORMATION *item = (const void *)(bytes + offset);
        if (item->FileNameLength > size - offset - 12) return 0;
        if (item->Action == action && item->FileNameLength == n && !memcmp(item->FileName, name, n)) return 1;
        if (!item->NextEntryOffset || item->NextEntryOffset > size - offset) break;
        offset += item->NextEntryOffset;
    }
    return 0;
}
static void notification(HANDLE directory, DWORD wanted, const WCHAR *name, int action) {
    OVERLAPPED request = {0};
    request.hEvent = CreateEventW(NULL, TRUE, FALSE, NULL);
    if (!request.hEvent) { check(0, "notification event"); return; }
    union { ULONGLONG aligned; BYTE data[16384]; } buffer;
    ULONGLONG deadline = GetTickCount64() + 5000;
    int found = 0, performed = 0;
    while (!found && GetTickCount64() < deadline) {
        ResetEvent(request.hEvent);
        if (!ReadDirectoryChangesW(directory, buffer.data, sizeof buffer.data, FALSE,
                FILE_NOTIFY_CHANGE_FILE_NAME | FILE_NOTIFY_CHANGE_SIZE | FILE_NOTIFY_CHANGE_LAST_WRITE,
                NULL, &request, NULL)) { check(0, "ReadDirectoryChangesW"); break; }
        if (!performed) {
            performed = 1;
            if (action == 1) check(put(first, "created"), "create notification file");
            else if (action == 2) check(put(first, "changed and extended"), "modify notification file");
            else if (action == 3) check(MoveFileW(first, second), "rename notification file");
            else if (action == 4) check(DeleteFileW(second), "remove notification file");
        }
        DWORD remaining = (DWORD)(deadline > GetTickCount64() ? deadline - GetTickCount64() : 0);
        if (WaitForSingleObject(request.hEvent, remaining) != WAIT_OBJECT_0) {
            CancelIoEx(directory, &request);
            DWORD ignored;
            GetOverlappedResult(directory, &request, &ignored, TRUE);
            break;
        }
        DWORD got = 0;
        if (!GetOverlappedResult(directory, &request, &got, FALSE)) { check(0, "notification completion"); break; }
        found = contains(buffer.data, got, wanted, name);
    }
    check(found, "expected notification action/name");
    CloseHandle(request.hEvent);
}
int main(void) {
    WCHAR temporary[MAX_PATH];
    if (!GetTempPathW(MAX_PATH, temporary)) return 1;
    int n = _snwprintf(root, MAX_PATH, L"%lsMastNotifications-%lu-%llu", temporary, GetCurrentProcessId(), (unsigned long long)GetTickCount64());
    if (n < 0 || n >= MAX_PATH) return 1;
    n = _snwprintf(first, MAX_PATH, L"%ls\\first.txt", root);
    if (n < 0 || n >= MAX_PATH) return 1;
    n = _snwprintf(second, MAX_PATH, L"%ls\\renamed.txt", root);
    if (n < 0 || n >= MAX_PATH || !CreateDirectoryW(root, NULL)) return 1;
    HANDLE directory = CreateFileW(root, FILE_LIST_DIRECTORY, FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE,
        NULL, OPEN_EXISTING, FILE_FLAG_BACKUP_SEMANTICS | FILE_FLAG_OVERLAPPED, NULL);
    if (directory == INVALID_HANDLE_VALUE) { RemoveDirectoryW(root); return 1; }
    notification(directory, FILE_ACTION_ADDED, L"first.txt", 1);
    notification(directory, FILE_ACTION_MODIFIED, L"first.txt", 2);
    notification(directory, FILE_ACTION_RENAMED_NEW_NAME, L"renamed.txt", 3);
    notification(directory, FILE_ACTION_REMOVED, L"renamed.txt", 4);
    CloseHandle(directory);
    check(put(first, "metadata"), "metadata file");
    HANDLE attributes = FindFirstChangeNotificationW(root, FALSE, FILE_NOTIFY_CHANGE_ATTRIBUTES);
    HANDLE size = FindFirstChangeNotificationW(root, FALSE, FILE_NOTIFY_CHANGE_SIZE);
    if (attributes == INVALID_HANDLE_VALUE || size == INVALID_HANDLE_VALUE) {
        check(0, "independent notification masks");
    } else {
        check(SetFileAttributesW(first, FILE_ATTRIBUTE_HIDDEN | FILE_ATTRIBUTE_SYSTEM), "change file attributes");
        check(WaitForSingleObject(attributes, 5000) == WAIT_OBJECT_0, "attribute watch signaled");
        check(WaitForSingleObject(size, 500) == WAIT_TIMEOUT, "attribute change ignored by size watch");
        check(SetFileAttributesW(first, FILE_ATTRIBUTE_NORMAL), "restore file attributes");
        check(put(first, "a larger value"), "change file size");
        check(WaitForSingleObject(size, 5000) == WAIT_OBJECT_0, "size watch signaled");
    }
    if (attributes != INVALID_HANDLE_VALUE) FindCloseChangeNotification(attributes);
    if (size != INVALID_HANDLE_VALUE) FindCloseChangeNotification(size);
    DeleteFileW(first);
    HANDLE notice = FindFirstChangeNotificationW(root, FALSE, FILE_NOTIFY_CHANGE_FILE_NAME);
    if (notice == INVALID_HANDLE_VALUE) check(0, "FindFirstChangeNotificationW");
    else {
        check(put(first, "classic"), "classic notification file");
        check(WaitForSingleObject(notice, 5000) == WAIT_OBJECT_0, "classic notification signal");
        check(FindNextChangeNotification(notice), "classic notification rearm");
        check(DeleteFileW(first), "classic notification delete");
        check(WaitForSingleObject(notice, 5000) == WAIT_OBJECT_0, "classic notification second signal");
        check(FindCloseChangeNotification(notice), "classic notification close");
    }
    DeleteFileW(first); DeleteFileW(second); RemoveDirectoryW(root);
    if (!failed) puts("Windows notification API probe passed");
    return failed;
}
