/* The worker is the sole owner of the ECU session. Only the app thread
 * touches the visible samples. CFW hands off one completed result at a time. */
#include "provider.h"
#include "supplement.h"
#include "bosch.h"
#include "road.h"
#include "n57/diag.h"
#include <stdio.h>
#include <string.h>
#include "engine.h"

static const Signal gauges[] = {RPM, CLT, OIL, VOLT, FUEL, SPEED};
static const char *const labels[] = {"rpm","coolant","oil","voltage","fuel","speed"};
static const unsigned period[] = {45, 800, 800, 1400, 4000, 200};
enum { NUM = sizeof gauges / sizeof gauges[0], ENGINE = 3, ROAD = NUM-1, ABSENT = -1, AUX = -2 };
typedef struct {
    unsigned generation, probe, failures, next, tries, slow;
    unsigned silence, scan, scanned, confirming;
    int ready, check_route, n20_profile, read[NUM];
    unsigned option[NUM], misses[NUM], switched[N57_PROFILE_READS];
    uint32_t due[NUM], probe_due;
    BoschN20 bosch;
    LogState route, id[4], readings[NUM][4], reconnect;
    N57Profile profile;
} Session;

typedef struct {
    unsigned generation, road_epoch;
    RoadMode road_mode;
    int matched_n47;
    uint32_t delay;
    Snapshot result;
    int clear;
} Job;

static Session session;
static Job job;
static Snapshot samples;
static int visible, busy;
static unsigned generation, road_epoch;
static RoadMode road_mode;
static unsigned hmi_seen;
static int n47;
static Sample tagged_speed;
static uint32_t resume_at;

static int reached(uint32_t now, uint32_t due) {
    return (int32_t)(now-due) >= 0;
}

/* Losing the DME must not invalidate the cluster or reset its retry timers. */
static void discover(Session *s, uint32_t when) {
    s->ready = 0;
    s->check_route = 1;
    s->probe_due = when;
    s->probe = s->tries = s->failures = 0;
    s->scan = s->scanned = s->confirming = s->silence = 0;
    s->bosch = BOSCH_NONE;
    s->read[ROAD] = ABSENT;
    s->option[ROAD] = s->misses[ROAD] = 0;
    memset(s->switched,0,sizeof s->switched);
    for (unsigned i=0; i<ENGINE; ++i) {
        s->read[i] = ABSENT;
        s->option[i] = s->misses[i] = 0;
    }
}

static int bind_engine(Session *s, const EngineDef *e, const CfwCarReply *reply) {
    N57Profile *p = &s->profile;
    if (n57_profile_builtin(e->definition,p) || !p->verified || p->target != e->address ||
        p->version != (e->kwp ? 3u : 2u) || strcmp(e->name,p->name)) return -1;
    for (unsigned i=0; i<p->count; ++i)
        if (p->reads[i].signal <= N57_OIL) s->read[p->reads[i].signal] = (int)i;
    if (s->read[0] < 0 && s->read[1] < 0 && s->read[2] < 0) return 0;
    if (s->read[1] == ABSENT && e->address == 0x12 && !strcmp(e->name,"MSS60") &&
        sport_mss60(reply)) s->read[1] = AUX;
    for (unsigned i=0; i<ENGINE; ++i) s->due[i] = cfw_time_ms();
    s->n20_profile = !strcmp(e->name,"MEVD174K") || !strcmp(e->name,"MEVD1724");
    s->bosch = bosch_n20(e->name,e->address,reply);
    /* The speed slot records the number of eligible methods. UDS N47
       may use only the generic 22 F4 0D request. Give the CIC time to
       supply its own speed before looking for a missing event. */
    if (s->bosch == BOSCH_MEVD174K) {
        s->read[ROAD] = ROAD_METHODS;
        s->due[ROAD] = cfw_time_ms();
    } else if (e->address==0x12 && !e->kwp && e->diesel && !strcmp(e->family,"N47")) {
        s->read[ROAD] = ROAD_OBD_ONLY;
        s->due[ROAD] = cfw_time_ms()+1500;
    }
    if (s->reconnect.seen) {
        /* Make a recovered match and the first readings visible in the log. */
        s->id[s->probe].seen = 0;
        memset(s->readings,0,ENGINE*sizeof s->readings[0]);
    }
    s->ready = 1;
    return 1;
}

static const uint8_t kwp[] = {0x1a,0x80}, uds[] = {0x22,0xf1,0x50};
static void backoff(Session *s) {
    s->scan = s->confirming = s->probe = s->silence = 0;
    s->check_route = 1;
    s->probe_due = cfw_time_ms() + (1500u << s->tries);
    if (s->tries < 3) ++s->tries;
}

