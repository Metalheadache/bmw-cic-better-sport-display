/* The worker is the sole owner of the ECU session. Only the app thread
 * touches the visible samples. CFW hands off one completed result at a time. */
#include "provider.h"
#include "supplement.h"
#include "n57/diag.h"
#include <stdio.h>
#include <string.h>
#include "engine.h"

int n57_place_speed(const unsigned char *, unsigned, double *);
static const Signal gauges[] = {RPM, CLT, OIL, VOLT, FUEL};
static const unsigned period[] = {45, 800, 800, 1400, 4000};
enum { NUM = sizeof gauges / sizeof gauges[0], ABSENT = -1, AUX = -2 };
typedef struct {
    unsigned generation, probe, failures, next, tries, slow;
    int ready, read[NUM];
    unsigned option[NUM], misses[NUM], switched[N57_PROFILE_READS];
    uint32_t due[NUM];
    N57Profile profile;
} Session;

typedef struct {
    unsigned generation;
    uint32_t delay;
    Snapshot result;
    int clear;
} Job;

static Session session;
static Job job;
static Snapshot samples;
static int visible, busy;
static unsigned generation;
static uint32_t resume_at;

static int reached(uint32_t now, uint32_t due) {
    return (int32_t)(now-due) >= 0;
}

static void identify(Session *s, Job *j) {
    static const uint8_t kwp[] = {0x1a,0x80}, uds[] = {0x22,0xf1,0x50};
    unsigned target = s->probe < 2 ? 0x12 : 0x13;
    unsigned k = !(s->probe & 1);
    CfwCarStep step = {k ? kwp : uds, k ? 2u : 3u};
    CfwCarReply reply = {0};
    N57Response id = {0};
    const EngineDef *e = NULL;
    if (!cfw_car_query(target,&step,1,0,450,&reply) && reply.size <= sizeof id.bytes) {
        memcpy(id.bytes,reply.bytes,reply.size);
        id.size = reply.size;
        e = engine_lookup(&id,target);
    }
    N57Profile *p = &s->profile;
    if (e && e->kwp == k && !n57_profile_builtin(e->definition,p) && p->verified &&
        p->target == target && p->version == (k ? 3u : 2u) && !strcmp(e->name,p->name)) {
        uint32_t now = cfw_time_ms();
        for (unsigned i=0; i<NUM; ++i) {
            s->read[i] = ABSENT;
            s->due[i] = now;
        }
        for (unsigned i=0; i<p->count; ++i)
            if (p->reads[i].signal <= N57_OIL) s->read[p->reads[i].signal] = (int)i;
        if (s->read[0] >= 0 || s->read[1] >= 0 || s->read[2] >= 0) {
            if (s->read[1] == ABSENT && target == 0x12 && !strcmp(e->name,"MSS60") &&
                sport_mss60(&reply)) s->read[1] = AUX;
            s->read[3] = s->read[4] = AUX;
            s->option[3] = s->option[4] = !k;
            cfw_log("Sport Display: %s %s at %02X, coolant %s", e->name, k ? "KWP" : "UDS",
                    target, s->read[1] == AUX ? "MSS60" : s->read[1] == ABSENT ? "unavailable" : "profile");
            s->ready = 1;
            return;
        }
    }
    if (++s->probe == 4) {
        if (!s->tries) cfw_log("Sport Display: no usable ECU response yet");
        s->probe = 0;
        j->delay = 1500u << s->tries;
        if (s->tries < 3) ++s->tries;
    } else j->delay = 100;
}

static int engine_read(Session *s, unsigned idx, Job *j) {
    N57Profile *p = &s->profile;
    unsigned at = p->reads[idx].job;
    const N57Job *spec = p->jobs+at;
    CfwCarStep steps[CFW_CAR_STEPS_MAX];
    if (spec->step_count >= CFW_CAR_STEPS_MAX) return 0;
    for (unsigned i=0; i<=spec->step_count; ++i) {
        const N57Step *a = i == spec->step_count ? &spec->read : &spec->steps[i];
        if (!n57_request_allowed(a->request,a->size,a->prefix,a->prefix_size)) return 0;
        steps[i] = (CfwCarStep){a->request,a->size};
    }
    CfwCarReply reply = {0};
    int rc = cfw_car_query(p->target,steps,spec->step_count+1,0,300,&reply);
    if (rc) {
        /* A few ECUs answer a DID only directly or only via an F303 block. */
        int block = spec->step_count != 0;
        int refused = rc == 1 && (reply.nrc == 0x31 || reply.nrc == 0x11 || reply.nrc == 0x12);
        if (!s->switched[at] && spec->read.request[0] == 0x22 && (refused || (block && rc == 2)) &&
            !(block ? n57_job_direct(p,at) : n57_job_dynamic(p,at))) s->switched[at] = 1;
        return 0;
    }
    if (reply.size > sizeof reply.bytes) return 0;
    uint32_t now = cfw_time_ms();
    for (unsigned i=0; i<3; ++i) {
        if (s->read[i] < 0) continue;
        const N57Read *r = &p->reads[s->read[i]];
        double value;
        if (r->job == at && !n57_decode(r,reply.bytes,reply.size,&value)) {
            publish(&j->result,gauges[i],value,now);
            s->due[i] = now + period[i];
            s->misses[i] = 0;
        }
    }
    return j->result.item[gauges[p->reads[idx].signal]].valid;
}

