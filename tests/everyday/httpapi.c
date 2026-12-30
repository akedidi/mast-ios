// Copyright 2026 MetalSharp
// SPDX-License-Identifier: AGPL-3.0-only
//
// httpapi.dll: a server, and clients of it over sockets in the same program, which send every byte themselves.
#include <winsock2.h>
#include <windows.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#define CHECK(x) do { checks++; if (!(x)) { failed++; printf("  %d: %s\n", __LINE__, #x); } } while (0)
#define IS(x, want) do { checks++; ULONG got_ = (x); if (got_ != (ULONG)(want)) { failed++; printf("  %d: %s is %lu\n", __LINE__, #x, got_); } } while (0)
static int checks, failed;
typedef ULONGLONG Id;
typedef struct { USHORT size; const char *value; } Known;
typedef struct { USHORT name_size, value_size; const char *name, *value; } Other;
typedef struct { ULONG kind; union { struct { void *at; ULONG size; } memory; struct { ULONGLONG from, size; HANDLE file; } file; struct { USHORT size; const WCHAR *name; } fragment; }; } Chunk;
typedef struct {
    ULONG flags; Id connection, id; ULONGLONG context; USHORT major, minor; ULONG verb; USHORT unknown_verb_size, raw_size; const char *unknown_verb, *raw;
    USHORT url_size, host_size, path_size, query_size; const WCHAR *url, *host, *path, *query;
    struct sockaddr *remote, *local;
    USHORT others_count; Other *others; USHORT trailers_count; Other *trailers; Known known[41];
    ULONGLONG received; USHORT chunk_count; Chunk *chunks; Id raw_connection; void *ssl;
} Request1;
typedef struct { Request1 r; USHORT info_count; void *info; } Request;
typedef struct { ULONG kind, size; void *info; } Info;
typedef struct { ULONG id, flags; USHORT count; Known *values; } Multiple;
typedef struct { ULONG flags; USHORT major, minor, code, reason_size; const char *reason; USHORT others_count; Other *others; USHORT trailers_count; Other *trailers; Known known[30]; USHORT chunk_count; Chunk *chunks; } Response1;
typedef struct { Response1 r; USHORT info_count; Info *info; } Response;
typedef union { struct { USHORT major, minor; } v; ULONG n; } Version;
#define ALL(X) X(HttpInitialize, (ULONG, ULONG, void *)) X(HttpTerminate, (ULONG, void *)) X(HttpCreateHttpHandle, (HANDLE *, ULONG)) X(HttpAddUrl, (HANDLE, const WCHAR *, void *)) \
    X(HttpRemoveUrl, (HANDLE, const WCHAR *)) X(HttpCreateRequestQueue, (ULONG, const WCHAR *, void *, ULONG, HANDLE *)) X(HttpCloseRequestQueue, (HANDLE)) X(HttpShutdownRequestQueue, (HANDLE)) \
    X(HttpCreateServerSession, (ULONG, Id *, ULONG)) X(HttpCloseServerSession, (Id)) X(HttpCreateUrlGroup, (Id, Id *, ULONG)) X(HttpCloseUrlGroup, (Id)) X(HttpAddUrlToUrlGroup, (Id, const WCHAR *, ULONGLONG, ULONG)) \
    X(HttpRemoveUrlFromUrlGroup, (Id, const WCHAR *, ULONG)) X(HttpSetUrlGroupProperty, (Id, ULONG, void *, ULONG)) X(HttpQueryUrlGroupProperty, (Id, ULONG, void *, ULONG, ULONG *)) \
    X(HttpSetServerSessionProperty, (Id, ULONG, void *, ULONG)) X(HttpSetRequestQueueProperty, (HANDLE, ULONG, void *, ULONG, ULONG, void *)) X(HttpQueryRequestQueueProperty, (HANDLE, ULONG, void *, ULONG, ULONG, ULONG *, void *)) \
    X(HttpReceiveHttpRequest, (HANDLE, Id, ULONG, void *, ULONG, ULONG *, OVERLAPPED *)) X(HttpReceiveRequestEntityBody, (HANDLE, Id, ULONG, void *, ULONG, ULONG *, OVERLAPPED *)) \
    X(HttpSendHttpResponse, (HANDLE, Id, ULONG, void *, void *, ULONG *, void *, ULONG, OVERLAPPED *, void *)) X(HttpSendResponseEntityBody, (HANDLE, Id, ULONG, USHORT, Chunk *, ULONG *, void *, ULONG, OVERLAPPED *, void *)) \
    X(HttpWaitForDisconnect, (HANDLE, Id, OVERLAPPED *)) X(HttpCancelHttpRequest, (HANDLE, Id, OVERLAPPED *)) X(HttpAddFragmentToCache, (HANDLE, const WCHAR *, Chunk *, void *, OVERLAPPED *)) \
    X(HttpReadFragmentFromCache, (HANDLE, const WCHAR *, void *, void *, ULONG, ULONG *, OVERLAPPED *)) X(HttpFlushResponseCache, (HANDLE, const WCHAR *, ULONG, OVERLAPPED *)) \
    X(HttpSetServiceConfiguration, (HANDLE, ULONG, void *, ULONG, OVERLAPPED *)) X(HttpDeleteServiceConfiguration, (HANDLE, ULONG, void *, ULONG, OVERLAPPED *)) \
    X(HttpQueryServiceConfiguration, (HANDLE, ULONG, void *, ULONG, void *, ULONG, ULONG *, OVERLAPPED *)) X(HttpPrepareUrl, (void *, ULONG, const WCHAR *, WCHAR **)) \
    X(HttpFindUrlGroupId, (const WCHAR *, HANDLE, Id *)) X(HttpWaitForDemandStart, (HANDLE, OVERLAPPED *))
