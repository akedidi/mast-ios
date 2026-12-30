// Copyright 2026 MetalSharp
// SPDX-License-Identifier: AGPL-3.0-only
//
// websocket.dll: a client and a server of it shake hands and send each other messages, whose bytes go in pieces of every size; and frames that
// break RFC 6455, or are from its examples, are fed to it byte for byte.
#include <windows.h>
#include <stdio.h>
#include <string.h>
#define CHECK(x) do { checks++; if (!(x)) { failed++; printf("  %d: %s\n", __LINE__, #x); } } while (0)
static int checks, failed;
typedef void *Handle;
typedef struct { ULONG type; void *value; ULONG size; } Property;
typedef struct { char *name; ULONG name_size; char *value; ULONG value_size; } Header;
typedef struct { BYTE *at; ULONG size; USHORT status; } Buffer;
enum { NOTHING, SEND_IT, SENT, RECEIVE_IT, RECEIVED };
enum { TEXT = 0x80000000, TEXT_PART, BINARY, BINARY_PART, CLOSE, PING_PONG, PONG };
#define BAD_OPERATION ((HRESULT)0x83760001)
#define BAD_FORMAT ((HRESULT)0x83760002)
static HRESULT (WINAPI *client_handle)(const Property *, ULONG, Handle *), (WINAPI *server_handle)(const Property *, ULONG, Handle *);
static HRESULT (WINAPI *begin_client)(Handle, const char **, ULONG, const char **, ULONG, const Header *, ULONG, Header **, ULONG *);
static HRESULT (WINAPI *end_client)(Handle, const Header *, ULONG, ULONG *, ULONG *, ULONG *);
static HRESULT (WINAPI *begin_server)(Handle, const char *, const char **, ULONG, const Header *, ULONG, Header **, ULONG *);
static HRESULT (WINAPI *end_server)(Handle), (WINAPI *send_it)(Handle, ULONG, Buffer *, void *), (WINAPI *receive)(Handle, Buffer *, void *);
static HRESULT (WINAPI *action)(Handle, ULONG, Buffer *, ULONG *, ULONG *, ULONG *, void **, void **), (WINAPI *global)(ULONG, void *, ULONG *);
static void (WINAPI *complete)(Handle, void *, ULONG), (WINAPI *drop)(Handle), (WINAPI *stop)(Handle);

static Header header(const char *name, const char *value) { Header h = {(char *)name, strlen(name), (char *)value, strlen(value)}; return h; }
static const Header *find(const Header *list, ULONG count, const char *name) {
    for (ULONG i = 0; i < count; i++) if (list[i].name_size == strlen(name) && !_strnicmp(list[i].name, name, strlen(name))) return list + i;
    return 0;
}
static int is(const Header *h, const char *value) { return h && h->value_size == strlen(value) && !memcmp(h->value, value, h->value_size); }

// The two sides and what is on its way between them.
typedef struct { Handle h; BYTE wire[400000]; ULONG from, to; BYTE got[400000]; ULONG size, type, status; int messages, parts, sent, pongs; void *own; Buffer into; ULONG piece; int single; } Side;
static Side client, server;
// Does all that a side can do now; what it sends goes to the other. Answers whether anything happened.
static int turn(Side *me, Side *other, ULONG queue) {
    int any = 0;
    for (;;) {
        // What it asked for before and there wasn't.
        if (me->own && me->from < me->to) {
            ULONG n = min(min(me->to - me->from, me->into.size), me->piece); void *own = me->own;
            memcpy(me->into.at, me->wire + me->from, n); me->from += n; me->own = 0; any = 1;
            complete(me->h, own, n);
        }
        Buffer b[2]; ULONG count = me->single ? 1 : 2, act, type; void *context = 0, *own;
        HRESULT r = action(me->h, queue, b, &count, &act, &type, &context, &own);
        if (r) { printf("  action: %lx\n", r); failed++; return 0; }
        if (act == NOTHING) return any;
        ULONG bytes = 0;
        if (act == SEND_IT) {
            for (ULONG i = 0; i < count; i++) { memcpy(other->wire + other->to, b[i].at, b[i].size); other->to += b[i].size; bytes += b[i].size; }
            if (type == PING_PONG && !context) me->pongs++;
        } else if (act == RECEIVE_IT) {
            me->own = own; me->into = b[0];
            if (me->from == me->to) { if (queue == 2) return any; queue &= 1; }
            continue;
        } else if (act == SENT) me->sent++;
        else {
            me->type = type; me->parts++;
            if (count) { if (type == CLOSE) me->status = b[0].status; memcpy(me->got + me->size, b[0].at, b[0].size); me->size += b[0].size; }
            if (!(type & 1) || type == PING_PONG) me->messages++;
        }
        complete(me->h, own, bytes);
        any = 1;
        if (act == RECEIVED && type != CLOSE) CHECK(!receive(me->h, 0, (void *)77));
    }
}

