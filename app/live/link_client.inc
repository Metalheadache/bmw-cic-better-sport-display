/* Worker-only. A session requests native data only after two separate
 * unknown-network 81 failures. An open route, a negative ECU reply, or
 * an explicit network-off status never initiates a native trial. */
static struct {
    LinkRequest request;
    unsigned generation, failures, active, acknowledged, confirmed;
    uint32_t first, cooldown, last_packet, last_engine;
    int cooling;
} link_state;

/* A second immediate hide/show must not bypass the first retirement wait.
 * Allow an outstanding channel receive to finish. If removal failed,
 * first wait out the heartbeat lease as well. Only the worker uses this. */
static uint32_t retired_at, retire_wait;
static void link_retire(Job *j) {
    int failed=cfw_file_remove(CFW_DATA,LINK_REQUEST);
    retired_at=cfw_time_ms();
    retire_wait=LINK_LEASE+600+(failed ? LINK_LEASE : 0);
    j->delay=retire_wait;
}

static void link_release(Job *j, uint32_t now) {
    link_retire(j);
    link_state.active=link_state.failures=0;
    link_state.cooling=1;
    link_state.cooldown=now+30000u;
    j->link_mode=LINK_STOP;
    /* No old profile, supplemental permissions or history can authorize
       a read after a route change. */
    memset(&session,0,sizeof session);
    cfw_log("Sport Display: native route released, retrying MOIP");
}

static int link_renew(const Job *j, uint32_t now) {
    LinkRequest *r=&link_state.request;
    unsigned road=j->road_mode==ROAD_QUERY ? 1u : j->road_mode==ROAD_INVALID ? 0u : 2u;
    if (r->sequence && now-r->stamp<LINK_HEARTBEAT && r->peak_epoch==j->peak_epoch &&
        r->turbo==(unsigned)j->turbo && r->road==road) return 1;
    r->stamp=now;
    r->peak_epoch=j->peak_epoch;
    r->turbo=j->turbo;
    r->road=road;
    r->sequence++;
    r->checksum=LINK_SUM(r,LinkRequest);
    /* Appends don't fsync every heartbeat. Bound the journal and replace
       atomically on rollover. Never perform file IO in an HMI callback. */
    if (r->sequence%LINK_LIMIT==1)
        return !cfw_file_write(CFW_DATA,LINK_REQUEST,r,sizeof *r);
    return !cfw_file_append(CFW_DATA,LINK_REQUEST,r,sizeof *r);
}

static int link_accept(const LinkFrame *f, const LinkRequest *r, uint32_t now) {
    if (f->magic!=LINK_VERSION || f->token!=r->token || f->born!=r->born ||
        !f->sequence || r->sequence-f->sequence>3 || now-f->stamp>LINK_FRESH ||
        f->checksum!=LINK_SUM(f,LinkFrame)) return 0;
    if (f->state!=LINK_READ) return f->state==LINK_STOP || f->state==LINK_TRY;
    if (!f->tester || f->tester>254 || (f->engine!=0x12 && f->engine!=0x13) ||
        f->profile>sizeof engines/sizeof *engines || f->protocol>2 ||
        f->match>=LINK_LABELS || f->target>255 || f->revision>0xffffff || f->variant>65535)
        return 0;
    for(unsigned i=0;i<SIGNALS;i++) if(f->status[i]>=LINK_LABELS) return 0;
    return 1;
}

static void link_step(Job *j, uint32_t now) {
    LinkFrame *f=&j->frame;
    j->delay=link_state.confirmed ? 16u : 75u;
    j->link_mode=LINK_TRY;
    if (!link_renew(j,now)) { link_release(j,now); return; }
    long n=cfw_file_read(CFW_DATA,LINK_RESPONSE,0,f,sizeof *f);
    now=cfw_time_ms();
    if (n==sizeof *f && link_accept(f,&link_state.request,now)) {
        link_state.acknowledged=1;
        link_state.last_packet=now;
        if (f->state==LINK_STOP) { link_release(j,now); return; }
        if (f->state==LINK_READ) {
            for(unsigned i=0;i<SIGNALS;i++){
                if (!(f->valid&(1u<<i)) || (i!=RPM && i!=OIL && i!=CLT && i!=VOLT &&
                    i!=FUEL && i!=SPEED && i!=BOOST && i!=IAT && i!=PEAK_BOOST)) continue;
                if (i!=PEAK_BOOST && now-f->stamp_ms[i]>10000u) continue;
                double value;
                memcpy(&value,f->value[i],sizeof value);
                publish(&j->result,(Signal)i,value,f->stamp_ms[i]);
            }
            Snapshot *s=&j->result;
            if ((s->item[RPM].valid && now-s->item[RPM].timestamp<=500u) ||
                (s->item[CLT].valid && now-s->item[CLT].timestamp<=3000u) ||
                (s->item[OIL].valid && now-s->item[OIL].timestamp<=3000u)) {
                link_state.last_engine=now;
                if (!link_state.confirmed) cfw_log("Sport Display: engine data via MTP03 tester=%02X",f->tester);
                link_state.confirmed=1;
            }
            if (link_state.confirmed) j->link_mode=LINK_READ;
        }
    }
    if ((!link_state.acknowledged && now-link_state.first>3200u) ||
        (!link_state.confirmed && now-link_state.first>34000u) ||
        (link_state.confirmed && (now-link_state.last_packet>3600u ||
                                  now-link_state.last_engine>6500u))) link_release(j,now);
}