#define X(name, args) static ULONG (WINAPI *name) args;
ALL(X)
#undef X
static USHORT port;
static WCHAR text[300];
static const WCHAR *url(const char *host, const char *path) { wsprintfW(text, L"http://%hs:%u%hs", host, port, path); return text; }

static SOCKET dial(void) {
    SOCKET c = socket(AF_INET, SOCK_STREAM, 0); struct sockaddr_in a = {AF_INET, htons(port)}; a.sin_addr.s_addr = htonl(INADDR_LOOPBACK);
    int limit = 10000; setsockopt(c, SOL_SOCKET, SO_RCVTIMEO, (char *)&limit, 4);
    if (connect(c, (void *)&a, sizeof a)) { closesocket(c); return INVALID_SOCKET; }
    return c;
}
static void say(SOCKET c, const char *t) { CHECK(send(c, t, strlen(t), 0) == (int)strlen(t)); }
static char heard[300000];
// The next answer: its head and as much body as its length says, or until the end of the connection.
static int hear(SOCKET c, int bare) {
    int n = 0, want = -1; memset(heard, 0, sizeof heard);
    for (;;) {
        char *end = strstr(heard, "\r\n\r\n");
        if (end && want < 0) { char *l = strstr(heard, "Content-Length: "); want = end + 4 - heard + (l && l < end && !bare ? atoi(l + 16) : bare || !strstr(heard, "Connection: close") ? 0 : 1000000); }
        if (want >= 0 && n >= want) return n;
        int r = recv(c, heard + n, want >= 0 && want < 1000000 ? want - n : 1, 0);
        if (r <= 0) return n;
        n += r;
    }
}
static int begins(const char *t) { return !strncmp(heard, t, strlen(t)); }
static int ends(const char *t) { size_t n = strlen(heard), m = strlen(t); return n >= m && !strcmp(heard + n - m, t); }
static int closed(SOCKET c) { char b; int r = recv(c, &b, 1, 0); return r == 0 || (r < 0 && WSAGetLastError() == WSAECONNRESET); }

static __attribute__((aligned(8))) BYTE room[70000];
#define R ((Request *)room)
static ULONG take(HANDLE q, ULONG flags) { ULONG n = 0; memset(room, 0, sizeof room); return HttpReceiveHttpRequest(q, 0, flags, room, sizeof room, &n, 0); }
static ULONG answer(HANDLE q, Id id, ULONG flags, USHORT code, const char *reason, const char *body) {
    Response a; memset(&a, 0, sizeof a); Chunk c = {0}; ULONG n = 0;
    a.r.code = code; a.r.reason = reason; a.r.reason_size = strlen(reason);
    if (body) { c.memory.at = (void *)body; c.memory.size = strlen(body); a.r.chunk_count = 1; a.r.chunks = &c; }
    a.r.known[12].value = "text/plain"; a.r.known[12].size = 10;
    ULONG e = HttpSendHttpResponse(q, id, flags, &a, 0, &n, 0, 0, 0, 0);
    if (!e) CHECK(n > 0);
    return e;
}
static int wide_is(const WCHAR *at, USHORT size, const WCHAR *want) { return size == 2 * lstrlenW(want) && !memcmp(at, want, size); }

