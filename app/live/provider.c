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
#include "link.h"

static const Signal gauges[] = {RPM, CLT, OIL, VOLT, FUEL, SPEED};
enum { BASE = sizeof gauges / sizeof gauges[0], ENGINE = 3, ROAD = BASE-1,
       BAROMETER = BASE, MANIFOLD, INTAKE, NUM, ABSENT = -1, AUX = -2,
       STANDARD = -3, METER_V = ENGINE, VOLT_PROFILE = 3, BARO_TTL_MS = 5000 };
static const char *const labels[NUM] = {"rpm","coolant","oil","voltage","fuel","speed",
                                        "baro","map","iat"};
static const unsigned period[NUM] = {45, 800, 800, 1400, 4000, 200, 2000, 100, 1000};
typedef struct {
    unsigned generation, turbo_epoch, probe, failures, next, tries, slow;
    unsigned silence, scan, scanned, confirming;
    unsigned proven, group, group_failed, restarts;
    unsigned last_primary, retry_id; /* Primary probe index + 1, and retry flag. */
    uint32_t retry_due;
    unsigned primary_seen, id_unavailable, rpm_confirmations, generic_live;
    uint32_t generic_time;
    ExtraRule extra;
    int battery;
    /* A standard read may back up one engine signal independently. */
    unsigned backup[ENGINE], packed_oil, meter_tried;
    uint32_t backup_due[ENGINE];
    int ready, check_route, n20_profile, read[NUM];
    unsigned option[NUM], misses[NUM], switched[N57_PROFILE_READS];
    uint32_t due[NUM], probe_due;
    BoschN20 bosch;
    LogState route, id[4], readings[NUM][5], reconnect;
    N57Profile profile;
} Session;

typedef struct {
    unsigned generation, road_epoch, turbo_epoch, peak_epoch;
    int turbo, have_baro, lost;
    Sample baro, map;
    RoadMode road_mode;
    uint32_t delay;
    Snapshot result;
#ifdef SPORT_LINK_CLIENT
    unsigned link_mode;
    LinkFrame frame;
#endif
    int clear, replace;
    Observation event;
} Job;

static Session session;
static Job job;
static Snapshot samples;
static int visible, busy;
static unsigned generation, road_epoch;
static RoadMode road_mode;
static unsigned hmi_seen;
static uint32_t resume_at;
static int turbo;
static unsigned turbo_epoch, peak_epoch;
static Sample ambient;
static uint32_t boost_reference;

static int reached(uint32_t now, uint32_t due) {
    return (int32_t)(now-due) >= 0;
}

void live_reset_peak(void) {
    ++peak_epoch;
    samples.item[PEAK_BOOST]=(Sample){0};
}

static void clear_turbo(void) {
    ++turbo_epoch;
    ambient=(Sample){0};
    samples.item[BOOST]=samples.item[IAT]=(Sample){0};
}

void live_turbo(int enable) {
    if (turbo==!!enable) return;
    turbo=!!enable;
    clear_turbo();
}

static int fresh_baro(uint32_t now) {
    return ambient.valid && now-ambient.timestamp<=BARO_TTL_MS;
}

/* A new manifold pressure sample is the only event that can set a peak.
   Never re-evaluate an old manifold reading when BARO changes. */
static void turbo_complete(const Job *j, uint32_t now) {
    if (j->clear || j->lost) {
        clear_turbo();
        live_reset_peak();
        return;
    }
    if (!turbo || !j->turbo || turbo_epoch!=j->turbo_epoch) return;
    Sample iat=j->result.item[IAT];
    if (iat.valid && now-iat.timestamp<=IAT_TTL_MS) samples.item[IAT]=iat;
    if (j->baro.valid && now-j->baro.timestamp<=BARO_TTL_MS) ambient=j->baro;
    if (!j->map.valid || now-j->map.timestamp>BOOST_TTL_MS || !fresh_baro(now) ||
        j->peak_epoch!=peak_epoch) return;
    /* Both absolute pressures come from the same matched ECM in hPa.
       Preserve vacuum for the live reading, keep only positive peaks. */
    double bar=(j->map.value-ambient.value)/1000.0;
    publish(&samples,BOOST,bar,j->map.timestamp);
    boost_reference=ambient.timestamp;
    Sample peak=samples.item[PEAK_BOOST];
    if (samples.item[BOOST].valid && bar>0 && (!peak.valid || bar>peak.value))
        samples.item[PEAK_BOOST]=samples.item[BOOST];
}

