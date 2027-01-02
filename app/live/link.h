/* Fixed-size, same-machine Sport Link mailbox. No raw vehicle frames,
 * pointers, executable requests, paths, VIN, or persistent route choices.
 * Both endpoints read CLOCK_MONOTONIC on the same CIC. */
#ifndef SPORT_LINK_H
#define SPORT_LINK_H
#include "status.h"
#include <stddef.h>
#include <string.h>

#if (defined(__sh__) || defined(SPORT_LINK_TEST)) && !defined(SPORT_LINK_HELPER)
#define SPORT_LINK_CLIENT 1
#endif
#define LINK_REQUEST "link32.req"
#define LINK_RESPONSE "link32.dat"
enum { LINK_VERSION=0x534c0321, LINK_TRY=1, LINK_READ=2, LINK_STOP=3,
       LINK_LEASE=2200, LINK_HEARTBEAT=650, LINK_FRESH=450, LINK_LIMIT=64 };
typedef struct {
    uint32_t magic, token, born, stamp, sequence, turbo, peak_epoch, road, checksum;
} LinkRequest;
typedef struct {
    uint32_t magic, token, born, stamp, sequence, state, tester, engine;
    uint32_t target, protocol, revision, variant, profile, match, peak_epoch, turbo;
    uint32_t valid, stamp_ms[SIGNALS], value[SIGNALS][2], status[SIGNALS], checksum;
} LinkFrame;
/* Detect torn reads during an in-place update. This is not authentication. */
static inline uint32_t link_sum(const void *src, unsigned size) {
    const unsigned char *p=src;
    uint32_t x=2166136261u;
    while (size--) x=(x^*p++)*16777619u;
    return x;
}
#define LINK_SUM(p,T) link_sum((p),offsetof(T,checksum))
typedef char link_double_check[sizeof(double)==8 ? 1 : -1];
typedef char link_wire_check[sizeof(LinkFrame)==(18+4*SIGNALS)*4 && sizeof(LinkRequest)==36 ? 1 : -1];
static const char *const link_names[]={
    "WAITING","LIVE","STALE","OFFLINE","NO REPLY","REJECTED","UNSUPPORTED",
    "INVALID","MOST ERROR","EXACT","COMPATIBLE","UNMATCHED","NO GAUGES","SEARCHING","RETRYING"
};
#define LINK_LABELS (sizeof link_names/sizeof *link_names)
static inline unsigned link_code(const char *name) {
    for(unsigned i=0;name && i<LINK_LABELS;i++) if(!strcmp(name,link_names[i])) return i;
    return 0;
}
#ifdef SPORT_LINK_HELPER
unsigned link_profile(const char *name);
void link_speed_mode(unsigned mode);
#endif
#endif