static void simple(HANDLE q) {
    SOCKET c = dial(); CHECK(c != INVALID_SOCKET);
    char t[1000]; WCHAR w[300];
    sprintf(t, "GET /App/a%%20b/../%%C3%%BC/./x.txt?q=1&r=%%41 HTTP/1.1\r\nHost: LocalHost:%u\r\nX-One: 1\r\nx-one:  2 \r\nAccept: a\r\nAccept: b\r\nCookie: c=1\r\nCookie: d=2\r\n\r\n", port);
    // The head comes in pieces.
    for (char *p = t; *p; p += 7) { int n = min(7, (int)strlen(p)); send(c, p, n, 0); if (p - t < 50) Sleep(2); }
    IS(take(q, 0), 0);
    CHECK(R->r.verb == 4 && R->r.major == 1 && R->r.minor == 1 && R->r.flags == 0 && R->r.context == 0x1122334455667788ull && R->r.unknown_verb_size == 0);
    CHECK(R->r.raw_size == strlen("/App/a%20b/../%C3%BC/./x.txt?q=1&r=%41") && !memcmp(R->r.raw, "/App/a%20b/../%C3%BC/./x.txt?q=1&r=%41", R->r.raw_size + 1));
    wsprintfW(w, L"http://LocalHost:%u/App/\xFC/x.txt?q=1&r=%%41", port);
    CHECK(wide_is(R->r.url, R->r.url_size, w) && R->r.url[lstrlenW(w)] == 0);
    CHECK(R->r.host == R->r.url + 7 && R->r.path == R->r.host + R->r.host_size / 2 && wide_is(R->r.path, R->r.path_size, L"/App/\xFC/x.txt") && wide_is(R->r.query, R->r.query_size, L"?q=1&r=%41"));
    CHECK(R->r.others_count == 2 && R->r.others[0].name_size == 5 && !strcmp(R->r.others[0].name, "X-One") && R->r.others[1].value_size == 1 && !strcmp(R->r.others[1].value, "2"));
    CHECK(R->r.known[20].size == 4 && !strcmp(R->r.known[20].value, "a, b") && !strcmp(R->r.known[25].value, "c=1; d=2") && R->r.known[1].size == 0 && !R->r.known[1].value);
    struct sockaddr_in *a = (void *)R->r.local, *b = (void *)R->r.remote;
    CHECK(a->sin_family == AF_INET && a->sin_port == htons(port) && a->sin_addr.s_addr == htonl(INADDR_LOOPBACK) && b->sin_family == AF_INET && b->sin_port != a->sin_port);
    CHECK(R->r.received == strlen(t) && R->r.chunk_count == 0 && !R->info_count);
    ULONG n = 0; char small[8];
    IS(HttpReceiveRequestEntityBody(q, R->r.id, 0, small, 8, &n, 0), ERROR_HANDLE_EOF);
    IS(answer(q, R->r.id + 1000, 0, 200, "OK", "hello"), ERROR_CONNECTION_INVALID);
    Id id = R->r.id, connection = R->r.connection;
    IS(answer(q, id, 0, 200, "Fine", "hello"), 0);
    IS(answer(q, id, 0, 200, "Fine", "hello"), ERROR_CONNECTION_INVALID);
    hear(c, 0);
    CHECK(begins("HTTP/1.1 200 Fine\r\n") && ends("\r\n\r\nhello") && strstr(heard, "\r\nContent-Type: text/plain\r\n") && strstr(heard, "\r\nContent-Length: 5\r\n") && strstr(heard, "\r\nServer: Microsoft-HTTPAPI/2.0\r\n"));
    char *date = strstr(heard, "\r\nDate: "); CHECK(date && date[8 + 3] == ',' && !memcmp(date + 8 + 25, " GMT\r\n", 6) && !strstr(heard, "Connection:"));
    if (date) { SYSTEMTIME now; GetSystemTime(&now); static const char *days[] = {"Sun", "Mon", "Tue", "Wed", "Thu", "Fri", "Sat"}; CHECK(!memcmp(date + 8, days[now.wDayOfWeek], 3) || now.wHour == 0); CHECK(atoi(date + 8 + 5) == now.wDay || now.wHour == 0); }
    // The same connection again, a method that has no number, and HEAD, which gets no body; both sent at once.
    sprintf(t, "FROB /app/ HTTP/1.1\r\nHost: localhost:%u\r\n\r\nHEAD /app HTTP/1.1\r\nHost: localhost:%u\r\n\r\n", port, port);
    say(c, t);
    IS(take(q, 0), 0);
    CHECK(R->r.verb == 1 && R->r.unknown_verb_size == 4 && !strcmp(R->r.unknown_verb, "FROB") && R->r.connection == connection && R->r.id != id && R->r.query_size == 0 && !R->r.query);
    IS(answer(q, R->r.id, 0, 204, "No Content", 0), 0);
    hear(c, 0); CHECK(begins("HTTP/1.1 204 No Content\r\n") && !strstr(heard, "Content-Length") && ends("\r\n\r\n"));
    IS(take(q, 0), 0);
    CHECK(R->r.verb == 5);
    IS(answer(q, R->r.id, 0, 200, "OK", "not sent"), 0);
    hear(c, 1); CHECK(strstr(heard, "\r\nContent-Length: 8\r\n") && ends("\r\n\r\n"));
    // An old client, and one that says that it closes: the connection ends with the answer.
    say(c, "GET /app/ HTTP/1.0\r\nHost: localhost\r\n\r\n");
    IS(take(q, 0), 0);
    CHECK(R->r.minor == 0); wsprintfW(w, L"http://localhost:80/app/"); CHECK(wide_is(R->r.url, R->r.url_size, w));
    IS(answer(q, R->r.id, 0, 200, "OK", "x"), 0);
    hear(c, 0); CHECK(strstr(heard, "\r\nConnection: close\r\n") && ends("\r\n\r\nx") && closed(c));
    closesocket(c);
}