static void shake(Property *properties, ULONG count) {
    memset(&client, 0, sizeof client); memset(&server, 0, sizeof server);
    client.piece = server.piece = 100000;
    CHECK(!client_handle(properties, count, &client.h) && client.h && !server_handle(properties, count, &server.h) && server.h);
    const char *protocols[] = {"chat", "superchat"};
    Header first = header("Host", "example.com"), *asked, *said; ULONG n, m, chosen = 99, none = 0;
    CHECK(receive(client.h, 0, 0) == BAD_OPERATION);
    CHECK(!begin_client(client.h, protocols, 2, 0, 0, &first, 1, &asked, &n) && n == 5);
    CHECK(is(find(asked, n, "upgrade"), "websocket") && is(find(asked, n, "connection"), "Upgrade") && is(find(asked, n, "sec-websocket-version"), "13"));
    CHECK(is(find(asked, n, "sec-websocket-protocol"), "chat, superchat") && find(asked, n, "sec-websocket-key")->value_size == 24);
    CHECK(begin_server(server.h, "other", 0, 0, asked, n, &said, &m) == (HRESULT)0x83760003);
    CHECK(!begin_server(server.h, "superchat", 0, 0, asked, n, &said, &m) && m == 4 && is(find(said, m, "sec-websocket-protocol"), "superchat"));
    said[2].value[0] ^= 1;
    CHECK(end_client(client.h, said, m, 0, 0, 0) == BAD_FORMAT);
    said[2].value[0] ^= 1;
    CHECK(!end_client(client.h, said, m, 0, &none, &chosen) && chosen == 1 && none == 0);
    CHECK(!end_server(server.h));
}
static void talk(ULONG piece, int single, Property *properties, ULONG count) {
    shake(properties, count);
    client.piece = server.piece = piece; client.single = server.single = single;
    static BYTE big[100000];
    for (int i = 0; i < 100000; i++) big[i] = 'a' + i % 23;
    CHECK(!receive(client.h, 0, (void *)77) && !receive(server.h, 0, (void *)77));
    Buffer hello = {(BYTE *)"Gr\xC3\xBC\xC3\x9F" "e \xF0\x9F\x99\x82", 12, 0}, all = {big, 100000, 0}, some = {big, 300, 0};
    CHECK(!send_it(client.h, TEXT, &hello, (void *)1) && !send_it(client.h, BINARY_PART, &some, (void *)2) && !send_it(client.h, PING_PONG, 0, 0));
    CHECK(send_it(client.h, TEXT, &hello, 0) == BAD_OPERATION && !send_it(client.h, BINARY, &all, (void *)3));
    CHECK(!send_it(server.h, TEXT, &all, 0));
    while (turn(&client, &server, 3) | turn(&server, &client, 3)) {}
    CHECK(client.sent == 4 && server.sent == 1 && server.pongs == 1 && server.messages == 2 && server.size == 12 + 300 + 100000 && server.type == BINARY);
    CHECK(!memcmp(server.got, hello.at, 12) && !memcmp(server.got + 12, big, 300) && !memcmp(server.got + 312, big, 100000));
    // The pong is a message of its own for the client.
    CHECK(client.messages == 2 && client.size == 100000 && !memcmp(client.got, big, 100000));
    CHECK(memcmp(server.wire, "\x81\x8C", 2) == 0 && client.wire[0] == 0x81 && client.wire[1] == 127);
    client.size = server.size = 0;
    Buffer bye = {(BYTE *)"done", 4, 1000};
    CHECK(!send_it(client.h, CLOSE, &bye, 0) && send_it(client.h, TEXT, &hello, 0) == BAD_OPERATION && !send_it(client.h, PONG, 0, 0));
    turn(&client, &server, 1); turn(&server, &client, 2);
    CHECK(server.type == CLOSE && server.status == 1000 && server.size == 4 && !memcmp(server.got, "done", 4) && receive(server.h, 0, 0) == BAD_OPERATION);
    CHECK(!send_it(server.h, CLOSE, 0, 0));
    turn(&server, &client, 1); turn(&client, &server, 2);
    CHECK(client.type == CLOSE && client.status == 1005 && client.size == 0);
    drop(client.h); drop(server.h);
}

