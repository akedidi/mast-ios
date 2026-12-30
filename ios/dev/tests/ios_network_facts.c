// SPDX-License-Identifier: AGPL-3.0-only
#include <assert.h>
#include <net/if.h>
#include <netinet/in.h>
#include <stdint.h>
#include <stdio.h>
#include <string.h>

typedef struct {
    uint32_t index, kind;
    uint8_t value[32];
} Fact;

uint64_t mast_network(Fact *to, uint64_t most, char *domain, uint64_t room);
static int offline, busy;
void mast_ios_busy(void) { busy++; }
void mast_ios_free_to_stop(void) { assert(busy > 0); busy--; }
char *mast_ios_getenv(const char *name) { return offline && !strcmp(name, "MAST_NETWORK") ? "off" : NULL; }

int main(void) {
    Fact output[5] = {0};
    char domain[256];
    uint64_t count = mast_network(output, 4, domain, sizeof domain);
    assert(!busy && count <= 4 && !output[4].kind);
    assert(memchr(domain, 0, sizeof domain));
    for (uint64_t i = 0; i < count; i++) {
        char interface[IF_NAMESIZE];
        assert(output[i].kind == 1 && if_indextoname(output[i].index, interface));
        assert(output[i].value[1] == AF_INET || output[i].value[1] == AF_INET6);
        for (uint64_t previous = 0; previous < i; previous++)
            assert(memcmp(&output[i], &output[previous], sizeof output[i]));
    }
    assert(mast_network(NULL, 0, NULL, 0) == 0 && !busy);
    offline = 1;
    memset(domain, 'x', sizeof domain);
    assert(mast_network(output, 4, domain, sizeof domain) == 0 && !busy && !domain[0] && domain[1] == 'x');
    printf("PASS: resolver bounds, interface mapping and offline policy (%llu DNS entries)\n", (unsigned long long)count);
}