/* One bounded round of functional identification after silence on both
   addresses and protocols. Stock CFW owns the tester. A response on that
   same route can guide a fresh physical query, never authorize decoding
   from a partial/truncated CfwCarIdent. No other ECU is polled for data. */
static void functional(Session *s) {
    static CfwCarIdent replies[CFW_CAR_IDENT_MAX];
    int k = s->scan==1;
    CfwCarStep step = {k ? kwp : uds, k ? 2u : 3u};
    int n = cfw_car_identify_all(k ? 0xef : 0xdf,&step,replies,CFW_CAR_IDENT_MAX,450,100);
    unsigned target = 0;
    if (n>0 && (unsigned)n<=CFW_CAR_IDENT_MAX) {
        for (int i=0; i<n; ++i) {
            const CfwCarIdent *r = replies+i;
            if (r->source!=0x12 && r->source!=0x13) continue;
            if (r->size>sizeof r->bytes) continue;
            if (k ? (r->size<14 || memcmp(r->bytes,"\x5a\x80",2)) :
                    (r->size!=6 || memcmp(r->bytes,"\x62\xf1\x50",3))) continue;
            if (!target || r->source==0x12) target = r->source;
        }
    }
    cfw_log("Sport Display: discovery %s responders=%d engine=%02X result=%s",
            k ? "KWP" : "UDS",n,target,n<0 ? "service-error" :
            target ? "confirm-directly" : "no-engine-reply");
    if (target) {
        s->scan = 0;
        s->confirming = 1;
        s->probe = (target==0x12 ? 0u : 2u) + (k ? 0u : 1u);
        s->probe_due = cfw_time_ms()+50;
    } else if (n>=0 && k) {
        s->scan = 2;
        s->probe_due = cfw_time_ms()+100;
    } else backoff(s);
}

static void identify(Session *s, Job *j) {
    unsigned target = s->probe < 2 ? 0x12 : 0x13;
    unsigned k = !(s->probe & 1);
    CfwCarStep step = {k ? kwp : uds, k ? 2u : 3u};
    CfwCarReply reply = {0};
    N57Response id = {0};
    const EngineDef *e = NULL;
    int rc = cfw_car_query(target,&step,1,0,450,&reply);
    const char *result = sport_failure(rc,reply.nrc);
    unsigned revision = 0, variant = 0, key = (unsigned)(rc+3)*256u + reply.nrc;
    if (!rc && !reply.nrc && !reply.cached && reply.size <= sizeof id.bytes &&
        (k ? (reply.size >= 14 && !memcmp(reply.bytes,"\x5a\x80",2)) :
             (reply.size == 6 && !memcmp(reply.bytes,"\x62\xf1\x50",3)))) {
        memcpy(id.bytes,reply.bytes,reply.size);
        id.size = reply.size;
        revision = k ? id.bytes[10]*256u+id.bytes[11] :
                       id.bytes[3]*65536u+id.bytes[4]*256u+id.bytes[5];
        if (k) variant = id.bytes[12]*256u+id.bytes[13];
        e = engine_lookup(&id,target);
        int match = e ? bind_engine(s,e,&reply) : 0;
        result = !e ? "unmatched" : match < 0 ? "invalid-profile" : !match ? "no-gauges" :
                 engine_used_fallback(e,&id) ? "compatible" : "exact";
        key = (revision ^ (variant<<16)) + 0x1000u;
    }
    if (sport_log_due(&s->id[s->probe],key,!s->ready))
        cfw_log("Sport Display: ID target=%02X %s result=%s rc=%d nrc=%02X bytes=%u index=%04X variant=%04X profile=%s matched=%04X",
                target,k ? "KWP" : "UDS",result,rc,reply.nrc,(rc==0 || rc==1) ? reply.size : 0u,revision,variant,
                e ? e->name : "-",e ? e->diag : 0u);
    uint32_t now = cfw_time_ms();
    if (s->ready) {
        j->matched_n47 = s->read[ROAD]==ROAD_OBD_ONLY;
        /* Prefer UDS only on first discovery, never disturb a working meter. */
        if (!k && s->probe == 1 && !s->tries)
            for (unsigned i=ENGINE; i<ROAD; ++i)
                if (!s->misses[i] && !s->readings[i][0].seen) s->option[i] = 1;
        return;
    }
    if (rc == -1 && reply.nrc != CFW_CAR_MOST) j->delay = 3000;
    if (s->confirming) {
        cfw_log("Sport Display: discovery direct confirmation failed result=%s",result);
        backoff(s);
        return;
    }
    if (rc==2) s->silence |= 1u << s->probe;
    /* Allow the first UDS probe before the cluster, even after a slow
       KWP timeout. Do not postpone any cluster reads on later sweeps. */
    if (s->probe == 0 && !s->tries && !s->reconnect.seen)
        for (unsigned i=ENGINE; i<ROAD; ++i) s->due[i] = now+100;
    if (++s->probe == 4) {
        if (s->silence==15 && !s->scanned) {
            s->scanned = s->scan = 1;
            s->probe_due = now+100;
        } else backoff(s);
    } else s->probe_due = now + 100;
}

