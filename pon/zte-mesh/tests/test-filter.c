/* SPDX-License-Identifier: GPL-2.0-only */
#define _GNU_SOURCE
#include <errno.h>
#include <stdio.h>
#include <string.h>
#include <unistd.h>
#include "enroller-filter.h"
static int test(unsigned int type, size_t len, int accept)
{
    int pair[2];
    unsigned char frame[4096] = {0}, received[4096];
    frame[12] = type >> 8; frame[13] = type;
    if (socketpair(AF_UNIX, SOCK_DGRAM | SOCK_NONBLOCK, 0, pair)) return 1;
    if (mesh_search_filter(pair[1])) { perror("SO_ATTACH_FILTER"); return 1; }
    if (send(pair[0], frame, len, 0) != (ssize_t)len) return 1;
    ssize_t n = recv(pair[1], received, sizeof(received), 0);
    int ok = accept ? n == (ssize_t)len && !memcmp(frame, received, len)
                    : n == -1 && (errno == EAGAIN || errno == EWOULDBLOCK);
    close(pair[0]); close(pair[1]);
    if (!ok) fprintf(stderr, "FAIL type=%x len=%zu received=%zd\n", type, len, n);
    return !ok;
}
int main(void)
{
    int failures = 0, cases = 0;
    for (size_t len = 0; len < 14; ++len) { failures += test(0x893a, len, 0); ++cases; }
    size_t lengths[] = {14, 22, 60, 1514, 4096};
    for (size_t i=0; i<sizeof(lengths)/sizeof(*lengths); ++i) {
        failures += test(0x893a, lengths[i], 1); ++cases;
    }
    unsigned int rejected[] = {0x0800, 0x86dd, 0x0806, 0x8100, 0x88a8, 0x88cc, 0x0000, 0xffff};
    for (size_t i=0; i<sizeof(rejected)/sizeof(*rejected); ++i) {
        failures += test(rejected[i], 60, 0); ++cases;
    }
    printf("kernel socket-filter tests: %d cases, %d failures\n", cases, failures);
    return !!failures;
}
