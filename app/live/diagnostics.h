#ifndef SPORT_DIAGNOSTICS_H
#define SPORT_DIAGNOSTICS_H
#include <cicfw/app.h>
#include "status.h"

/* Only metadata is retained. Never pass untrusted reply text to the logger. */
typedef struct {
    unsigned target, request, size, nrc;
    int rc;
    /* Service echoed by a validated negative reply, or zero if unknown. */
    unsigned service;
} ReadReport;
typedef struct {
    uint32_t time;
    unsigned key;
    int seen;
} LogState;
/* Each job hands off at most one diagnostic observation with its samples.
   The worker stores only scalar fields and immutable labels here. */
typedef struct {
    enum { OBS_NONE, OBS_ROUTE, OBS_ID, OBS_SCAN, OBS_READ } type;
    int rc;
    unsigned nrc;
    union {
        struct { unsigned tester, responder, network; } route;
        struct {
            const char *result, *profile;
            unsigned target, kwp, revision, variant, identified, absent;
        } id;
        struct { Signal signal; int ok; unsigned request, size, service; } read;
    } info;
} Observation;
void status_reset(void);
void status_reset_route(void);
void status_complete(const Observation *event, uint32_t now, int clear);
void status_sample(Signal id);
void status_hmi(Signal id, unsigned mode);
void status_snapshot(LiveStatus *out, const Snapshot *fresh, unsigned active, unsigned busy);
int sport_log_due(LogState *state, unsigned key, int repeat);
const char *sport_failure(int rc, unsigned nrc);
int sport_route(LogState *state, Observation *event);
int sport_query(unsigned target, const CfwCarStep *steps, unsigned count, unsigned timeout,
                CfwCarReply *reply, ReadReport *report);
void sport_log_read(LogState *state, const char *channel, const char *source,
                    const ReadReport *report, int ok);
#endif
