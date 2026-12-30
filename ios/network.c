// Copyright 2026 MetalSharp
// SPDX-License-Identifier: AGPL-3.0-only

#include "ios/held.h"

#include <ifaddrs.h>
#include <net/if.h>
#include <netinet/in.h>
#include <resolv.h>
#include <stdint.h>
#include <string.h>
#include <unistd.h>

// NET_FACTS uses the same representation as host/sockets.c.
typedef struct {
    uint32_t index, kind;
    uint8_t value[32];
} Fact;
_Static_assert(sizeof(Fact) == 40, "NET_FACTS row size");

static int same_address(const struct sockaddr *a, const struct sockaddr *b) {
    if (a->sa_family != b->sa_family) return 0;
    if (a->sa_family == AF_INET) {
        const struct sockaddr_in *x = (const void *)a, *y = (const void *)b;
        return x->sin_addr.s_addr == y->sin_addr.s_addr;
    }
    if (a->sa_family == AF_INET6) {
        const struct sockaddr_in6 *x = (const void *)a, *y = (const void *)b;
        return x->sin6_scope_id == y->sin6_scope_id &&
            memcmp(&x->sin6_addr, &y->sin6_addr, sizeof x->sin6_addr) == 0;
    }
    return 0;
}

// A UDP connect determines the source of a route without sending a datagram.
static uint32_t interface_to(const struct sockaddr *server, socklen_t length, const struct ifaddrs *interfaces) {
    int fd = socket(server->sa_family, SOCK_DGRAM, IPPROTO_UDP);
    if (fd < 0) return 0;
    struct sockaddr_storage address = {0};
    socklen_t size = sizeof address;
    int available = connect(fd, server, length) == 0 && getsockname(fd, (struct sockaddr *)&address, &size) == 0;
    close(fd);
    if (!available) return 0;
    for (const struct ifaddrs *i = interfaces; i; i = i->ifa_next)
        if (i->ifa_addr && same_address(i->ifa_addr, (const void *)&address)) return if_nametoindex(i->ifa_name);
    return 0;
}

uint64_t mast_network(Fact *to, uint64_t most, char *domain, uint64_t room) {
    if (domain && room) *domain = 0;
    const char *network = mast_ios_getenv("MAST_NETWORK");
    if (network && !strcmp(network, "off")) return 0;

    mast_ios_busy();
    struct __res_state state = {0};
    uint64_t used = 0;
    if (res_ninit(&state) == 0) {
        if (domain && room) strlcpy(domain, state.defdname, room);
        union res_sockaddr_union servers[MAXNS] = {0};
        int count = res_getservers(&state, servers, MAXNS);
        struct ifaddrs *interfaces = NULL;
        if (to && most && count > 0 && getifaddrs(&interfaces) == 0) {
            for (int i = 0; i < count && i < MAXNS && used < most; i++) {
                const struct sockaddr *server = (const void *)&servers[i];
                socklen_t size;
                if (server->sa_family == AF_INET && servers[i].sin.sin_addr.s_addr != INADDR_ANY) size = sizeof servers[i].sin;
                else if (server->sa_family == AF_INET6 && !IN6_IS_ADDR_UNSPECIFIED(&servers[i].sin6.sin6_addr)) size = sizeof servers[i].sin6;
                else continue;
                Fact f = {.index = interface_to(server, size, interfaces), .kind = 1};
                if (!f.index) continue;
                memcpy(f.value, server, size);
                uint64_t j = 0;
                while (j < used && memcmp(&to[j], &f, sizeof f) != 0) j++;
                if (j == used) to[used++] = f;
            }
            freeifaddrs(interfaces);
        }
        res_ndestroy(&state);
    }
    mast_ios_free_to_stop();
    return used;
}