/* Losing the DME must not invalidate the cluster or reset its retry timers. */
static void discover(Session *s, uint32_t when) {
    s->ready = 0;
    s->check_route = 1;
    s->probe_due = when;
    s->probe = s->tries = s->failures = 0;
    s->scan = s->scanned = s->confirming = s->silence = 0;
    s->last_primary=s->retry_id=0;
    s->bosch = BOSCH_NONE;
    s->proven=s->group=s->packed_oil=0;
    s->extra=EXTRA_NONE;
    s->battery=ABSENT;
    s->meter_tried=0;
    if (s->option[METER_V]==VOLT_PROFILE) {
        s->option[METER_V]=0;
        s->misses[METER_V]=0;
        s->due[METER_V]=when;
    }
    s->primary_seen=s->id_unavailable=s->rpm_confirmations=s->generic_live=0;
    memset(s->backup,0,sizeof s->backup);
    s->read[ROAD] = ABSENT;
    s->option[ROAD] = s->misses[ROAD] = 0;
    for (unsigned i=BASE; i<NUM; ++i) {
        s->read[i]=ABSENT;
        s->misses[i]=0;
    }
    memset(s->switched,0,sizeof s->switched);
    for (unsigned i=0; i<ENGINE; ++i) {
        s->backup_due[i]=when;
        s->read[i] = ABSENT;
        s->option[i] = s->misses[i] = 0;
    }
}

static int bind_engine(Session *s, const EngineDef *e, const CfwCarReply *reply, int exact) {
    N57Profile *p = &s->profile;
    if (n57_profile_builtin(e->definition,p) || !p->verified || p->target != e->address ||
        p->version != (e->kwp ? 3u : 2u) || strcmp(e->name,p->name)) return -1;
    int has_engine=0;
    for (unsigned i=0; i<p->count; ++i) has_engine|=p->reads[i].signal<=N57_OIL;
    if (!has_engine) return 0;
    for (unsigned i=0; i<ENGINE; ++i) {
        s->read[i]=ABSENT;
        s->option[i]=s->misses[i]=s->backup[i]=0;
        s->backup_due[i]=cfw_time_ms();
    }
    for (unsigned i=0; i<p->count; ++i)
        if (p->reads[i].signal <= N57_OIL) s->read[p->reads[i].signal] = (int)i;
    /* Optional signals require an exact identity. No target pressure or
       assumed sea-level substitute when either measured value is absent. */
    if (exact) {
        for (unsigned i=0; i<p->count; ++i) {
            switch (p->reads[i].signal) {
                case N57_BATTERY: s->battery=(int)i; break;
                case N57_BARO: s->read[BAROMETER]=(int)i; break;
                case N57_MAP:  s->read[MANIFOLD]=(int)i; break;
                case N57_IAT:  s->read[INTAKE]=(int)i; break;
            }
        }
        if (s->read[BAROMETER]<0 || s->read[MANIFOLD]<0)
            s->read[BAROMETER]=s->read[MANIFOLD]=ABSENT;
        s->group=!s->group_failed && p->version==3 && p->target==0x12 && !strcmp(p->name,"MEVD17KW");
        for (unsigned i=BASE; i<NUM; ++i) s->due[i]=cfw_time_ms();
    }
    s->extra=exact ? sport_extra(e->name,e->address,reply) : EXTRA_NONE;
    if (s->extra==MSS60_COOLANT) s->read[N57_COOLANT]=AUX;
    for (unsigned i=0;i<ENGINE;++i)
        if (s->read[i]==ABSENT && e->address==0x12) s->read[i]=STANDARD;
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
    s->last_primary=s->retry_id=0;
    s->ready = 1;
    return 1;
}

static const uint8_t kwp[] = {0x1a,0x80}, uds[] = {0x22,0xf1,0x50};
static void backoff(Session *s) {
    /* Valid but unknown primary ID, or two unavailable ID services.
       In the latter case, first verify the standard RPM response twice.
       No manufacturer block, alternate bank or boost without a profile. */
    int probe=s->tries>=3 && s->id_unavailable==3;
    if (s->tries && (s->primary_seen || probe) && s->read[0]==ABSENT) {
        unsigned count=s->primary_seen ? ENGINE : 1;
        for (unsigned i=0;i<count;++i) {
            s->read[i]=STANDARD;
            s->due[i]=cfw_time_ms();
        }
        cfw_log("Sport Display: no engine profile, trying standard engine readings");
    }
    /* During the 3 and 6 second waits after a proven primary goes
       silent, repeat just its ID. Keep the full sweep deadline and
       eventual 12 second backoff. Never use a hint to decode a sample. */
    /* The other primary protocol may have answered "unsupported"
       just as the engine returned. Never retry a refused protocol. */
    int timed_out=s->last_primary && (s->silence & (1u<<(s->last_primary-1)));
    if (!timed_out || s->id_unavailable!=3 || (s->silence&12)!=12 ||
        s->confirming || s->read[0]!=ABSENT) s->last_primary=0;
    s->retry_id=s->last_primary && (s->tries==1 || s->tries==2);
    s->retry_due=cfw_time_ms()+500;
    s->primary_seen=s->id_unavailable=0;
    s->scan = s->confirming = s->probe = s->silence = 0;
    s->check_route = 1;
    s->probe_due = cfw_time_ms() + (1500u << s->tries);
    if (s->tries < 3) ++s->tries;
}

