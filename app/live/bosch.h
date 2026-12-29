#ifndef SPORT_BOSCH_H
#define SPORT_BOSCH_H
#include <cicfw/app.h>
#include "../src/telemetry.h"

typedef enum { BOSCH_NONE, BOSCH_MEVD174K, BOSCH_MEVD1724 } BoschN20;
typedef struct {
    unsigned did, nrc, size;
    int rc;
} BoschDiag;

/* Call only after the primary provider has identified and verified the profile. */
BoschN20 bosch_n20(const char *profile, unsigned target, const CfwCarReply *id);
unsigned bosch_count(BoschN20 ecu, Signal signal);
/* One direct read from a CFW worker. Only success (1) changes *value.
 * Optional diag reports the CFW result (-2 if no request was made).
 * A return of 0 with rc == 0 indicates a rejected positive reply. */
int bosch_read(BoschN20 ecu, Signal signal, unsigned option, double *value, BoschDiag *diag);
#endif
