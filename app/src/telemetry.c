#ifdef __sh__
#include "freestanding.h"
#endif
#include "telemetry.h"
#include <stdlib.h>
#include <string.h>
#include <math.h>
void publish(Snapshot *s, Signal id, double value, uint32_t now) {
    if ((unsigned)id >= SIGNALS)
        return;
    static const double lo[] = {-60, -60, 0, 0, 0, -60, -60, 0, 0, 0, -1, 0, -50},
                        hi[] = {220, 220, 40, 200, 3000, 220, 220, 12000, 10, 500, 4, 4, 150};
    int valid = isfinite(value) && value >= lo[id] && value <= hi[id];
    if (id == GEAR)
        valid = (valid && value == floor(value)) || value == 'P' || value == 'R';
    s->item[id] = (Sample){valid ? value : 0, now, valid};
}
int poll_snapshot(Provider source, uint32_t now, Snapshot *out) {
    static const unsigned ttl[] = {3000, 3000, 3000, 10000, 10000, 3000, 3000, 500, 750, 750,
                                   BOOST_TTL_MS, 0, IAT_TTL_MS};
    Snapshot raw = {0};
    memset(out, 0, sizeof *out);
    if (!source.read || !source.read(source.context, now, &raw))
        return 0;
    for (int i = 0; i < SIGNALS; i++) {
        Sample a = raw.item[i];
        /* Session peaks have an explicit reset and keep their sample time. */
        if (a.valid && (i == PEAK_BOOST || now - a.timestamp <= ttl[i]))
            publish(out, i, a.value, a.timestamp);
    }
    return 1;
}