/* One profile job can supply multiple readings. An invalid sibling value
   never discards a valid one or replaces a working direct read. */
static int engine_read(Session *s, unsigned channel, Job *j, ReadReport *report, int *adapted) {
    N57Profile *p = &s->profile;
    unsigned at = p->reads[s->read[channel]].job;
    const N57Job *spec = p->jobs+at;
    CfwCarStep steps[CFW_CAR_STEPS_MAX];
    if (spec->step_count >= CFW_CAR_STEPS_MAX) return 0;
    for (unsigned i=0; i<=spec->step_count; ++i) {
        const N57Step *a = i == spec->step_count ? &spec->read : &spec->steps[i];
        if (!n57_request_allowed(a->request,a->size,a->prefix,a->prefix_size)) return 0;
        steps[i] = (CfwCarStep){a->request,a->size};
    }
    CfwCarReply reply = {0};
    if (sport_query(p->target,steps,spec->step_count+1,300,&reply,report)) {
        /* A few ECUs answer a DID only directly or only via an F303 block. */
        int block = spec->step_count != 0;
        int refused = report->rc == 1 && (reply.nrc == 0x31 || reply.nrc == 0x11 || reply.nrc == 0x12);
        if (!s->switched[at] && spec->read.request[0] == 0x22 &&
            (refused || (block && report->rc == 2)) &&
            !(block ? n57_job_direct(p,at) : n57_job_dynamic(p,at))) {
            s->switched[at] = 1;
            *adapted = 1;
        }
        return 0;
    }
    int block = s->n20_profile && report->request == 0x224000;
    if (block && s->bosch && (s->bosch == BOSCH_MEVD174K ? (reply.size < 43 || reply.size > 47) :
                                                 reply.size < 31)) return 0;
    uint32_t now = cfw_time_ms();
    for (unsigned i=0; i<ENGINE; ++i) {
        if (s->read[i] < 0 || s->option[i]) continue;
        const N57Read *r = &p->reads[s->read[i]];
        double value;
        if (r->job != at || n57_decode(r,reply.bytes,reply.size,&value)) continue;
        if (block && ((i == 0 && value > 9000) ||
            (i == 1 && (reply.bytes[r->offset] == 0xff || value < -40 || value > 150)))) continue;
        publish(&j->result,gauges[i],value,now);
        if (j->result.item[gauges[i]].valid) {
            s->due[i] = now + period[i];
            s->misses[i] = 0;
            if (i != channel) sport_log_read(&s->readings[i][0],labels[i],"profile",report,1);
        }
    }
    int ok = j->result.item[gauges[channel]].valid;
    /* A truncated or otherwise invalid F303 response is not useful. A
       confirmed MEVD1724 can still answer 4402 directly. */
    if (!ok && s->bosch == BOSCH_MEVD1724 && channel == N57_OIL &&
        !s->switched[at] && !n57_job_direct(p,at)) {
        s->switched[at] = 1;
        *adapted = 1;
    }
    return ok;
}