static void collect(void *arg) {
    Job *j = arg;
    Session *s = &session;
    if (cfw_job_cancelled()) return;
    if (s->generation != j->generation) {
        memset(s,0,sizeof *s);
        s->generation = j->generation;
    }
    if (!s->ready) { identify(s,j); return; }
    uint32_t now = cfw_time_ms();
    j->delay = 1000;
    for (unsigned n=0; n<NUM; ++n) {
        unsigned i;
        if (n == (s->slow ? NUM-1 : 0)) i=0;
        else i=1+(s->next+n-(s->slow ? 0 : 1))%(NUM-1);
        if (s->read[i] == ABSENT) continue;
        if (!reached(now,s->due[i])) {
            if (s->due[i]-now < j->delay) j->delay = s->due[i]-now;
            continue;
        }
        j->delay = 0;
        /* Interleave slow channels with RPM, even when the bus is busy. */
        s->slow = i == 0;
        if (i) s->next = i%(NUM-1);
        int ok;
        if (s->read[i] == AUX) {
            double v;
            ok = sport_aux(gauges[i],s->option[i],&v);
            if (ok) publish(&j->result,gauges[i],v,cfw_time_ms());
            else s->option[i] = (s->option[i]+1)%3;
        } else {
            ok = engine_read(s,(unsigned)s->read[i],j);
            if (ok) s->failures = 0;
            else if (++s->failures >= 5) {
                memset(s,0,sizeof *s);
                j->clear = 1;
                j->delay = 1500;
                return;
            }
        }
        if (ok) s->misses[i] = 0;
        else if (s->misses[i] < 5) ++s->misses[i];
        uint32_t wait = ok ? period[i] : 150u << s->misses[i];
        if (!ok && s->read[i] == AUX && s->misses[i] >= 3) wait = 15000;
        s->due[i] = cfw_time_ms()+wait;
        return;
    }
}

static void complete(void *arg) {
    Job *j = arg;
    busy = 0;
    if (!visible || j->generation != generation) return;
    for (unsigned i=0; i<NUM; ++i) {
        Signal id = gauges[i];
        if (j->clear || j->result.item[id].valid) samples.item[id] = j->result.item[id];
    }
    resume_at = cfw_time_ms()+j->delay;
}

void live_visible(int on) {
    visible = on;
    ++generation;
    resume_at = cfw_time_ms();
    memset(&samples,0,sizeof samples);
}

void live_data(uint32_t id, const uint8_t *b, unsigned n) {
    if (!visible || !b || n < 2 || n > 128) return;
    double value;
    /* A binary 48..57 km/h ends in an ASCII digit. A numeric Parcel
       takes precedence over the UTF-16 fallback in that case. */
    if (id == 231 && n == 6 && b[0] == 0 && b[1] == 4) {
        unsigned v = 0;
        for (unsigned i=2; i<n; ++i) v = v*256u+b[i];
        if (v <= 400) publish(&samples,SPEED,v,cfw_time_ms());
    } else if (id == 231 && !n57_place_speed(b,n,&value)) {
        publish(&samples,SPEED,value,cfw_time_ms());
    }
    if (id == 236 && (n == 4 || n == 6)) {
        unsigned km = 0;
        for (unsigned i=2; i<n; ++i) km = km*256u + b[i];
        if (km <= 3000) publish(&samples,RANGE,km,cfw_time_ms());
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
        job = (Job){.generation=generation};
        busy = 1;
        if (cfw_job(collect,complete,&job)) busy = 0;
    }
}

void live_snapshot(Snapshot *out) {
    poll_snapshot((Provider){NULL,snapshot},cfw_time_ms(),out);
}
