#include "diagnostics.h"
#include <string.h>

int sport_log_due(LogState *s, unsigned key, int repeat) {
    uint32_t now = cfw_time_ms();
    if (s->seen && s->key == key && (!repeat || now-s->time < 30000u)) return 0;
    *s = (LogState){now,key,1};
    return 1;
}

const char *sport_failure(int rc, unsigned nrc) {
    if (rc == 2) return "timeout";
    if (rc == 1) return "negative-reply";
    if (rc == -1) {
        if (nrc == CFW_CAR_MOST) return "MOST-error";
        if (nrc == CFW_CAR_LOST) return "connection-lost";
        if (nrc >= CFW_CAR_OPEN) return "open-failed";
        return "service-unavailable-or-refused";
    }
    if (rc == -2) return "unsupported-request";
    return "invalid-reply";
}

static int hex_pair(const uint8_t *p) {
    int v = 0;
    for (unsigned i=0; i<2; ++i) {
        int c = p[i];
        if (c >= '0' && c <= '9') v = v*16+c-'0';
        else if (c >= 'A' && c <= 'F') v = v*16+c-'A'+10;
        else return -1;
    }
    return v;
}

/* CFW 0.12 may include "; FA reply=12" in its non-terminated route note.
   A responder alone does not establish an engine match. The actual ID
   probes still run when the note is absent or the connection failed. */
int sport_route(LogState *state) {
    CfwCarReply r = {0};
    int rc = cfw_car_ready(&r);
    if (rc) {
        if (sport_log_due(state,0x10000u+r.nrc,1))
            cfw_log("Sport Display: connection=%s rc=%d reason=%02X",sport_failure(rc,r.nrc),rc,r.nrc);
        return 0;
    }
    for (unsigned i=0; r.size<=sizeof r.bytes && i+13<=r.size; ++i) {
        const uint8_t *b = r.bytes+i;
        if (memcmp(b,"; ",2) || memcmp(b+4," reply=",7)) continue;
        int tester = hex_pair(b+2), ecu = hex_pair(b+11);
        if (tester < 0 || ecu < 0) continue;
        if (sport_log_due(state,(unsigned)(tester*256+ecu),0))
            cfw_log("Sport Display: connection=open probe-tester=%02X responder=%02X",
                    (unsigned)tester,(unsigned)ecu);
        return 1;
    }
    if (sport_log_due(state,0x20000u,0)) cfw_log("Sport Display: connection=open");
    return 1;
}

int sport_query(unsigned target, const CfwCarStep *steps, unsigned count, unsigned timeout,
                CfwCarReply *r, ReadReport *report) {
    const CfwCarStep *last = steps+count-1;
    unsigned req = 0;
    for (unsigned i=0; i<last->size && i<3; ++i) req = req*256u+last->bytes[i];
    int rc = cfw_car_query(target,steps,count,0,timeout,r);
    *report = (ReadReport){target,req,r->size,r->nrc,rc};
    return rc || r->cached || r->nrc || r->size > sizeof r->bytes;
}

void sport_log_read(LogState *state, const char *channel, const char *source,
                    const ReadReport *r, int ok) {
    unsigned key = ok ? 1u : ((unsigned)(r->rc+3)<<8) | r->nrc;
    if (!sport_log_due(state,key,!ok)) return;
    cfw_log("Sport Display: %s %s target=%02X request=%X result=%s rc=%d nrc=%02X bytes=%u",
            channel,source,r->target,r->request,ok ? "ok" : sport_failure(r->rc,r->nrc),
            r->rc,r->nrc,(r->rc==0 || r->rc==1) ? r->size : 0u);
}