static void read_channel(Session *s, Job *j, unsigned i) {
    ReadReport report = {.rc=-2};
    unsigned option = s->option[i];
    int ok, retry = 0;
    double value;
    const char *source;
    if (i==ROAD) {
        /* Optional speed failures cannot count against the engine or meters.
           Stop cycling after one failed pass, then retry at low frequency. */
        static const char *const methods[]={"OBD","IVKMH","IVKMH-block"};
        unsigned count = (unsigned)s->read[ROAD];
        ok = road_read(option,&value,&report);
        sport_log_read(&s->readings[i][option],labels[i],methods[option],&report,ok);
        uint32_t now = cfw_time_ms();
        if (ok) {
            publish(&j->result,SPEED,value,now);
            s->misses[i] = 0;
            s->due[i] = now+period[i];
        } else if (report.rc<0) {
            s->due[i] = now+3000;
        } else {
            s->option[i] = (option+1)%count;
            if (++s->misses[i] >= count) {
                s->misses[i] = 0;
                s->due[i] = now+30000;
            } else s->due[i] = now+120;
        }
        return;
    }
    if (s->read[i] == AUX) {
        source = "supplement";
        ok = sport_aux(gauges[i],option,&value,&report);
        if (ok) publish(&j->result,gauges[i],value,cfw_time_ms());
        /* CFW_CAR_MOST concerns one request. A missing service or lost
           connection gives no evidence against this particular source. */
        else if (i>=ENGINE && (report.rc>=0 || (report.rc==-1 && report.nrc==CFW_CAR_MOST)))
            s->option[i] = (option+1)%3;
    } else if (option) {
        source = "direct";
        BoschDiag d;
        ok = bosch_read(s->bosch,gauges[i],option-1,&value,&d);
        report = (ReadReport){0x12,0x220000u+d.did,d.size,d.nrc,d.rc};
        if (ok) publish(&j->result,gauges[i],value,cfw_time_ms());
    } else {
        source = "profile";
        ok = engine_read(s,i,j,&report,&retry);
    }
    sport_log_read(&s->readings[i][option],labels[i],source,&report,ok);
    if (s->read[i] >= 0) {
        /* Complete one bounded pass through eligible methods before
           counting a channel failure. Never rotate on a service error. */
        unsigned count = bosch_count(s->bosch,gauges[i]);
        if (ok) s->failures = 0;
        else if (!retry) {
            if (count && (report.rc == 0 || report.rc == 2 ||
                (report.rc == 1 && (report.nrc == 0x31 || report.nrc == 0x11 || report.nrc == 0x12)))) {
                s->option[i] = option < count ? option+1 : 0;
                retry = s->option[i] != 0;
            }
            if (j->result.item[RPM].valid || j->result.item[CLT].valid || j->result.item[OIL].valid)
                s->failures = 0;
            else if (!retry && ++s->failures >= 5) {
                if (sport_log_due(&s->reconnect,1,1))
                    cfw_log("Sport Display: engine reads lost, restarting identification");
                discover(s,cfw_time_ms()+1500);
                j->clear = 1;
                return;
            }
        }
    }
    if (ok) s->misses[i] = 0;
    else if (!retry && s->misses[i] < 5) ++s->misses[i];
    uint32_t wait = ok ? period[i] : retry ? 100u : 150u << s->misses[i];
    if (!ok && s->read[i] == AUX && s->misses[i] >= 3) wait = 15000;
    s->due[i] = cfw_time_ms()+wait;
    /* A refused meter request must never stall a healthy engine, or vice versa. */
    if (report.rc == -1 && report.nrc != CFW_CAR_MOST) {
        s->due[i] = cfw_time_ms()+3000;
        if (report.nrc == CFW_CAR_LOST || report.nrc >= CFW_CAR_OPEN) j->delay = 3000;
    }
}

static void collect(void *arg) {
    Job *j = arg;
    Session *s = &session;
    if (cfw_job_cancelled()) return;
    uint32_t now = cfw_time_ms();
    if (s->generation != j->generation) {
        memset(s,0,sizeof *s);
        s->generation = j->generation;
        discover(s,now);
        for (unsigned i=ENGINE; i<ROAD; ++i) {
            s->read[i] = AUX;
            s->due[i] = now+150;
        }
    }
    if (!s->ready && reached(now,s->probe_due)) {
        if (s->check_route) {
            s->check_route = 0;
            if (!sport_route(&s->route)) j->delay = 3000;
        } else if (s->scan) functional(s);
        else identify(s,j);
        return;
    }
    j->delay = !s->ready && s->probe_due-now < 1000 ? s->probe_due-now : 1000;
    for (unsigned n=0; n<NUM; ++n) {
        unsigned i;
        if (n == (s->slow ? NUM-1 : 0)) i=0;
        else i=1+(s->next+n-(s->slow ? 0 : 1))%(NUM-1);
        if (s->read[i]==ABSENT) continue;
        if (i==ROAD && j->road_mode!=ROAD_QUERY) {
            /* Only N47 may fall back on silence. E84 needs a moving cue. */
            RoadMode cue = s->read[ROAD]==ROAD_OBD_ONLY ? ROAD_INVALID : ROAD_TAGGED;
            if (j->road_mode!=cue) continue;
        }
        if (!reached(now,s->due[i])) {
            if (s->due[i]-now < j->delay) j->delay = s->due[i]-now;
            continue;
        }
        j->delay = 0;
        /* Interleave slow channels with RPM, even when the bus is busy. */
        s->slow = i == 0;
        if (i) s->next = i%(NUM-1);
        read_channel(s,j,i);
        return;
    }
}

