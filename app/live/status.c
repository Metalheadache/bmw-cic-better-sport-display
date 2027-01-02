/* The app thread is the only reader and writer of this state. Diagnostic
   callbacks run after the generation check in complete(). A Settings refresh
   never submits a job, waits for the worker or reads the worker's Session. */
#include "diagnostics.h"
#include "road.h"
#include <string.h>

static LiveStatus last;
static unsigned rank, completed, offline;
static uint32_t completed_at;
static const Signal engine_signals[]={RPM,CLT,OIL};

void status_reset(void) {
    last=(LiveStatus){0};
    rank=completed=offline=0;
}

/* Cluster broadcasts have independent lifetimes across transport changes. */
void status_reset_route(void) {
    const char *speed=last.speed_event, *range=last.range_event;
    const char *speed_state=last.reading[SPEED], *range_state=last.reading[RANGE];
    status_reset();
    last.speed_event=speed;
    last.range_event=range;
    last.reading[SPEED]=speed_state;
    last.reading[RANGE]=range_state;
}

static void reset_id(const char *state) {
    rank=0;
    last.match=state;
    last.protocol=last.profile=NULL;
    last.target=last.revision=last.variant=last.identified=last.nrc=0;
}

/* Keep only the last accepted profile through read failures, route retries
   and silent identification attempts. Any different direct identification
   invalidates the old evidence, even if the new ECU has no usable profile. */
static void remember_id(const Observation *e, unsigned priority) {
    StatusIdentity *id=&last.confirmed;
    if (!last.identified) return;
    int accepted=priority==5 && last.profile;
    int same=accepted && id->target && id->target==last.target &&
        id->variant==last.variant && id->revision==last.revision &&
        !strcmp(id->protocol,last.protocol) && !strcmp(id->profile,last.profile);
    for (unsigned i=0;i<3;++i) {
        Signal signal=engine_signals[i];
        if (!same || (e->info.id.absent & (1u<<signal)))
            last.failure[signal]=(StatusFailure){0};
    }
    *id=accepted ? (StatusIdentity){last.match,last.protocol,last.profile,
        last.target,last.revision,last.variant} : (StatusIdentity){0};
}

/* Keep the most useful identification in a sweep. A valid unknown KWP ID
   must survive a later UDS timeout or a silent secondary controller. */
static void identify(const Observation *e) {
    const char *match;
    unsigned priority;
    if (e->info.id.identified) {
        const char *s=e->info.id.result;
        match=!strcmp(s,"exact") ? "EXACT" : !strcmp(s,"compatible") ? "COMPATIBLE" :
              !strcmp(s,"unmatched") ? "UNMATCHED" : !strcmp(s,"no-gauges") ? "NO GAUGES" : "INVALID";
        priority=(!strcmp(s,"exact") || !strcmp(s,"compatible")) ? 5 : 4;
    } else if (e->rc==1) {
        match="REJECTED"; priority=3;
    } else if (e->rc==2) {
        match="NO REPLY"; priority=1;
    } else if (e->rc==-1 && e->nrc==CFW_CAR_MOST) {
        match="MOST ERROR"; priority=2;
    } else if (e->rc==-1) {
        /* An unavailable service says nothing about which ECU is fitted. */
        return;
    } else {
        match="INVALID"; priority=2;
    }
    if (priority<=rank) return;
    rank=priority;
    last.match=match;
    last.target=e->info.id.target;
    last.protocol=e->info.id.kwp ? "KWP" : "UDS";
    last.profile=e->info.id.profile;
    last.identified=e->info.id.identified;
    last.revision=e->info.id.revision;
    last.variant=e->info.id.variant;
    last.nrc=e->rc==1 ? e->nrc : 0;
    remember_id(e,priority);
    for (unsigned i=0;i<3;++i) {
        Signal id=engine_signals[i];
        last.reading[id]=priority==5 ?
            (e->info.id.absent & (1u<<id) ? "UNSUPPORTED" : NULL) :
            priority==4 ? "UNSUPPORTED" : match;
    }
}

