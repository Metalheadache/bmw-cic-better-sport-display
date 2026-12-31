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

/* A ready reply may include a bounded, non-terminated route summary.
   Only extract fixed tokens. Never log the raw text or select a transport
   from the summary. An engine probe still needs a real ID match. */
static int network_hint(const CfwCarReply *r) {
    int hint = 0;
    for (unsigned i=0; r->size<=sizeof r->bytes && i+6<=r->size; ++i) {
        if (memcmp(r->bytes+i," net=",5)) continue;
        const uint8_t *v=r->bytes+i+5;
        unsigned n=r->size-i-5, width = *v=='-' ? 2 : 1;
        if (n<width || (n>width && v[width]!=';')) continue;
        if (width==2 && v[1]=='1') hint=1;
        else if (*v=='0') hint=2;
        else if (*v=='1') hint=3;
    }
    return hint;
}

int sport_route(LogState *state, Observation *event) {
    CfwCarReply r = {0};
    int rc = cfw_car_ready(&r);
    *event=(Observation){.type=OBS_ROUTE,.rc=rc,.nrc=r.nrc};
    if (rc) {
        static const char *const names[]={"unreported","unknown","off","on"};
        unsigned hint = r.nrc>=CFW_CAR_OPEN ? network_hint(&r) : 0;
        event->info.route.network=hint;
        if (sport_log_due(state,0x10000u+(hint<<8)+r.nrc,1))
            cfw_log("Sport Display: connection=%s rc=%d reason=%02X network=%s",
                    sport_failure(rc,r.nrc),rc,r.nrc,names[hint]);
        return 0;
    }
    int tester=-1, ecu=-1;
    for (unsigned i=0; r.size<=sizeof r.bytes && i+13<=r.size; ++i) {
        const uint8_t *b = r.bytes+i;
        if (memcmp(b,"; ",2) || memcmp(b+4," reply=",7)) continue;
        int t=hex_pair(b+2), e=hex_pair(b+11);
        if (t<0 || e<0 || (i+13<r.size && b[13]!=';')) continue;
        /* CFW 0.12.4 may find the engine after a body-only probe. */
        if (tester<0 || e==0x12) { tester=t; ecu=e; }
        if (e==0x12) break;
    }
    if (tester>=0) {
        event->info.route.tester=(unsigned)tester;
        event->info.route.responder=(unsigned)ecu;
        if (sport_log_due(state,(unsigned)(tester*256+ecu),0))
            cfw_log("Sport Display: connection=open probe-tester=%02X responder=%02X",
                    (unsigned)tester,(unsigned)ecu);
    } else if (sport_log_due(state,0x20000u,0)) cfw_log("Sport Display: connection=open");
    return 1;
}

int sport_query(unsigned target, const CfwCarStep *steps, unsigned count, unsigned timeout,
                CfwCarReply *r, ReadReport *report) {
    const CfwCarStep *last = steps+count-1;
    unsigned req = 0;
    for (unsigned i=0; i<last->size && i<3; ++i) req = req*256u+last->bytes[i];
    int rc = cfw_car_query(target,steps,count,0,timeout,r);
    *report = (ReadReport){target,req,r->size,r->nrc,rc,0};
    /* CFW returns the last step's answer or an earlier negative response.
       An echoed service distinguishes block setup from reading the block.
       A timeout, cached reply or unmatched service cannot locate a step. */
    if (rc==1 && !r->cached && r->size==3 && r->bytes[0]==0x7f &&
        r->nrc && r->nrc!=0x78 && r->bytes[2]==r->nrc) {
        unsigned service=r->bytes[1];
        for (unsigned i=0;i<count;++i) {
            if (!steps[i].size || steps[i].bytes[0]!=service) continue;
            if ((i+1<count && service==0x2c) ||
                (i+1==count && (service==0x21 || service==0x22)))
                report->service=service;
        }
    }
    return rc || r->cached || r->nrc || r->size > sizeof r->bytes;
}

void sport_log_read(LogState *state, const char *channel, const char *source,
                    const ReadReport *r, int ok) {
    unsigned key = ok ? 1u : (r->service<<16) | ((unsigned)(r->rc+3)<<8) | r->nrc;
    if (!sport_log_due(state,key,!ok)) return;
    const char *stage=r->service==0x2c ? "setup" : r->service ? "read" : "unknown";
    cfw_log("Sport Display: %s %s target=%02X request=%X result=%s rc=%d nrc=%02X bytes=%u negative-stage=%s service=%02X",
            channel,source,r->target,r->request,ok ? "ok" : sport_failure(r->rc,r->nrc),
            r->rc,r->nrc,(r->rc==0 || r->rc==1) ? r->size : 0u,
            r->rc==1 ? stage : "-",r->service);
}