static void complete(void *arg) {
    Job *j = arg;
    busy = 0;
    if (!visible || j->generation != generation) return;
    if (j->matched_n47) n47=1;
    if (j->clear) n47=0;
    for (unsigned i=0; i<NUM; ++i) {
        Signal id = gauges[i];
        if (i==ROAD) {
            if (j->road_epoch!=road_epoch || road_mode==ROAD_LEGACY || road_mode==ROAD_PARKED) continue;
            if (j->clear) samples.item[SPEED]=(Sample){0};
        }
        if ((j->clear && i < ENGINE) || j->result.item[id].valid) samples.item[id] = j->result.item[id];
    }
    resume_at = cfw_time_ms()+j->delay;
}

void live_visible(int on) {
    visible = on;
    road_mode = ROAD_INVALID;
    hmi_seen = 0;
    n47=0;
    tagged_speed=(Sample){0};
    ++road_epoch;
    ++generation;
    resume_at = cfw_time_ms();
    memset(&samples,0,sizeof samples);
}

void live_data(uint32_t id, const uint8_t *b, unsigned n) {
    if (!visible || !b || n < 2 || n > 128) return;
    if (id==231) {
        double kmh;
        RoadMode mode = road_event(b,n,&kmh);
        if (!(hmi_seen&1u)) {
            static const char *const types[]={"unsupported","legacy","parked","query","tagged"};
            cfw_log("Sport Display: speed event bytes=%u mode=%s",n,types[mode]);
            hmi_seen|=1u;
        }
        if (mode!=road_mode) {
            ++road_epoch;
            road_mode=mode;
            samples.item[SPEED]=(Sample){0};
            if (mode==ROAD_QUERY || mode==ROAD_TAGGED) resume_at=cfw_time_ms();
        }
        if (mode==ROAD_TAGGED) tagged_speed=(Sample){kmh,cfw_time_ms(),1};
        if (mode==ROAD_PARKED || mode==ROAD_LEGACY)
            publish(&samples,SPEED,kmh,cfw_time_ms());
    }
    if (id==236) {
        unsigned km;
        int ok=range_event(b,n,&km);
        if (!(hmi_seen&2u)) {
            cfw_log("Sport Display: range event bytes=%u result=%s",n,ok ? "ok" : "unsupported");
            hmi_seen|=2u;
        }
        if (ok) publish(&samples,RANGE,km,cfw_time_ms());
    }
}

static int snapshot(void *ctx, uint32_t now, Snapshot *out) {
    (void)ctx; (void)now;
    *out = samples;
    return visible;
}

int live_pending(void) {
    return busy;
}

void live_poll(void) {
    uint32_t now = cfw_time_ms();
    if (visible && !busy && reached(now,resume_at)) {
        /* Some CIC builds send an event only once. Let the N47 fallback
           take over after expiry. A newer HMI event supersedes the job. */
        if ((road_mode==ROAD_LEGACY || road_mode==ROAD_PARKED) &&
            now-samples.item[SPEED].timestamp > (road_mode==ROAD_PARKED ? 1500u : 750u)) {
            road_mode=ROAD_INVALID;
            ++road_epoch;
        }
        if (n47 && road_mode==ROAD_TAGGED && now-tagged_speed.timestamp>1500u) {
            road_mode=ROAD_INVALID;
            ++road_epoch;
        }
        job = (Job){.generation=generation,.road_epoch=road_epoch,.road_mode=road_mode};
        busy = 1;
        if (cfw_job(collect,complete,&job)) busy = 0;
    }
}

void live_snapshot(Snapshot *out) {
    uint32_t now = cfw_time_ms();
    poll_snapshot((Provider){NULL,snapshot},now,out);
    /* Allow a complete 1 Hz interval for tagged HMI packets. Never extend
       the 750 ms freshness limit for ECU speed or other moving signals. */
    if (visible && n47 && road_mode==ROAD_TAGGED && now-tagged_speed.timestamp<=1500u)
        out->item[SPEED]=tagged_speed;
    Sample parked = samples.item[SPEED];
    if (visible && road_mode==ROAD_PARKED && parked.valid && now-parked.timestamp<=1500)
        out->item[SPEED]=parked;
}