/* One bounded round of functional identification after silence on both
   addresses and protocols. Stock CFW owns the tester. A response on that
   same route can guide a fresh physical query, never authorize decoding
   from a partial/truncated CfwCarIdent. No other ECU is polled for data. */
static void functional(Session *s, Job *j) {
    static CfwCarIdent replies[CFW_CAR_IDENT_MAX];
    int k = s->scan==1;
    CfwCarStep step = {k ? kwp : uds, k ? 2u : 3u};
    int n = cfw_car_identify_all(k ? 0xef : 0xdf,&step,replies,CFW_CAR_IDENT_MAX,450,100);
    j->event=(Observation){.type=OBS_SCAN,.rc=n<0 ? -1 : n ? 0 : 2};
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
    if (s->retry_id) s->probe=s->last_primary-1;
    unsigned target = s->probe < 2 ? 0x12 : 0x13;
    unsigned k = !(s->probe & 1);
    CfwCarStep step = {k ? kwp : uds, k ? 2u : 3u};
    CfwCarReply reply = {0};
    N57Response id = {0};
    const EngineDef *e = NULL;
    /* Once a primary source is delivering RPM, keep rare ID rechecks
       shorter than sample expiry. Do not let an absent bank stall it. */
    int primary_active=s->generic_live && cfw_time_ms()-s->generic_time<500;
    if (s->retry_id) s->retry_due=cfw_time_ms()+1000;
    int rc = cfw_car_query(target,&step,1,0,primary_active ? 180 : 450,&reply);
    const char *result = sport_failure(rc,reply.nrc);
    if (target==0x12 && !reply.cached &&
        (rc==2 || (rc==1 && reply.size==3 && reply.bytes[0]==0x7f &&
         reply.bytes[1]==step.bytes[0] && reply.bytes[2]==reply.nrc &&
         (reply.nrc==0x11 || reply.nrc==0x12 || reply.nrc==0x31))))
        s->id_unavailable|=1u<<s->probe;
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
        if (target==0x12 && !e && revision!=(k ? 0xffffu : 0xffffffu) &&
            (k ? variant && variant!=0xffff : revision!=0)) s->primary_seen=1;
        int replacing=s->read[0]==STANDARD;
        int match = e ? bind_engine(s,e,&reply,!engine_used_fallback(e,&id)) : 0;
        j->replace=replacing && match>0;
        result = !e ? "unmatched" : match < 0 ? "invalid-profile" : !match ? "no-gauges" :
                 engine_used_fallback(e,&id) ? "compatible" : "exact";
        key = (revision ^ (variant<<16)) + 0x1000u;
    }
    j->event=(Observation){.type=OBS_ID,.rc=rc,.nrc=reply.nrc,
        .info.id={result,e ? e->name : NULL,target,k,revision,variant,id.size!=0,0}};
    if (s->ready) {
        for (unsigned i=0;i<ENGINE;++i)
            if (s->read[i]==ABSENT) j->event.info.id.absent|=1u<<gauges[i];
    }
    if (sport_log_due(&s->id[s->probe],key,!s->ready))
        cfw_log("Sport Display: ID target=%02X %s result=%s rc=%d nrc=%02X bytes=%u index=%04X variant=%04X profile=%s matched=%04X",
                target,k ? "KWP" : "UDS",result,rc,reply.nrc,(rc==0 || rc==1) ? reply.size : 0u,revision,variant,
                e ? e->name : "-",e ? e->diag : 0u);
    uint32_t now = cfw_time_ms();
    if (s->ready) {
        /* Prefer UDS only on first discovery, never disturb a working meter. */
        if (!k && s->probe == 1 && !s->tries)
            for (unsigned i=ENGINE; i<ROAD; ++i)
                if (!s->misses[i] && !s->readings[i][0].seen) s->option[i] = 1;
        return;
    }
    if (rc == -1 && reply.nrc != CFW_CAR_MOST) j->delay = 3000;
    if (s->retry_id) {
        /* A retry is not part of the next full identification round.
           Stop on any reply, including a refusal or malformed identity. */
        s->probe=s->primary_seen=s->id_unavailable=0;
        if (rc!=2) s->last_primary=s->retry_id=0;
        return;
    }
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
    if (s->probe==1 && primary_active) {
        backoff(s);
    } else if (++s->probe == 4) {
        if (s->silence==15 && !s->scanned) {
            s->scanned = s->scan = 1;
            s->probe_due = now+100;
        } else backoff(s);
    } else s->probe_due = now + 100;
}

/* Exact profile mappings only. Keep raw pressures private to this job,
   and decode shared IAT from the RPM block without another bus request. */