static void connection(const Observation *e) {
    static const char *const hints[]={"--","UNKNOWN","OFF","ON"};
    /* Functional discovery has no reason code on failure. Retain the
       last known connection until a direct request supplies evidence. */
    if (e->type==OBS_SCAN && e->rc<0) return;
    if (e->type==OBS_ROUTE) {
        /* Reusing a route need not produce a second probe note. Preserve
           the last reported pair until a new one or a connection failure. */
        if (e->info.route.tester || e->info.route.responder) {
            last.tester=e->info.route.tester;
            last.responder=e->info.route.responder;
        }
        /* Retry results sometimes omit net=. Keep the previous hint only
           for the same uninterrupted open failure. */
        if (!e->rc || e->info.route.network || last.reason!=e->nrc)
            last.network=hints[e->info.route.network];
    }
    if (e->rc==-1) {
        /* A MOST error applies to just one request, not the connection. */
        if (e->nrc==CFW_CAR_MOST && e->type!=OBS_ROUTE) return;
        if (e->type!=OBS_ROUTE && last.reason!=e->nrc) last.network=NULL;
        last.tester=last.responder=0;
        last.reason=e->nrc;
        last.connection=e->nrc>=CFW_CAR_OPEN ? "OPEN FAILED" :
                        e->nrc==CFW_CAR_LOST ? "LOST" :
                        e->nrc==CFW_CAR_MOST ? "MOST ERROR" : "UNAVAILABLE";
        offline=1;
    } else if (e->rc>=0) {
        /* A query may recover without another explicit route probe. */
        if (offline && e->type!=OBS_ROUTE) last.network=NULL;
        last.connection="OPEN";
        last.reason=offline=0;
    }
}

static int standard_read(unsigned request) {
    return request==0x22f40c || request==0x22f405 || request==0x22f45c;
}

void status_complete(const Observation *e, uint32_t now, int clear) {
    if (e->type==OBS_NONE) return;
    completed=1;
    completed_at=now;
    connection(e);
    /* Each sweep starts with a route probe. A change of protocol, ID or
       reachability must replace even the strongest previous unmatched ID. */
    if (e->type==OBS_ROUTE) {
        reset_id(offline ? NULL : "SEARCHING");
        for (unsigned i=0;i<3;++i) {
            Signal id=engine_signals[i];
            last.reading[id]=NULL;
            /* Standard-only trials have no confirmed profile to carry
               across a new sweep. */
            if (!last.confirmed.target) last.failure[id]=(StatusFailure){0};
        }
    }
    if (e->type==OBS_ID) identify(e);
    if (e->type==OBS_READ && !offline && e->info.read.signal<SIGNALS && !e->info.read.ok) {
        Signal id=e->info.read.signal;
        last.reading[id]=e->rc==2 ? "NO REPLY" : e->rc==1 ? "REJECTED" :
            e->rc==-2 ? "UNSUPPORTED" : e->rc==-1 ? "MOST ERROR" : "INVALID";
        /* An optional standard request can also fail. Keep the original
           profile failure on screen until a real sample resolves it. */
        const StatusFailure *old=&last.failure[id];
        int backup=standard_read(e->info.read.request) && old->request && !standard_read(old->request);
        if (!backup && (id==RPM || id==CLT || id==OIL))
            last.failure[id]=(StatusFailure){last.reading[id],e->info.read.request,
                (e->rc==0 || e->rc==1) ? e->info.read.size : 0,
                e->info.read.service,e->rc==1 ? e->nrc : 0};
    }
    if (clear) reset_id("RETRYING");
}

/* LIVE is derived solely from the display's existing, time-limited snapshot.
   Remember successes as STALE so expiry never looks like a fresh response. */
void status_sample(Signal id) {
    last.reading[id]="STALE";
    last.failure[id]=(StatusFailure){0};
}

void status_hmi(Signal id, unsigned mode) {
    static const char *const types[]={"UNSUPPORTED","LEGACY","PARKED","QUERY","TAGGED"};
    if (id==SPEED) {
        if (last.speed_event!=types[mode]) last.reading[SPEED]=NULL;
        last.speed_event=types[mode];
        if (mode==ROAD_LEGACY || mode==ROAD_PARKED) status_sample(SPEED);
        else if (mode==ROAD_INVALID) last.reading[SPEED]="UNSUPPORTED";
    } else {
        last.range_event=mode ? "RECEIVED" : "UNSUPPORTED";
        last.reading[RANGE]=mode ? "STALE" : "UNSUPPORTED";
    }
}

void status_snapshot(LiveStatus *out, const Snapshot *fresh, unsigned active, unsigned busy) {
    *out=last;
    out->active=active;
    out->busy=busy;
    out->age_ms=completed ? cfw_time_ms()-completed_at : (uint32_t)-1;
    if (!out->connection) out->connection="CHECKING";
    if (!out->network) out->network="--";
    if (!out->match) out->match="WAITING";
    if (!out->protocol) out->protocol="--";
    if (!out->profile) out->profile="--";
    if (!out->speed_event) out->speed_event="--";
    if (!out->range_event) out->range_event="--";
    for (unsigned i=0;i<SIGNALS;++i) {
        if (fresh->item[i].valid) out->reading[i]="LIVE";
        else if (offline && (i==RPM || i==CLT || i==OIL || i==VOLT || i==FUEL))
            out->reading[i]="OFFLINE";
        else if (out->failure[i].reason) out->reading[i]=out->failure[i].reason;
        else if (!out->reading[i]) out->reading[i]="WAITING";
    }
}
