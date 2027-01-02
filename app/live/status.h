#ifndef SPORT_LIVE_STATUS_H
#define SPORT_LIVE_STATUS_H
#include "../src/telemetry.h"

/* A confirmed profile is historical during retries. Target zero means none.
   No vehicle identity or reply data is stored beyond this visible session. */
typedef struct {
    const char *match, *protocol, *profile;
    unsigned target, revision, variant;
} StatusIdentity;
typedef struct {
    /* NULL when there is no unresolved failure for this engine reading.
       The request names the job. Only service identifies a rejected stage. */
    const char *reason;
    unsigned request, size, service, nrc;
} StatusFailure;

/* An app-thread snapshot, independent of logging. Strings are immutable
   fixed labels or names from the built-in profile table.
   No reply buffers, serial numbers, coordinates or raw IDs are exposed. */
typedef struct {
    const char *connection, *network, *match, *protocol, *profile;
    const char *speed_event, *range_event, *reading[SIGNALS];
    /* CFW route probe metadata in hex. Zero tester/responder means absent.
       reason is the CFW error code, nrc a negative ECU identification reply. */
    unsigned reason, tester, responder, target, revision, variant, nrc;
    /* target is the engine address (12/13 hex). For a valid KWP ID, revision
       and variant are four hex digits each. UDS uses six digits in revision
       and no variant. A zero KWP index can be a real revision. */
    unsigned identified;
    StatusIdentity confirmed;
    StatusFailure failure[SIGNALS];
    /* Time since last diagnostic completion, UINT32_MAX until one arrives. */
    uint32_t age_ms;
    unsigned active, busy;
    /* Transport currently selected or being tried. NULL before selection. */
    const char *transport;
} LiveStatus;

void live_status(LiveStatus *out);
#endif