static void bodies(HANDLE q) {
    char t[600]; ULONG n; char small[4]; static char big[200001];
    SOCKET c = dial();
    sprintf(t, "POST /app/ HTTP/1.1\r\nHost: localhost:%u\r\nContent-Length: 10\r\n\r\n01234", port); say(c, t);
    IS(take(q, 0), 0);
    CHECK(R->r.flags == 1 && R->r.verb == 6);
    IS(HttpReceiveRequestEntityBody(q, R->r.id, 0, small, 4, &n, 0), 0); CHECK(n == 4 && !memcmp(small, "0123", 4));
    IS(HttpReceiveRequestEntityBody(q, R->r.id, 0, small, 4, &n, 0), 0); CHECK(n == 1 && small[0] == '4');
    // One that waits for what the client sends later, and one that ends before its buffer is full.
    OVERLAPPED o = {0}; o.hEvent = CreateEventA(0, 1, 0, 0);
    IS(HttpReceiveRequestEntityBody(q, R->r.id, 1, big, 100, 0, &o), ERROR_IO_PENDING);
    CHECK(WaitForSingleObject(o.hEvent, 20) == WAIT_TIMEOUT);
    say(c, "56"); Sleep(10); say(c, "789");
    CHECK(GetOverlappedResult(q, &o, &n, 1) && n == 5 && !memcmp(big, "56789", 5));
    IS(HttpReceiveRequestEntityBody(q, R->r.id, 0, big, 100, 0, &o), ERROR_IO_PENDING);
    CHECK(!GetOverlappedResult(q, &o, &n, 1) && GetLastError() == ERROR_HANDLE_EOF);
    IS(answer(q, R->r.id, 0, 200, "OK", ""), 0);
    hear(c, 0); CHECK(strstr(heard, "\r\nContent-Length: 0\r\n") != 0);
    // In chunks, with an extension and a trailer, and copied with the request.
    sprintf(t, "POST /app/ HTTP/1.1\r\nHost: localhost:%u\r\nTransfer-Encoding: chunked\r\n\r\n4;a=b\r\nWiki\r\n5\r\npedia\r\n0\r\nX: y\r\n\r\n", port); say(c, t); Sleep(20);
    IS(take(q, 1), 0);
    CHECK(R->r.flags == 0 && R->r.chunk_count == 1 && R->r.chunks->kind == 0 && R->r.chunks->memory.size == 9 && !memcmp(R->r.chunks->memory.at, "Wikipedia", 9));
    IS(answer(q, R->r.id, 0, 200, "OK", "1"), 0); hear(c, 0); CHECK(ends("1"));
    // The client that waits for a 100.
    sprintf(t, "PUT /app/ HTTP/1.1\r\nHost: localhost:%u\r\nContent-Length: 3\r\nExpect: 100-continue\r\n\r\n", port); say(c, t);
    IS(take(q, 0), 0); CHECK(R->r.verb == 7 && !strcmp(R->r.known[26].value, "100-continue"));
    IS(HttpReceiveRequestEntityBody(q, R->r.id, 0, big, 100, 0, &o), ERROR_IO_PENDING);
    hear(c, 1); CHECK(!strcmp(heard, "HTTP/1.1 100 Continue\r\n\r\n")); say(c, "abc");
    CHECK(GetOverlappedResult(q, &o, &n, 1) && n == 3 && !memcmp(big, "abc", 3));
    // An answer whose length is told, in parts: memory, a part of a file, a fragment; then the rest with another call.
    char path[MAX_PATH], where[MAX_PATH]; GetTempPathA(MAX_PATH, where); GetTempFileNameA(where, "htt", 0, path);
    HANDLE f = CreateFileA(path, GENERIC_READ | GENERIC_WRITE, 0, 0, CREATE_ALWAYS, FILE_FLAG_DELETE_ON_CLOSE, 0);
    for (int i = 0; i < 200000; i++) big[i] = 'a' + i % 23;
    CHECK(WriteFile(f, big, 200000, &n, 0) && n == 200000);
    Chunk k = {0}; k.memory.at = "kept"; k.memory.size = 4; WCHAR name[100]; lstrcpyW(name, url("localhost", "/app/frag"));
    IS(HttpAddFragmentToCache(q, name, &k, 0, 0), 0);
    IS(HttpReadFragmentFromCache(q, name, 0, small, 2, &n, 0), ERROR_MORE_DATA); CHECK(n == 4);
    IS(HttpReadFragmentFromCache(q, name, 0, small, 4, &n, 0), 0); CHECK(!memcmp(small, "kept", 4));
    Chunk parts[3]; memset(parts, 0, sizeof parts); parts[0].memory.at = "<"; parts[0].memory.size = 1; parts[1].kind = 1; parts[1].file.from = 100; parts[1].file.size = ~0ull; parts[1].file.file = f;
    parts[2].kind = 2; parts[2].fragment.size = 2 * lstrlenW(name); parts[2].fragment.name = name;
    Response a; memset(&a, 0, sizeof a); a.r.code = 200; a.r.chunk_count = 3; a.r.chunks = parts; a.r.known[11].value = "199906"; a.r.known[11].size = 6;
    a.r.known[26].value = "Mine/1"; a.r.known[26].size = 6; Other more = {3, 1, "X-A", "b"}; a.r.others = &more; a.r.others_count = 1;
    Known cookies[2] = {{3, "a=1"}, {3, "b=2"}}; Multiple m = {27, 0, 2, cookies}; Info info = {0, sizeof m, &m}; a.info = &info; a.info_count = 1;
    IS(HttpSendHttpResponse(q, R->r.id, 2, &a, 0, 0, 0, 0, &o, 0), ERROR_IO_PENDING);
    parts[0].memory.at = ">";
    hear(c, 1);
    CHECK(strstr(heard, "\r\nServer: Mine/1 Microsoft-HTTPAPI/2.0\r\n") && strstr(heard, "\r\nX-A: b\r\n") && strstr(heard, "\r\nSet-Cookie: a=1\r\nSet-Cookie: b=2\r\n") && !strstr(heard, "Connection"));
    int got = 0; while (got < 199905) { int r = recv(c, heard + got, 199905 - got, 0); if (r <= 0) break; got += r; }
    CHECK(got == 199905 && heard[0] == '<' && !memcmp(heard + 1, big + 100, 199900) && !memcmp(heard + 199901, "kept", 4));
    CHECK(GetOverlappedResult(q, &o, &n, 1) && n > 199905);
    CloseHandle(f);
    Chunk last = {0}; last.memory.at = "!"; last.memory.size = 1;
    IS(HttpSendResponseEntityBody(q, R->r.id, 0, 1, &last, &n, 0, 0, 0, 0), 0); CHECK(n == 1 && recv(c, small, 1, 0) == 1 && small[0] == '!');
    IS(HttpFlushResponseCache(q, url("localhost", "/app/"), 1, 0), 0); IS(HttpReadFragmentFromCache(q, name, 0, small, 4, &n, 0), ERROR_FILE_NOT_FOUND);
    // One whose length nobody tells ends with the connection.
    sprintf(t, "GET /app/ HTTP/1.1\r\nHost: localhost:%u\r\n\r\n", port); say(c, t);
    IS(take(q, 0), 0);
    IS(answer(q, R->r.id, 2, 200, "OK", "one "), 0);
    IS(HttpSendResponseEntityBody(q, R->r.id, 2, 1, &last, &n, 0, 0, 0, 0), 0);
    IS(HttpSendResponseEntityBody(q, R->r.id, 1, 0, 0, &n, 0, 0, 0, 0), 0);
    hear(c, 0); CHECK(strstr(heard, "\r\nConnection: close\r\n") && ends("\r\n\r\none !") && closed(c));
    closesocket(c); CloseHandle(o.hEvent);
}