static int turbo_read(Session *s, Job *j, unsigned channel, unsigned at,
                      const CfwCarReply *reply, const ReadReport *report, uint32_t now) {
    int ok=0;
    for (unsigned i=BASE; i<NUM; ++i) {
        if (s->read[i]<0) continue;
        const N57Read *r=s->profile.reads+s->read[i];
        double value;
        if (r->job!=at || n57_decode(r,reply->bytes,reply->size,&value)) continue;
        if (i==INTAKE) {
            /* An unavailable 8-bit sensor (FF) can decode to 143.25 °C. */
            if (r->width==1 && reply->bytes[r->offset]==0xff) continue;
            publish(&j->result,IAT,value,now);
        } else {
            /* All measured pressure jobs in this profile set are single
               values. Reject extra block data rather than assuming a layout. */
            if (reply->size!=r->offset+r->width) continue;
            Sample *pressure=i==BAROMETER ? &j->baro : &j->map;
            *pressure=(Sample){value,now,1};
        }
        s->due[i]=now+period[i];
        s->misses[i]=0;
        if (i==channel) ok=1;
        else sport_log_read(&s->readings[i][0],labels[i],"profile",report,1);
    }
    return ok;
}

/* A confirmed KWP N20 may reject F0 and still serve the measured
   pressure DIDs directly. Do not convert unrelated KWP local identifiers. */
static int n20_pressure_direct(Session *s, unsigned channel, unsigned at) {
    if (s->bosch!=BOSCH_MEVD174K || (channel!=BAROMETER && channel!=MANIFOLD)) return 0;
    N57Job *spec=&s->profile.jobs[at];
    N57Read *r=&s->profile.reads[s->read[channel]];
    uint8_t did=channel==MANIFOLD ? 0x05 : 0x01;
    const uint8_t define[]={0x2c,0xf0,2,1,2,0x42,did,1};
    if (spec->step_count!=2 || spec->steps[1].size!=sizeof define ||
        memcmp(spec->steps[1].request,define,sizeof define) || r->width!=2 || r->offset!=2) return 0;
    spec->step_count=0;
    spec->read=(N57Step){.request={0x22,0x42,did},.size=3,
                         .prefix={0x62,0x42,did},.prefix_size=3};
    memcpy(r->prefix,spec->read.prefix,3);
    r->prefix_size=r->offset=3;
    return 1;
}

/* One profile job can supply multiple readings. An invalid sibling value
   never discards a valid one or replaces a working direct read. */