// A server's session fed these bytes: the first answer that isn't about the network, or the error, and what came.
static HRESULT feed(const char *bytes, ULONG size, int to_client, ULONG *type, char *text) {
    shake(0, 0);
    Handle h = to_client ? client.h : server.h;
    HRESULT r; ULONG from = 0;
    *type = 0; text[0] = 0;
    CHECK(!receive(h, 0, 0));
    for (;;) {
        Buffer b[2]; ULONG count = 2, act; void *own;
        r = action(h, 2, b, &count, &act, type, 0, &own);
        if (r || act == NOTHING) break;
        if (act == RECEIVE_IT) { if (from == size) { r = 1; break; } b[0].at[0] = bytes[from++]; complete(h, own, 1); }
        else if (act == RECEIVED) { memcpy(text + strlen(text), b[0].at, count ? b[0].size : 0); if (*type != TEXT_PART && *type != BINARY_PART) break; complete(h, own, 0); receive(h, 0, 0); }
        else complete(h, own, b[0].size);
    }
    drop(client.h); drop(server.h);
    return r;
}
static void frames(void) {
    char text[400] = {0}; ULONG type;
#define FEED(bytes, to_client) (memset(text, 0, sizeof text), feed(bytes, sizeof(bytes) - 1, to_client, &type, text))
    // The examples of RFC 6455, 5.7.
    CHECK(!FEED("\x81\x05Hello", 1) && type == TEXT && !strcmp(text, "Hello"));
    CHECK(!FEED("\x81\x85\x37\xfa\x21\x3d\x7f\x9f\x4d\x51\x58", 0) && type == TEXT && !strcmp(text, "Hello"));
    CHECK(!FEED("\x01\x03Hel\x80\x02lo", 1) && type == TEXT && !strcmp(text, "Hello"));
    CHECK(!FEED("\x01\x03Hel\x89\x02hi\x00\x00\x80\x02lo", 1) && type == TEXT && !strcmp(text, "Hello"));
    CHECK(!FEED("\x88\x00", 1) && type == CLOSE && !FEED("\x88\x04\x03\xE8ok", 1) && !strcmp(text, "ok") && !FEED("\x81\x00", 1) && type == TEXT);
    // Not masked to a server, masked to a client, bits of extensions, no such frame, a ping in parts, one that is too long.
    CHECK(FEED("\x81\x05Hello", 0) == BAD_FORMAT && FEED("\x81\x85\x37\xfa\x21\x3d\x7f\x9f\x4d\x51\x58", 1) == BAD_FORMAT);
    CHECK(FEED("\xC1\x01" "a", 1) == BAD_FORMAT && FEED("\x83\x01" "a", 1) == BAD_FORMAT && FEED("\x09\x00", 1) == BAD_FORMAT && FEED("\x89\x7E\x00\x7E", 1) == BAD_FORMAT);
    // A message that goes on without a start, a second start, a length that is longer than it needs to be.
    CHECK(FEED("\x80\x01" "a", 1) == BAD_FORMAT && FEED("\x01\x01" "a\x81\x01" "b", 1) == BAD_FORMAT && FEED("\x82\x7E\x00\x05" "abcde", 1) == BAD_FORMAT);
    // Text that isn't UTF-8: a byte that is none, a surrogate, a character cut off at the end, one that is longer than it needs to be; and the same in bytes.
    CHECK(FEED("\x81\x01\xFF", 1) == BAD_FORMAT && FEED("\x81\x03\xED\xA0\x80", 1) == BAD_FORMAT && FEED("\x81\x01\xC3", 1) == BAD_FORMAT && FEED("\x81\x02\xC0\x80", 1) == BAD_FORMAT);
    CHECK(!FEED("\x82\x01\xFF", 1) && type == BINARY && !FEED("\x01\x01\xC3\x80\x01\xBC", 1) && !strcmp(text, "\xC3\xBC"));
    // A close with one byte, or a status that may not go over the wire.
    CHECK(FEED("\x88\x01\x03", 1) == BAD_FORMAT && FEED("\x88\x02\x03\xED", 1) == BAD_FORMAT && FEED("\x88\x02\x03\xE7", 1) == BAD_FORMAT);
}

