#ifndef SPORT_LIVE_H
#define SPORT_LIVE_H
#include "../src/telemetry.h"
void live_visible(int visible);
/* App-thread controls. Pausing the optional reads preserves the session peak. */
void live_turbo(int enable);
void live_reset_peak(void);
void live_data(uint32_t id, const uint8_t *bytes, unsigned size);
int live_pending(void);
void live_poll(void);
void live_snapshot(Snapshot *out);
#endif