static int engine_read(Session *s, unsigned channel, Job *j, ReadReport *report, int *adapted) {
    N57Profile *p = &s->profile;
    int index=channel==METER_V ? s->battery : s->read[channel];
    if (index<0 || (unsigned)index>=p->count) return 0;
    unsigned at = p->reads[index].job;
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
        if (!s->switched[at] && (refused || (block && report->rc == 2)) &&
            (n20_pressure_direct(s,channel,at) ||
             (spec->read.request[0]==0x22 && !(block ? n57_job_direct(p,at) : n57_job_dynamic(p,at))))) {
            s->switched[at] = 1;
            *adapted = 1;
        }
        return 0;
    }
    /* Parser guarantees one value per profile F0. An old grouped reply
       may contain a plausible but unrelated word at the same offset. */
    if (spec->read.request[0]==0x21 && reply.size!=2+p->reads[index].width) return 0;
    int block = s->n20_profile && report->request == 0x224000;
    if (block && s->bosch && (s->bosch == BOSCH_MEVD174K ? (reply.size < 43 || reply.size > 47) :
                                                 reply.size < 31)) return 0;
    uint32_t now = cfw_time_ms();
    if (s->battery>=0 && s->option[METER_V]==VOLT_PROFILE) {
        const N57Read *r=&p->reads[s->battery];
        double v;
        if (r->job==at && (report->request==0x224000 || reply.size==r->offset+r->width) &&
            !n57_decode(r,reply.bytes,reply.size,&v) &&
            (r->width!=1 || reply.bytes[r->offset]!=0xff) && v>=9 && v<=16.5) {
            publish(&j->result,VOLT,v,now);
            s->due[METER_V]=now+period[METER_V];
            s->misses[METER_V]=0;
        }
    }
    if (s->extra==MSV80_PACKED && s->packed_oil && report->request==0x224000 &&
        reply.size==47 && !memcmp(reply.bytes,"\x62\x40\x00",3) && reply.bytes[30]!=0xff) {
        double v=reply.bytes[30]*0.75-48;
        if (v>=-40 && v<=180) {
            publish(&j->result,OIL,v,now);
            s->due[N57_OIL]=now+period[N57_OIL];
            s->misses[N57_OIL]=s->backup[N57_OIL]=0;
        }
    }
    for (unsigned i=0; i<ENGINE; ++i) {
        if (s->read[i] < 0 || s->option[i]) continue;
        const N57Read *r = &p->reads[s->read[i]];
        double value;
        if (r->job != at || n57_decode(r,reply.bytes,reply.size,&value)) continue;
        if (i==N57_COOLANT && r->width==1 && reply.bytes[r->offset]==0xff) continue;
        if (block && ((i == 0 && value > 9000) ||
            (i == 1 && (reply.bytes[r->offset] == 0xff || value < -40 || value > 150)))) continue;
        publish(&j->result,gauges[i],value,now);
        if (j->result.item[gauges[i]].valid) {
            s->backup[i]=0;
            s->due[i] = now + period[i];
            s->misses[i] = 0;
            if (i != channel) sport_log_read(&s->readings[i][0],labels[i],"profile",report,1);
        }
    }
    if (s->extra==MSS60_CONFIRM && report->request==0x21f0) {
        /* Same exact S65 measurement catalog, different hardware. Only
           enable 5802 after valid standalone 5800 and 581C in this session. */
        if (j->result.item[RPM].valid) s->proven|=1u<<N57_RPM;
        if (j->result.item[OIL].valid) s->proven|=1u<<N57_OIL;
        unsigned proof=(1u<<N57_RPM)|(1u<<N57_OIL);
        if ((s->proven & proof)==proof) {
            s->extra=MSS60_COOLANT;
            s->read[N57_COOLANT]=AUX;
            s->misses[N57_COOLANT]=s->backup[N57_COOLANT]=0;
            s->due[N57_COOLANT]=now;
            cfw_log("Sport Display: MSS60 coolant enabled after RPM and oil confirmation");
        }
    }
    if (j->turbo) {
        int optional=turbo_read(s,j,channel,at,&reply,report,now);
        if (channel>=BASE) return optional;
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

static int disconnected(const ReadReport *report) {
    return report->rc==-1 && (report->nrc==CFW_CAR_LOST || report->nrc>=CFW_CAR_OPEN);
}

static void observe_read(Job *j, unsigned i, const ReadReport *r, int ok) {
    /* Pressure is assembled across multiple jobs. Its validity is taken
       from the merged sample rather than from either component alone. */
    Signal id=i<BASE ? gauges[i] : i==INTAKE ? IAT : SIGNALS;
    j->event=(Observation){.type=OBS_READ,.rc=r->rc,.nrc=r->nrc,.info.read={id,ok,r->request,r->size,r->service}};
}

/* Live Monitor's KWP F0 grouping (src/transport.c), limited to the three
   measured N55 words. First prove each individual reply. Rebuild the block
   in one CFW job every time, as another client may use it between jobs. */
static int pressure_group(Session *s, Job *j) {
    static const unsigned channels[]={MANIFOLD,BAROMETER,N57_OIL};
    static const uint8_t clear[]={0x2c,0xf0,4}, read[]={0x21,0xf0};
    uint8_t define[20]={0x2c,0xf0};
    const CfwCarStep steps[]={{clear,sizeof clear},{define,sizeof define},{read,sizeof read}};
    const N57Read *field[3];
    for (unsigned k=0; k<3; ++k) {
        unsigned i=channels[k];
        if (!(s->proven & (1u<<i)) || s->read[i]<0) return 0;
        field[k]=&s->profile.reads[s->read[i]];
        const N57Job *job=s->profile.jobs+field[k]->job;
        const N57Step *d=&job->steps[1];
        if (field[k]->width!=2 || field[k]->offset!=2 || job->step_count!=2 ||
            job->steps[0].size!=3 || memcmp(job->steps[0].request,clear,3) ||
            job->read.size!=2 || memcmp(job->read.request,read,2) ||
            d->size!=8 || memcmp(d->request,"\x2c\xf0\x02\x01\x02",5)) return 0;
        memcpy(define+2+6*k,d->request+2,6);
        define[3+6*k]=(uint8_t)(1+2*k);
    }
    if (!n57_request_allowed(define,sizeof define,(const uint8_t *)"\x6c\xf0",2)) return 0;
    ReadReport report;
    CfwCarReply r={0};
    int frame=!sport_query(s->profile.target,steps,3,300,&r,&report) &&
              r.size==8 && !memcmp(r.bytes,"\x61\xf0",2);
    uint32_t now=cfw_time_ms();
    unsigned valid=0;
    for (unsigned k=0; k<3 && frame; ++k) {
        unsigned i=channels[k];
        N57Read local=*field[k];
        local.offset+=2*k;
        double value;
        if (n57_decode(&local,r.bytes,r.size,&value)) continue;
        if (i==MANIFOLD) j->map=(Sample){value,now,1};
        if (i==BAROMETER) j->baro=(Sample){value,now,1};
        if (i==N57_OIL) publish(&j->result,OIL,value,now);
        s->due[i]=now+period[i];
        s->misses[i]=0;
        ++valid;
    }
    observe_read(j,N57_OIL,&report,j->result.item[OIL].valid);
    if (valid!=3) {
        /* Keep independently valid readings. Don't record a peak from a
           broken pair or count an optional failure against the engine. */
        if (!j->baro.valid) j->map.valid=0;
        s->group=0;
        s->group_failed=1;
        j->lost=disconnected(&report);
        if (j->lost) j->delay=3000;
        cfw_log("Sport Display: pressure group unavailable, retrying individual jobs");
    }
    return 1;
}

static void read_channel(Session *s, Job *j, unsigned i) {
    ReadReport report = {.rc=-2};
    unsigned option = s->option[i];
    int ok, retry = 0;
    double value;
    const char *source;
    if (i==MANIFOLD && s->group && pressure_group(s,j)) return;
    if (i==ROAD) {
        /* Optional speed failures cannot count against the engine or meters.
           Stop cycling after one failed pass, then retry at low frequency. */
        static const char *const methods[]={"OBD","IVKMH","IVKMH-block"};
        unsigned count = (unsigned)s->read[ROAD];
        ok = road_read(option,&value,&report);
        observe_read(j,i,&report,ok);
        j->lost=disconnected(&report);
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
    int standard=i<ENGINE && (s->read[i]==STANDARD || s->backup[i]);
    if (standard) {
        source="standard";
        ok=sport_standard(gauges[i],&value,&report);
        if (!s->ready && i==N57_RPM && s->read[N57_COOLANT]==ABSENT) {
            if (!ok) s->rpm_confirmations=0;
            else if (++s->rpm_confirmations==1) {
                s->due[i]=cfw_time_ms()+150;
                return;
            } else {
                for (unsigned k=1;k<ENGINE;++k) {
                    s->read[k]=STANDARD;
                    s->due[k]=cfw_time_ms();
                }
                cfw_log("Sport Display: standard RPM confirmed, checking standard temperatures");
            }
        }
        if (!s->ready && i==N57_RPM) {
            if (s->generic_live && !ok && report.rc>=0 && !s->probe && !s->scan) {
                /* The previously working source disappeared. Recheck the
                   profile now instead of waiting up to a full retry cycle. */
                s->probe_due=cfw_time_ms()+100;
                s->due[i]=cfw_time_ms()+250;
                s->generic_live=0;
                observe_read(j,i,&report,0);
                sport_log_read(&s->readings[i][4],labels[i],source,&report,0);
                return;
            }
            s->generic_live=ok;
            if (ok) s->generic_time=cfw_time_ms();
        }
        if (ok) publish(&j->result,gauges[i],value,cfw_time_ms());
        else if (s->backup[i]) {
            s->backup[i]=0;
            s->backup_due[i]=cfw_time_ms()+15000;
        }
    } else if (i==METER_V && option==VOLT_PROFILE) {
        source="ECU";
        ok=engine_read(s,i,j,&report,&retry);
        if (!ok && !retry && (report.rc>=0 || (report.rc==-1 && report.nrc==CFW_CAR_MOST)))
            s->option[i]=0;
    } else if (s->read[i] == AUX) {
        source = "supplement";
        ok = sport_aux(gauges[i],option,&value,&report);
        if (ok) publish(&j->result,gauges[i],value,cfw_time_ms());
        /* CFW_CAR_MOST concerns one request. A missing service or lost
           connection gives no evidence against this particular source. */
        else if (i>=ENGINE && (report.rc>=0 || (report.rc==-1 && report.nrc==CFW_CAR_MOST))) {
            s->option[i]=(option+1)%3;
            if (i==METER_V && s->battery>=0) {
                s->meter_tried|=1u<<option;
                if (s->meter_tried==7) {
                    s->option[i]=VOLT_PROFILE;
                    retry=1;
                    s->meter_tried=0;
                }
            }
        }
    } else if (option) {
        source = "direct";
        BoschDiag d;
        ok = bosch_read(s->bosch,gauges[i],option-1,&value,&d);
        report = (ReadReport){0x12,0x220000u+d.did,d.size,d.nrc,d.rc,0};
        if (ok) publish(&j->result,gauges[i],value,cfw_time_ms());
    } else {
        source = "profile";
        ok = engine_read(s,i,j,&report,&retry);
    }
    observe_read(j,i,&report,ok);
    j->lost=disconnected(&report);
    sport_log_read(&s->readings[i][standard ? 4 : option],labels[i],source,&report,ok);
    if (!standard && s->ready && s->probe<2 && j->result.item[RPM].valid)
        s->last_primary=s->probe+1;
    if (i<ENGINE && s->read[i]!=STANDARD && (s->read[i]!=AUX || !ok)) {
        /* Complete one bounded pass through eligible methods before
           counting a channel failure. Never rotate on a service error. */
        unsigned count = bosch_count(s->bosch,gauges[i]);
        if (ok) s->failures = s->restarts = 0;
        else if (!retry) {
            if (!standard && count && (report.rc == 0 || report.rc == 2 ||
                (report.rc == 1 && (report.nrc == 0x31 || report.nrc == 0x11 || report.nrc == 0x12)))) {
                s->option[i] = option < count ? option+1 : 0;
                retry = s->option[i] != 0;
            }
            if (!standard && !retry && s->profile.target==0x12 &&
                (report.rc==0 || report.rc==2 || (report.rc==1 &&
                 (report.nrc==0x31 || report.nrc==0x11 || report.nrc==0x12)))) {
                if (i==N57_OIL && s->extra==MSV80_PACKED) s->packed_oil=1;
                if (reached(cfw_time_ms(),s->backup_due[i])) {
                    s->backup[i]=1;
                    retry=1;
                }
            }
            if (j->result.item[RPM].valid || j->result.item[CLT].valid || j->result.item[OIL].valid)
                s->failures = s->restarts = 0;
            else if (s->read[i]!=AUX && !retry && ++s->failures >= 5) {
                if (sport_log_due(&s->reconnect,1,1))
                    cfw_log("Sport Display: engine reads lost, restarting identification");
                unsigned hint=j->lost ? 0 : s->last_primary;
                discover(s,cfw_time_ms()+(1500u<<s->restarts));
                s->last_primary=hint;
                if (s->restarts<3) ++s->restarts;
                j->clear = 1;
                return;
            }
        }
    }
    if (ok) {
        s->misses[i]=0;
        if (i==METER_V) s->meter_tried=0;
        if (i>=BASE || (i==N57_OIL && !standard && !option && report.request==0x21f0 &&
                        report.size==4)) s->proven|=1u<<i;
    }
    else if (!retry && s->misses[i] < 5) ++s->misses[i];
    uint32_t wait = ok ? period[i] : retry ? 100u : 150u << s->misses[i];
    if (!ok && !retry && (s->read[i] == AUX || s->read[i]==STANDARD || i>=BASE) && s->misses[i] >= 3)
        wait=(i>=BASE && report.rc==2 && (s->proven & (1u<<i))) ? 2000u : 15000u;
    if (!s->ready && standard && !ok) wait=15000;
    s->due[i] = cfw_time_ms()+wait;
    /* A refused meter request must never stall a healthy engine, or vice versa. */
    if (report.rc == -1 && report.nrc != CFW_CAR_MOST) {
        s->due[i] = cfw_time_ms()+3000;
        if (j->lost) j->delay = 3000;
    }
}

static int shares_engine_job(const Session *s, unsigned i) {
    unsigned job=s->profile.reads[s->read[i]].job;
    for (unsigned k=0; k<ENGINE; ++k)
        if (s->read[k]>=0 && !s->option[k] && !s->backup[k] && s->profile.reads[s->read[k]].job==job)
            return 1;
    return 0;
}

static void stock_collect(void *arg) {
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
    /* Leave enough room for a 450 ms timeout before the normal sweep. */
    if (s->retry_id && reached(now+600,s->probe_due)) s->retry_id=0;
    if (s->retry_id && reached(now,s->retry_due)) {
        identify(s,j);
        return;
    }
    if (!s->ready && reached(now,s->probe_due)) {
        if (s->check_route) {
            s->check_route = 0;
            if (!sport_route(&s->route,&j->event)) j->delay = 3000;
        } else if (s->scan) functional(s,j);
        else identify(s,j);
        return;
    }
    if (s->turbo_epoch!=j->turbo_epoch) {
        s->turbo_epoch=j->turbo_epoch;
        for (unsigned i=BASE; i<NUM; ++i)
            if (!s->misses[i]) s->due[i]=now;
    }
    /* The original schedule runs unchanged until optional data is requested. */
    unsigned count=j->turbo ? NUM : BASE;
    j->delay = !s->ready && s->probe_due-now < 1000 ? s->probe_due-now : 1000;
    if (s->retry_id && s->retry_due-now < j->delay) j->delay=s->retry_due-now;
    for (unsigned n=0; n<count; ++n) {
        unsigned i;
        if (n == (s->slow ? count-1 : 0)) i=0;
        else i=1+(s->next+n-(s->slow ? 0 : 1))%(count-1);
        if (s->read[i]==ABSENT) continue;
        if (i>=BASE && (shares_engine_job(s,i) || (i==MANIFOLD && !j->have_baro))) continue;
        if (i==ROAD && j->road_mode!=ROAD_QUERY) {
            /* Only N47 may fall back on silence. E84 needs a moving cue. */
            if (s->read[ROAD]!=ROAD_OBD_ONLY || j->road_mode!=ROAD_INVALID) continue;
        }
        if (!reached(now,s->due[i])) {
            if (s->due[i]-now < j->delay) j->delay = s->due[i]-now;
            continue;
        }
        j->delay = 0;
        /* Interleave slow channels with RPM, even when the bus is busy. */
        s->slow = i == 0;
        if (i) s->next = i%(count-1);
        read_channel(s,j,i);
        if (j->lost && !j->clear) {
            /* Re-establish all profile and supplemental permissions before
               using a new transport session. Keep independent HMI data. */
            discover(s,cfw_time_ms()+3000);
            j->clear=1;
            j->delay=3000;
        }
        return;
    }
}

#ifdef SPORT_LINK_CLIENT
#include "link_client.inc"
#else
#define collect stock_collect
#endif
#ifdef SPORT_LINK_HELPER
unsigned link_profile(const char *name) {
    for (unsigned i=0;name && i<sizeof engines/sizeof *engines;i++)
        if (!strcmp(name,engines[i].name)) return i+1;
    return 0;
}
void link_speed_mode(unsigned mode) {
    RoadMode next=mode==1 ? ROAD_QUERY : mode==2 ? ROAD_PARKED : ROAD_INVALID;
    if (next!=road_mode) {
        road_mode=next;
        ++road_epoch;
        samples.item[SPEED]=(Sample){0};
    }
}
#endif

static void complete(void *arg) {
    Job *j = arg;
    busy = 0;
    if (!visible || j->generation != generation) return;
    uint32_t now=cfw_time_ms();
    if (j->event.type==OBS_READ && j->event.info.read.signal==SPEED && j->road_epoch!=road_epoch)
        j->event.info.read.signal=SIGNALS;
    status_complete(&j->event,now,j->clear);
#ifdef SPORT_LINK_CLIENT
    if (j->link_mode) {
        link_complete(j,now);
        resume_at=now+j->delay;
        return;
    }
#endif
    for (unsigned i=0; i<BASE; ++i) {
        Signal id = gauges[i];
        if (i==ROAD) {
            if (j->road_epoch!=road_epoch || road_mode==ROAD_LEGACY || road_mode==ROAD_PARKED || road_mode==ROAD_TAGGED) continue;
            if (j->clear) samples.item[SPEED]=(Sample){0};
        }
        if (((j->clear || j->replace) && i < ENGINE) || j->result.item[id].valid) samples.item[id] = j->result.item[id];
        if (j->result.item[id].valid) status_sample(id);
    }
    turbo_complete(j,now);
    resume_at = now+j->delay;
}

void live_visible(int on) {
    visible = on;
#ifdef SPORT_LINK_CLIENT
    displayed=0;
#endif
    status_reset();
    road_mode = ROAD_INVALID;
    hmi_seen = 0;
    ambient=(Sample){0};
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
        status_hmi(SPEED,mode);
        if (!(hmi_seen&1u)) {
            static const char *const types[]={"unsupported","legacy","parked","query","tagged"};
            cfw_log("Sport Display: speed event bytes=%u mode=%s",n,types[mode]);
            hmi_seen|=1u;
        }
        if (mode!=road_mode) {
            ++road_epoch;
            road_mode=mode;
            samples.item[SPEED]=(Sample){0};
            if (mode==ROAD_QUERY) resume_at=cfw_time_ms();
        }
        if (mode==ROAD_TAGGED) status_sample(SPEED);
        if (mode==ROAD_PARKED || mode==ROAD_LEGACY || mode==ROAD_TAGGED)
            publish(&samples,SPEED,kmh,cfw_time_ms());
    }
    if (id==236) {
        unsigned km;
        int ok=range_event(b,n,&km);
        status_hmi(RANGE,ok);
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
#ifndef SPORT_LINK_HELPER
        if ((road_mode==ROAD_LEGACY || road_mode==ROAD_PARKED) &&
            now-samples.item[SPEED].timestamp > (road_mode==ROAD_PARKED ? 1500u : 750u)) {
            road_mode=ROAD_INVALID;
            ++road_epoch;
        }
        if (road_mode==ROAD_TAGGED && now-samples.item[SPEED].timestamp>1500u) {
            road_mode=ROAD_QUERY;
            ++road_epoch;
        }
#endif
        job = (Job){.generation=generation,.road_epoch=road_epoch,.road_mode=road_mode,
                    .turbo=turbo,.turbo_epoch=turbo_epoch,.peak_epoch=peak_epoch,
                    .have_baro=fresh_baro(now)};
        busy = 1;
        if (cfw_job(collect,complete,&job)) busy = 0;
    }
}

void live_snapshot(Snapshot *out) {
    uint32_t now = cfw_time_ms();
    poll_snapshot((Provider){NULL,snapshot},now,out);
#ifdef SPORT_LINK_CLIENT
    if (displayed==LINK_READ && now-shown.stamp>LINK_FRESH) {
        for(unsigned i=0;i<SIGNALS;i++) if(i!=RANGE && (i!=SPEED ||
            road_mode==ROAD_INVALID || road_mode==ROAD_QUERY)) out->item[i]=(Sample){0};
    }
#endif
    /* A newer atmospheric sample must not revive an expired pressure pair. */
    if (now-boost_reference>BARO_TTL_MS) out->item[BOOST]=(Sample){0};
    /* Preserve the full 1 Hz event interval without extending ECU samples. */
    Sample hmi=samples.item[SPEED];
    if (visible && (road_mode==ROAD_PARKED || road_mode==ROAD_TAGGED) &&
        hmi.valid && now-hmi.timestamp<=1500) out->item[SPEED]=hmi;
}

void live_status(LiveStatus *out) {
    Snapshot fresh;
    live_snapshot(&fresh);
    status_snapshot(out,&fresh,visible,busy && job.generation==generation);
    out->transport=visible ? "MOIP" : "--";
#ifdef SPORT_LINK_CLIENT
    link_status(out,&fresh);
#endif
}