// What no program gets to see.
static void wrong(void) {
    static const struct { const char *head, *code; } list[] = {
        {"GET /other HTTP/1.1\r\nHost: localhost:PORT\r\n\r\n", "404"}, {"GET /application HTTP/1.1\r\nHost: localhost:PORT\r\n\r\n", "404"}, {"GET /app/ HTTP/1.1\r\nHost: elsewhere:PORT\r\n\r\n", "400"},
        {"GET /app/ HTTP/1.1\r\n\r\n", "400"}, {"GET /app/\r\n\r\n", "400"}, {"GET /app/ HTTP/2.0\r\nHost: a\r\n\r\n", "505"}, {"GET /app/%zz HTTP/1.1\r\nHost: localhost\r\n\r\n", "400"}, {"GET /app/%00 HTTP/1.1\r\nHost: localhost\r\n\r\n", "400"},
        {"GET /app/ HTTP/1.1\r\nHost: localhost\r\n folded: x\r\n\r\n", "400"}, {"GET /app/ HTTP/1.1\r\nHost: localhost\r\nBad Name: x\r\n\r\n", "400"}, {"POST /app/ HTTP/1.1\r\nHost: localhost\r\n\r\n", "411"},
        {"POST /app/ HTTP/1.1\r\nHost: localhost\r\nContent-Length: 3\r\nTransfer-Encoding: chunked\r\n\r\n", "400"}, {"POST /app/ HTTP/1.1\r\nHost: localhost\r\nContent-Length: 3\r\nContent-Length: 4\r\n\r\n", "400"},
        {"POST /app/ HTTP/1.1\r\nHost: localhost\r\nContent-Length: +3\r\n\r\n", "400"}, {"POST /app/ HTTP/1.1\r\nHost: localhost\r\nTransfer-Encoding: gzip\r\n\r\n", "501"}, {"GET /app/../../other HTTP/1.1\r\nHost: localhost\r\n\r\n", "404"},
    };
    for (int i = 0; i < (int)(sizeof list / sizeof *list); i++) {
        char t[300]; strcpy(t, list[i].head); char *p = strstr(t, "PORT"); if (p) { char rest[200]; strcpy(rest, p + 4); sprintf(p, "%u%s", port, rest); }
        SOCKET c = dial(); say(c, t); hear(c, 0);
        checks++; if (strncmp(heard, "HTTP/1.1 ", 9) || strncmp(heard + 9, list[i].code, 3) || !closed(c)) { failed++; printf("  request %d: %.40s\n", i, heard); }
        closesocket(c);
    }
}

