#ifndef SPORT_DIAGNOSTICS_H
#define SPORT_DIAGNOSTICS_H
#include <cicfw/app.h>

/* Only metadata is retained. Never pass untrusted reply text to the logger. */
typedef struct {
    unsigned target, request, size, nrc;
    int rc;
} ReadReport;
typedef struct {
    uint32_t time;
    unsigned key;
    int seen;
} LogState;
int sport_log_due(LogState *state, unsigned key, int repeat);
const char *sport_failure(int rc, unsigned nrc);
int sport_route(LogState *state);
int sport_query(unsigned target, const CfwCarStep *steps, unsigned count, unsigned timeout,
                CfwCarReply *reply, ReadReport *report);
void sport_log_read(LogState *state, const char *channel, const char *source,
                    const ReadReport *report, int ok);
#endif