static void collect(void *arg) {
    Job *j=arg;
    if(cfw_job_cancelled()) return;
    uint32_t now=cfw_time_ms();
    if (link_state.generation!=j->generation) {
        int stale=link_state.active;
        memset(&link_state,0,sizeof link_state);
        link_state.generation=j->generation;
        LinkRequest r;
        /* The first record says nothing about the age of the last append.
           Retire even a partial journal and let any in-flight IPC finish. */
        if(stale || cfw_file_read(CFW_DATA,LINK_REQUEST,0,&r,sizeof r)>=0){
            link_retire(j);
            return;
        }
    }
    uint32_t elapsed=now-retired_at;
    if (elapsed<retire_wait) { j->delay=retire_wait-elapsed; return; }
    retire_wait=0;
    if (link_state.active) { link_step(j,now); return; }
    stock_collect(arg);
    now=cfw_time_ms();
    if (j->event.type!=OBS_ROUTE) return;
    if (j->event.rc!=-1 || j->event.nrc!=CFW_CAR_OPEN+1 || j->event.info.route.network!=1) {
        link_state.failures=0;
        return;
    }
    if (link_state.cooling && !reached(now,link_state.cooldown)) return;
    link_state.cooling=0;
    if (!link_state.failures++) {
        session.check_route=1;
        j->delay=3300; /* CFW reuses a refused connection for 3000 ms. */
        return;
    }
    if (cfw_job_cancelled()) return;
    link_state.active=1;
    link_state.acknowledged=link_state.confirmed=0;
    link_state.first=now;
    link_state.request=(LinkRequest){.magic=LINK_VERSION,.born=now,
        .token=cfw_unix_time()^(j->generation*2654435761u)^now};
    cfw_log("Sport Display: repeated MOIP open failure 81, requesting Sport Link");
    link_step(j,now);
}

/* App-thread presentation. Preserve the original timestamps and let the
 * usual provider expiry limits apply. HMI speed/range always have priority. */
static LinkFrame shown;
static unsigned displayed;

static void link_complete(const Job *j,uint32_t now) {
    const LinkFrame *f=&j->frame;
    if (j->link_mode==LINK_STOP || !displayed) {
        for (unsigned i=0;i<SIGNALS;i++) if (i!=RANGE && i!=SPEED) samples.item[i]=(Sample){0};
        if (road_mode==ROAD_INVALID || road_mode==ROAD_QUERY) samples.item[SPEED]=(Sample){0};
        ambient=(Sample){0};
    }
    if (j->link_mode==LINK_STOP) {
        displayed=0;
        status_reset_route();
        return;
    }
    if (j->link_mode!=LINK_READ) {
        if (!displayed) displayed=LINK_TRY;
        return;
    }
    if (now-f->stamp>LINK_FRESH) return;
    displayed=LINK_READ;
    shown=*f;
    for (unsigned i=0;i<SIGNALS;i++) {
        if (i==RANGE) continue;
        if (i==SPEED && (road_epoch!=j->road_epoch ||
            (road_mode!=ROAD_INVALID && road_mode!=ROAD_QUERY))) continue;
        if ((i==BOOST || i==IAT) && (!turbo || !f->turbo || turbo_epoch!=j->turbo_epoch)) continue;
        if ((i==PEAK_BOOST || i==BOOST) && f->peak_epoch!=peak_epoch) continue;
        samples.item[i]=j->result.item[i];
    }
    boost_reference=samples.item[BOOST].timestamp;
}

static void link_status(LiveStatus *out,const Snapshot *fresh) {
    if (displayed==LINK_TRY) out->transport="MTP03 TRY";
    if (displayed!=LINK_READ) return;
    const LinkFrame *f=&shown;
    int expired=cfw_time_ms()-f->stamp>LINK_FRESH;
    out->transport="MTP03";
    out->connection=expired ? "LOST" : "OPEN";
    out->network=expired ? "UNKNOWN" : "ON";
    out->tester=f->tester;
    out->responder=f->engine;
    out->match=link_names[f->match];
    out->profile=f->profile ? engines[f->profile-1].name : "--";
    out->protocol=f->protocol==1 ? "KWP" : f->protocol==2 ? "UDS" : "--";
    out->target=f->target;
    out->revision=f->revision;
    out->variant=f->variant;
    out->identified=f->target!=0;
    out->confirmed=(StatusIdentity){0};
    if (expired) {
        if (out->identified && f->profile)
            out->confirmed=(StatusIdentity){out->match,out->protocol,out->profile,
                out->target,out->revision,out->variant};
        out->identified=out->target=out->revision=out->variant=0;
        out->match="RETRYING";
        out->profile=out->protocol="--";
    }
    out->nrc=out->reason=0;
    memset(out->failure,0,sizeof out->failure);
    out->age_ms=cfw_time_ms()-f->stamp;
    for(unsigned i=0;i<SIGNALS;i++) {
        if(i==RANGE || (i==SPEED && road_mode!=ROAD_QUERY && road_mode!=ROAD_INVALID)) continue;
        const char *s=link_names[f->status[i]];
        out->reading[i]=fresh->item[i].valid ? "LIVE" : expired ? "OFFLINE" :
                        !strcmp(s,"LIVE") ? "STALE" : s;
    }
}