int main(void) {
    setvbuf(stdout, 0, _IONBF, 0);
    HMODULE m = LoadLibraryA("websocket.dll");
#define GET(to, name) do { *(void **)&to = (void *)GetProcAddress(m, name); CHECK(to); } while (0)
    GET(client_handle, "WebSocketCreateClientHandle"); GET(server_handle, "WebSocketCreateServerHandle"); GET(begin_client, "WebSocketBeginClientHandshake");
    GET(end_client, "WebSocketEndClientHandshake"); GET(begin_server, "WebSocketBeginServerHandshake"); GET(end_server, "WebSocketEndServerHandshake");
    GET(send_it, "WebSocketSend"); GET(receive, "WebSocketReceive"); GET(action, "WebSocketGetAction"); GET(complete, "WebSocketCompleteAction");
    GET(drop, "WebSocketDeleteHandle"); GET(stop, "WebSocketAbortHandle"); GET(global, "WebSocketGetGlobalProperty");
    if (failed) return 1;
    ULONG value = 0, size = 4, small = 100;
    CHECK(!global(5, &value, &size) && value == 30000 && !global(6, &value, &size) && value == 13 && global(0, &value, &size) == E_INVALIDARG);
    Handle h; Property tiny = {0, &small, 4};
    CHECK(client_handle(&tiny, 1, &h) == E_INVALIDARG && client_handle(0, 1, &h) == E_INVALIDARG && client_handle(0, 0, 0) == E_INVALIDARG);
    // The RFC's own key and its answer.
    Header asked[] = {header("Host", "a"), header("upgrade", "WebSocket"), header("Connection", "keep-alive, Upgrade"), header("Sec-WebSocket-Version", "13"), header("Sec-WebSocket-Key", "dGhlIHNhbXBsZSBub25jZQ==")}, *said; ULONG n;
    CHECK(!server_handle(0, 0, &h) && begin_server(h, 0, 0, 0, asked, 4, &said, &n) == BAD_FORMAT && !begin_server(h, 0, 0, 0, asked, 5, &said, &n) && n == 3);
    CHECK(is(find(said, n, "Sec-WebSocket-Accept"), "s3pPLMBiTxaQ9kYGzzhZRbK+xOo="));
    drop(h);
    talk(100000, 0, 0, 0); talk(1, 0, 0, 0); talk(7, 1, 0, 0);
    ULONG in = 256, out = 256; BYTE *own = VirtualAlloc(0, 4096, MEM_COMMIT, PAGE_READWRITE);
    Property sizes[] = {{0, &in, 4}, {1, &out, 4}};
    talk(100, 0, sizes, 2);
    // A buffer of the program's own, in which all that the library gives lies.
    Property mine[] = {{0, &in, 4}, {1, &out, 4}, {3, own, 4096}};
    CHECK(!client_handle(mine, 3, &h));
    Header *list; Header first = header("Host", "a");
    CHECK(!begin_client(h, 0, 0, 0, 0, &first, 1, &list, &n) && n == 4);
    drop(h);
    // An abort ends what waits, and nothing more begins.
    shake(0, 0);
    Buffer hello = {(BYTE *)"hello", 5, 0}, b[2]; ULONG count = 2, act, type; void *context, *own2;
    CHECK(!receive(server.h, 0, (void *)5) && !send_it(server.h, TEXT, &hello, (void *)6));
    stop(server.h);
    CHECK(receive(server.h, 0, 0) == BAD_OPERATION && send_it(server.h, TEXT, &hello, 0) == BAD_OPERATION);
    CHECK(!action(server.h, 3, b, &count, &act, &type, &context, &own2) && act == SENT && context == (void *)6);
    complete(server.h, own2, 0); count = 2;
    CHECK(!action(server.h, 3, b, &count, &act, &type, &context, &own2) && act == RECEIVED && context == (void *)5 && count == 0);
    complete(server.h, own2, 0); count = 2;
    CHECK(!action(server.h, 3, b, &count, &act, &type, &context, &own2) && act == NOTHING && count == 0);
    count = 2;
    // A receive that got nothing from the network ends too, and so does a send that didn't go as a whole.
    char place[3]; Buffer into = {(BYTE *)place, 3, 0};
    CHECK(!receive(client.h, &into, (void *)8) && !action(client.h, 2, b, &count, &act, &type, &context, &own2) && act == RECEIVE_IT && count == 1);
    memcpy(b[0].at, "\x81\x05Hello", 7); complete(client.h, own2, 7); count = 2;
    CHECK(!action(client.h, 2, b, &count, &act, &type, &context, &own2) && act == RECEIVED && type == TEXT_PART && b[0].at == (BYTE *)place && b[0].size == 3 && !memcmp(place, "Hel", 3));
    complete(client.h, own2, 0); count = 2;
    CHECK(!receive(client.h, &into, (void *)9) && !action(client.h, 2, b, &count, &act, &type, &context, &own2) && act == RECEIVED && type == TEXT && b[0].size == 2 && context == (void *)9);
    complete(client.h, own2, 0); count = 2;
    CHECK(!receive(client.h, 0, 0) && !action(client.h, 2, b, &count, &act, &type, 0, &own2) && act == RECEIVE_IT);
    complete(client.h, own2, 0); count = 2;
    CHECK(!action(client.h, 2, b, &count, &act, &type, 0, &own2) && act == RECEIVED && count == 0);
    complete(client.h, own2, 0); count = 2;
    CHECK(!send_it(client.h, BINARY, &hello, 0) && !action(client.h, 1, b, &count, &act, &type, 0, &own2) && act == SEND_IT && count == 1 && b[0].size == 11);
    complete(client.h, own2, 4); count = 2;
    CHECK(!action(client.h, 1, b, &count, &act, &type, 0, &own2) && act == SENT);
    drop(client.h); drop(server.h);
    frames();
    printf("websocket: %d checks, %d failed\n", checks, failed);
    return failed != 0;
}