static void asynchronous(HANDLE q) {
    HANDLE cp = CreateIoCompletionPort(q, 0, 42, 0); CHECK(cp != 0);
    CHECK(GetFileType(q) != FILE_TYPE_DISK);
    ULONG n; ULONG_PTR key; OVERLAPPED o = {0}, d = {0}, p2 = {0}, *got; char t[300];
    static __attribute__((aligned(8))) BYTE small[sizeof(Request) + 8];
    CHECK(sizeof(Request) == (sizeof(void *) == 8 ? 864 : 472) && sizeof(Response) == (sizeof(void *) == 8 ? 568 : 288));
    IS(HttpReceiveHttpRequest(q, 0, 0, small, sizeof(Request) - 1, 0, &o), ERROR_INSUFFICIENT_BUFFER);
    IS(HttpReceiveHttpRequest(q, 0, 0, small, sizeof small, 0, &o), ERROR_IO_PENDING);
    CHECK(!GetQueuedCompletionStatus(cp, &n, &key, &got, 10) && !got);
    SOCKET c = dial(); sprintf(t, "GET /app/1 HTTP/1.1\r\nHost: localhost:%u\r\n\r\n", port); say(c, t);
    // Too small: the packet says how much it needs, and the request is this program's from now on.
    CHECK(!GetQueuedCompletionStatus(cp, &n, &key, &got, 5000) && GetLastError() == ERROR_MORE_DATA && got == &o && key == 42 && n > sizeof small);
    Id id = ((Request *)small)->r.id, connection = ((Request *)small)->r.connection; CHECK(id && connection);
    memset(&o, 0, sizeof o); memset(room, 0, sizeof room);
    IS(HttpReceiveHttpRequest(q, id, 0, room, n, 0, &o), ERROR_IO_PENDING);
    CHECK(GetQueuedCompletionStatus(cp, &n, &key, &got, 5000) && got == &o && R->r.id == id && R->r.path_size == 12);
    // The client goes: who waits for that is told, and the request can't be answered.
    IS(HttpWaitForDisconnect(q, connection, &d), ERROR_IO_PENDING);
    IS(HttpReceiveHttpRequest(q, 0, 0, room, sizeof room, 0, &p2), ERROR_IO_PENDING);
    CHECK(!GetQueuedCompletionStatus(cp, &n, &key, &got, 10) && !got);
    closesocket(c);
    CHECK(GetQueuedCompletionStatus(cp, &n, &key, &got, 5000) && got == &d);
    IS(HttpCancelHttpRequest(q, id, 0), 0); IS(HttpCancelHttpRequest(q, id, 0), ERROR_CONNECTION_INVALID); IS(HttpWaitForDisconnect(q, connection, &d), ERROR_CONNECTION_INVALID);
    CHECK(CancelIoEx(q, &p2) && !GetQueuedCompletionStatus(cp, &n, &key, &got, 5000) && got == &p2 && GetLastError() == ERROR_OPERATION_ABORTED);
    CHECK(!CancelIoEx(q, &p2) && GetLastError() == ERROR_NOT_FOUND);
    // Many at once, each its own connection.
    enum { MANY = 40 }; static SOCKET all[MANY]; static OVERLAPPED os[MANY]; static __attribute__((aligned(8))) BYTE rooms[MANY][4096]; int seen = 0;
    for (int i = 0; i < MANY; i++) IS(HttpReceiveHttpRequest(q, 0, 0, rooms[i], 4096, 0, &os[i]), ERROR_IO_PENDING);
    for (int i = 0; i < MANY; i++) { all[i] = dial(); sprintf(t, "GET /app/%d HTTP/1.1\r\nHost: localhost:%u\r\nConnection: close\r\n\r\n", i, port); say(all[i], t); }
    for (int i = 0; i < MANY; i++) {
        if (!GetQueuedCompletionStatus(cp, &n, &key, &got, 5000)) break;
        Request *r = (Request *)rooms[got - os]; char body[20]; sprintf(body, "%d", _wtoi(r->r.path + 5) * 3); seen += !answer(q, r->r.id, 0, 200, "OK", body);
    }
    CHECK(seen == MANY); seen = 0;
    // The answers were calls without an OVERLAPPED, which give the port nothing.
    CHECK(!GetQueuedCompletionStatus(cp, &n, &key, &got, 10) && !got);
    for (int i = 0; i < MANY; i++) { hear(all[i], 0); char *e = strstr(heard, "\r\n\r\n"); seen += e && atoi(e + 4) == 3 * i; closesocket(all[i]); }
    CHECK(seen == MANY);
    CloseHandle(cp);
}

// After a 101 the connection is the program's: websocket.dll is made for it.
static void upgrade(HANDLE q) {
    char t[300], b[20]; ULONG n; SOCKET c = dial();
    sprintf(t, "GET /app/ws HTTP/1.1\r\nHost: localhost:%u\r\nUpgrade: websocket\r\nConnection: Upgrade\r\n\r\n", port); say(c, t);
    IS(take(q, 0), 0); Id id = R->r.id;
    IS(answer(q, id, 0x42, 200, "No", 0), ERROR_INVALID_PARAMETER);
    Response a; memset(&a, 0, sizeof a); a.r.code = 101; a.r.reason = "Switching Protocols"; a.r.reason_size = 19; a.r.known[7].value = "websocket"; a.r.known[7].size = 9; a.r.known[1].value = "Upgrade"; a.r.known[1].size = 7;
    IS(HttpSendHttpResponse(q, id, 0x42, &a, 0, &n, 0, 0, 0, 0), 0);
    hear(c, 1); CHECK(begins("HTTP/1.1 101 Switching Protocols\r\n") && strstr(heard, "\r\nConnection: Upgrade\r\n") && !strstr(heard, "close"));
    say(c, "\x81\x05Hello");
    IS(HttpReceiveRequestEntityBody(q, id, 0, b, sizeof b, &n, 0), 0); CHECK(n == 7 && !memcmp(b, "\x81\x05Hello", 7));
    Chunk k = {0}; k.memory.at = "\x81\x02ok"; k.memory.size = 4;
    IS(HttpSendResponseEntityBody(q, id, 0x42, 1, &k, &n, 0, 0, 0, 0), 0); CHECK(recv(c, b, 4, 0) == 4 && !memcmp(b, "\x81\x02ok", 4));
    shutdown(c, SD_SEND);
    IS(HttpReceiveRequestEntityBody(q, id, 0, b, sizeof b, &n, 0), ERROR_HANDLE_EOF);
    IS(HttpSendResponseEntityBody(q, id, 0x41, 0, 0, &n, 0, 0, 0, 0), 0); CHECK(closed(c));
    closesocket(c);
}

static DWORD WINAPI waits(void *q) { static __attribute__((aligned(8))) BYTE b[4096]; ULONG n; return HttpReceiveHttpRequest(q, 0, 0, b, sizeof b, &n, 0); }

