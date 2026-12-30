#ifndef SPORT_TELEMETRY_H
#define SPORT_TELEMETRY_H
#include <stdint.h>
/* Stable display units: °C, °C, volts, litres, km, °C, °C, rev/min, gear, km/h,
   signed gauge bar, peak positive gauge bar, °C.
   Neutral = 0. 'P' and 'R' use their ASCII codes. Unknown is never zero. */
typedef enum { OIL, CLT, VOLT, FUEL, RANGE, OM, CM, RPM, GEAR, SPEED,
               BOOST, PEAK_BOOST, IAT, SIGNALS } Signal;
enum { BOOST_TTL_MS = 750, IAT_TTL_MS = 3000 };
typedef struct {
    double value;
    uint32_t timestamp;
    unsigned valid;
} Sample;
typedef struct {
    Sample item[SIGNALS];
} Snapshot;
typedef int (*ReadSnapshot)(void *context, uint32_t now, Snapshot *out);
typedef struct {
    void *context;
    ReadSnapshot read;
} Provider;
void publish(Snapshot *s, Signal id, double value, uint32_t now);
int poll_snapshot(Provider source, uint32_t now, Snapshot *out);
#endif
