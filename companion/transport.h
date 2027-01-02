#ifndef SPORT_MTP_TRANSPORT_H
#define SPORT_MTP_TRANSPORT_H
#include "cicfw/app.h"

/* One worker owns the channel. The companion supplies its monotonic clock,
 * liveness/stock exclusion check, and an independent process watchdog. */
int mt_allowed(void);

/* 0 only after a positive engine identity, otherwise -1. */
int mt_open(unsigned *tester, unsigned *engine);
void mt_close(void);
/* An uncertain close requires a clean process before another open. */
int mt_quarantined(void);
/* Prefer a different registered tester on the next open only. */
void mt_avoid_tester(unsigned previous);

/* Same return codes as cfw_car_query. No caching and no fault clearing.
 * CFW_CAR_LOST means the caller must open a new session. */
int mt_query(unsigned ecu, const CfwCarStep *steps, unsigned count,
             unsigned timeout, CfwCarReply *out);

#endif