int main(void) {
    setvbuf(stdout, 0, _IONBF, 0);
    WSADATA w; WSAStartup(0x202, &w);
    HMODULE m = LoadLibraryA("httpapi.dll");
#define X(name, args) *(void **)&name = (void *)GetProcAddress(m, #name); CHECK(name);
    ALL(X)
    if (failed) return 1;
    // A port that is free now.
    SOCKET s = socket(AF_INET, SOCK_STREAM, 0); struct sockaddr_in a = {AF_INET}; int size = sizeof a; a.sin_addr.s_addr = htonl(INADDR_LOOPBACK); bind(s, (void *)&a, size); getsockname(s, (void *)&a, &size); port = ntohs(a.sin_port);
    listen(s, 1);
    HANDLE q = 0, q1 = 0; Id session, group, second, found;
    IS(HttpCreateRequestQueue(2, 0, 0, 0, &q), ERROR_DLL_INIT_FAILED);
    IS(HttpInitialize(3, 1, 0), ERROR_REVISION_MISMATCH); IS(HttpInitialize(2, 4, 0), ERROR_INVALID_PARAMETER); IS(HttpInitialize(2, 3, 0), 0); IS(HttpInitialize(1, 1, 0), 0);
    IS(HttpCreateRequestQueue(1, 0, 0, 0, &q), ERROR_REVISION_MISMATCH); IS(HttpCreateRequestQueue(2, L"Mine", 0, 0, &q), 0); IS(HttpCreateRequestQueue(2, L"mine", 0, 0, &q1), ERROR_ALREADY_EXISTS);
    IS(HttpCreateServerSession(1, &session, 0), ERROR_REVISION_MISMATCH); IS(HttpCreateServerSession(2, &session, 0), 0); IS(HttpCreateUrlGroup(session + 100, &group, 0), ERROR_INVALID_PARAMETER); IS(HttpCreateUrlGroup(session, &group, 0), 0);
    IS(HttpAddUrlToUrlGroup(group, L"ftp://a:1/", 0, 0), ERROR_INVALID_PARAMETER); IS(HttpAddUrlToUrlGroup(group, L"http://localhost/", 0, 0), ERROR_INVALID_PARAMETER); IS(HttpAddUrlToUrlGroup(group, url("localhost", "/app"), 0, 0), ERROR_INVALID_PARAMETER);
    // Another's port.
    IS(HttpAddUrlToUrlGroup(group, url("localhost", "/app/"), 0, 0), ERROR_SHARING_VIOLATION); closesocket(s);
    IS(HttpAddUrlToUrlGroup(group, url("localhost", "/app/"), 0x1122334455667788ull, 0), 0); IS(HttpAddUrlToUrlGroup(group, url("LOCALHOST", "/App/"), 0, 0), ERROR_ALREADY_EXISTS);
    // Without a queue there is no service; then with one.
    char t[200]; SOCKET c = dial(); sprintf(t, "GET /app/ HTTP/1.1\r\nHost: localhost:%u\r\n\r\n", port); say(c, t); hear(c, 0); CHECK(begins("HTTP/1.1 503 ")); closesocket(c);
    struct { ULONG flags; HANDLE q; } binding = {1, q}; IS(HttpSetUrlGroupProperty(group, 7, &binding, sizeof binding), 0);
    IS(HttpFindUrlGroupId(url("localhost", "/app/"), q, &found), 0); CHECK(found == group);
    simple(q); bodies(q); wrong(); upgrade(q);
    // Which of several URLs gets it: the strong wildcard before the host's, the longest within them, the address and the weak one last.
    IS(HttpCreateUrlGroup(session, &second, 0), 0); IS(HttpSetUrlGroupProperty(second, 7, &binding, sizeof binding), 0);
    IS(HttpAddUrlToUrlGroup(second, url("localhost", "/app/deep/"), 2, 0), 0); IS(HttpAddUrlToUrlGroup(second, url("127.0.0.1", "/app/ip/"), 3, 0), 0); IS(HttpAddUrlToUrlGroup(second, url("127.0.0.1", "/ip/"), 3, 0), 0);
    static const struct { const char *path, *host; int context; } routes[] = {{"/app/x", "localhost", 1}, {"/app/deep", "localhost", 2}, {"/app/deep/x", "localhost", 2}, {"/app/deeper", "localhost", 1}, {"/app/ip/", "localhost", 1}, {"/ip/", "localhost", 3}, {"/app/ip/x", "127.0.0.1", 3}, {"/app/ip/x", "any.where", 3}};
    for (int i = 0; i < 8; i++) {
        c = dial(); sprintf(t, "GET %s HTTP/1.1\r\nHost: %s:%u\r\n\r\n", routes[i].path, routes[i].host, port); say(c, t); IS(take(q, 0), 0);
        IS(R->r.context == 0x1122334455667788ull ? 1 : R->r.context, routes[i].context); IS(answer(q, R->r.id, 1, 200, "OK", "x"), 0); hear(c, 0); closesocket(c);
    }
    IS(HttpRemoveUrlFromUrlGroup(second, url("localhost", "/app/deep/"), 0), 0); IS(HttpRemoveUrlFromUrlGroup(second, url("localhost", "/app/deep/"), 0), ERROR_FILE_NOT_FOUND); IS(HttpRemoveUrlFromUrlGroup(second, 0, 1), 0); IS(HttpCloseUrlGroup(second), 0); IS(HttpCloseUrlGroup(second), ERROR_INVALID_PARAMETER);
    // Properties.
    ULONG v = 0, n = 0; IS(HttpQueryRequestQueueProperty(q, 4, &v, 4, 0, &n, 0), 0); CHECK(v == 1000 && n == 4); v = 5; IS(HttpSetRequestQueueProperty(q, 4, &v, 4, 0, 0), 0); v = 0; HttpQueryRequestQueueProperty(q, 4, &v, 4, 0, 0, 0); CHECK(v == 5);
    IS(HttpSetRequestQueueProperty(q, 9, &v, 4, 0, 0), ERROR_INVALID_PARAMETER);
    ULONG state[2] = {1, 1}; IS(HttpSetServerSessionProperty(session, 5, state, 8), 0); c = dial(); sprintf(t, "GET /app/ HTTP/1.1\r\nHost: localhost:%u\r\n\r\n", port); say(c, t); hear(c, 0); CHECK(begins("HTTP/1.1 503 ")); closesocket(c);
    state[1] = 0; IS(HttpSetServerSessionProperty(session, 5, state, 8), 0); ULONG back[2]; IS(HttpQueryUrlGroupProperty(group, 5, back, 8, &n), 0); CHECK(back[0] == 1 && back[1] == 0);
    ULONG schemes[16] = {1, 1}; IS(HttpSetUrlGroupProperty(group, 0, schemes, sizeof schemes), ERROR_NOT_SUPPORTED);
    asynchronous(q);
    // Reserved URLs.
    const WCHAR *acl[2] = {L"http://+:8123/mast/", L"D:(A;;GX;;;WD)"}; BYTE out[400]; struct { ULONG kind; const WCHAR *prefix; ULONG token; } ask = {0, acl[0], 0};
    IS(HttpSetServiceConfiguration(0, 2, acl, sizeof acl, 0), 0); IS(HttpSetServiceConfiguration(0, 2, acl, sizeof acl, 0), ERROR_ALREADY_EXISTS);
    IS(HttpQueryServiceConfiguration(0, 2, &ask, sizeof ask, out, 10, &n, 0), ERROR_INSUFFICIENT_BUFFER); IS(HttpQueryServiceConfiguration(0, 2, &ask, sizeof ask, out, sizeof out, &n, 0), 0);
    CHECK(!lstrcmpW(((WCHAR **)out)[0], acl[0]) && !lstrcmpW(((WCHAR **)out)[1], acl[1]));
    ask.kind = 1; IS(HttpQueryServiceConfiguration(0, 2, &ask, sizeof ask, out, sizeof out, &n, 0), 0); ask.token = 1; IS(HttpQueryServiceConfiguration(0, 2, &ask, sizeof ask, out, sizeof out, &n, 0), ERROR_NO_MORE_ITEMS);
    IS(HttpDeleteServiceConfiguration(0, 2, acl, sizeof acl, 0), 0); IS(HttpDeleteServiceConfiguration(0, 2, acl, sizeof acl, 0), ERROR_FILE_NOT_FOUND);
    WCHAR *made = 0; IS(HttpPrepareUrl(0, 0, L"HTTP://WWW.Example.com:80/Path", &made), 0); CHECK(made && !lstrcmpW(made, L"http://www.example.com:80/Path")); HeapFree(GetProcessHeap(), 0, made);
    // Shutting down ends who waits, and closing gives the port back.
    HANDLE thread = CreateThread(0, 0, waits, q, 0, 0); DWORD code; CHECK(WaitForSingleObject(thread, 50) == WAIT_TIMEOUT);
    IS(HttpShutdownRequestQueue(q), 0); CHECK(!WaitForSingleObject(thread, 5000) && GetExitCodeThread(thread, &code) && code == ERROR_OPERATION_ABORTED); IS(take(q, 0), ERROR_INVALID_HANDLE);
    IS(HttpCloseRequestQueue(q), 0); IS(HttpCloseRequestQueue(q), ERROR_INVALID_PARAMETER); IS(HttpCloseServerSession(session), 0); CHECK(dial() == INVALID_SOCKET);
    // The first version: one queue with its URLs.
    IS(HttpCreateHttpHandle(&q1, 0), 0); IS(HttpAddUrl(q1, url("+", "/old/"), 0), 0); IS(HttpSetRequestQueueProperty(q1, 4, &v, 4, 0, 0), ERROR_NOT_SUPPORTED);
    c = dial(); sprintf(t, "GET /old/x HTTP/1.1\r\nHost: whatever\r\n\r\n"); say(c, t); IS(take(q1, 0), 0); CHECK(R->r.verb == 4); IS(answer(q1, R->r.id, 0, 200, "OK", "old"), 0); hear(c, 0); CHECK(ends("old")); closesocket(c);
    IS(HttpRemoveUrl(q1, url("+", "/old/")), 0); IS(HttpRemoveUrl(q1, url("+", "/old/")), ERROR_FILE_NOT_FOUND); CHECK(CloseHandle(q1) && dial() == INVALID_SOCKET);
    // A controller waits for the first request.
    IS(HttpCreateRequestQueue(2, 0, 0, 2, &q), 0); IS(take(q, 0), ERROR_INVALID_PARAMETER); IS(HttpCloseRequestQueue(q), 0);
    IS(HttpTerminate(3, 0), 0); IS(HttpTerminate(1, 0), 0);
    printf("httpapi: %d checks, %d failed\n", checks, failed);
    return failed != 0;
}
