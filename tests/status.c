/* Synthetic CFW replies. Status must work without logging, extra requests
   or sharing the worker's ECU profile and raw response storage. */
#include "bus.h"
#include "live/provider.h"
#include "live/diagnostics.h"
#include <stdarg.h>
#include <stdio.h>
static unsigned setup_logs, read_logs, unknown_logs;
void cfw_log(const char *fmt,...) {
    char line[512];
    va_list args;
    va_start(args,fmt);
    int n=vsnprintf(line,sizeof line,fmt,args);
    va_end(args);
    assert(n>0 && n<(int)sizeof line);
    assert(!strstr(line,"FAKE-SERIAL") && !strstr(line,"secret") && !strstr(line,"private"));
    if (strstr(line,"negative-stage=setup service=2C")) ++setup_logs;
    if (strstr(line,"negative-stage=read service=21")) ++read_logs;
    if (strstr(line,"negative-stage=unknown service=00")) ++unknown_logs;
}

static LiveStatus page;
#define IS(field,value) assert(!strcmp(page.field,value))
static void tick(unsigned ms) {
    for (unsigned t=0; t<ms; t+=20) {
        unsigned before=calls+route_calls+discovery_calls;
        live_poll();
        live_status(&page);
        assert(page.busy==!!job);
        finish();
        assert(calls+route_calls+discovery_calls-before<=1);
        now+=20;
    }
    live_status(&page);
    assert(page.active && !page.busy);
    for (unsigned i=0;i<SIGNALS;++i) assert(page.reading[i]);
}

static void hmi(void) {
    const uint8_t speed[]={0,0,0,231,0,0,0,0}, range[]={0,0,0,236,0,0,3,9};
    live_data(231,speed,sizeof speed);
    live_data(236,range,sizeof range);
    live_status(&page);
    IS(speed_event,"PARKED"); IS(range_event,"RECEIVED");
    IS(reading[SPEED],"LIVE"); IS(reading[RANGE],"LIVE");
}

static unsigned variant, revision, unavailable;
static int answer(unsigned target,const CfwCarStep *s,unsigned n,CfwCarReply *r) {
    if (unavailable) {
        r->nrc=unavailable;
        return -1;
    }
    if (target!=0x12) return 2;
    if (s->bytes[0]==0x1a) {
        *r=(CfwCarReply){.size=31,.bytes={0x5a,0x80,[11]=revision,
            [12]=variant>>8,[13]=variant,[18]=8}};
        memcpy(r->bytes+19,"FAKE-SERIAL",11);
        return 0;
    }
    if (n==1 && !memcmp(s->bytes,"\x22\x40\x00",3)) {
        *r=(CfwCarReply){.size=43,.bytes={0x62,0x40,0,[13]=10,[14]=196,[22]=143}};
        return 0;
    }
    r->nrc=0x31;
    return 1;
}

static int failed_scan(unsigned target,CfwCarIdent *out) {
    (void)target; (void)out;
    return -1;
}

static void next_sweep(void) {
    unsigned probes=route_calls;
    for (unsigned i=0;i<1200 && route_calls==probes;++i) tick(20);
    assert(route_calls==probes+1);
    IS(match,"SEARCHING"); IS(profile,"--");
    assert(!page.identified && !page.target && !page.variant && !page.nrc);
    tick(1200);
}

static CfwCarReply negative;
static int measure(unsigned target,const CfwCarStep *s,unsigned n,CfwCarReply *r) {
    if (target==0x12 && n==3) {
        *r=negative;
        return 1;
    }
    return answer(target,s,n,r);
}

static void stages(void) {
    static const uint8_t clear[]={0x2c,0xf0,4}, define[]={0x2c,0xf0,2,1,2,0x58,0,1},
                         read[]={0x21,0xf0}, uds[]={0x22,0xf3,3};
    CfwCarStep steps[]={{clear,sizeof clear},{define,sizeof define},{read,sizeof read}};
    LogState state={0};
    fixture=measure;
    setup_logs=read_logs=unknown_logs=0;
    /* A negative reply must match the submitted services and NRC. A
       cached frame, a pending reply or a truncated frame proves no stage. */
    static const unsigned cases[][6]={
        /* service, size, echoed NRC, actual NRC, cached, expected stage */
        {0x2c,3,0x31,0x31,0,0x2c}, {0x21,3,0x31,0x31,0,0x21},
        {0x22,3,0x31,0x31,0,0}, {0x2c,2,0x31,0x31,0,0},
        {0x2c,3,0x11,0x31,0,0}, {0x2c,3,0x31,0x31,1,0},
        {0x2c,3,0x78,0x78,0,0}, {0x22,3,0x31,0x31,0,0x22}
    };
    for (unsigned i=0;i<sizeof cases/sizeof *cases;++i) {
        const unsigned *c=cases[i];
        if (c[5]==0x22) steps[2]=(CfwCarStep){uds,sizeof uds};
        negative=(CfwCarReply){.size=c[1],.bytes={0x7f,c[0],c[2]},.nrc=c[3],.cached=c[4]};
        CfwCarReply reply={0};
        ReadReport report;
        pending=1;
        assert(sport_query(0x12,steps,3,300,&reply,&report));
        pending=0;
        assert(report.service==c[5] && report.rc==1 && report.nrc==c[3]);
        sport_log_read(&state,"rpm","profile",&report,0);
    }
    /* Setup and read with an identical NRC must not suppress one another. */
    assert(setup_logs==1 && read_logs==1 && unknown_logs==2);
    fixture=NULL;
}

static void retries(void) {
    variant=0x4a5a; revision=0; fixture=measure;
    negative=(CfwCarReply){.size=3,.bytes={0x7f,0x2c,0x31},.nrc=0x31};
    live_visible(1);
    for (unsigned t=0;t<600;++t) {
        tick(20);
        if (!strcmp(page.match,"RETRYING")) break;
    }
    IS(match,"RETRYING"); IS(profile,"--"); IS(reading[RPM],"REJECTED");
    assert(!page.identified && page.confirmed.target==0x12);
    IS(confirmed.profile,"MSS60"); IS(confirmed.match,"EXACT"); IS(confirmed.protocol,"KWP");
    assert(page.confirmed.variant==0x4a5a && !page.confirmed.revision);
    assert(page.failure[RPM].service==0x2c && page.failure[RPM].nrc==0x31);
    assert(page.failure[RPM].request==0x21f0 && page.failure[RPM].size==3);
    /* The next sweep has its own ID status, independent of the failure. */
    fault=1;
    next_sweep();
    IS(match,"NO REPLY"); IS(confirmed.profile,"MSS60");
    IS(reading[RPM],"REJECTED"); assert(page.failure[RPM].service==0x2c);
    /* A different valid ID, even if unmatched, invalidates the history. */
    fault=0; variant=0xaf33; next_sweep();
    IS(match,"UNMATCHED"); assert(!page.confirmed.target);
    /* An unmatched primary may already have tried standard RPM. */
    assert(!page.failure[RPM].reason || page.failure[RPM].request==0x22f40c);
    variant=0x4a5a; negative.bytes[1]=0x21;
    for (unsigned t=0;t<1200 && page.failure[RPM].request!=0x21f0;++t) tick(20);
    assert(page.failure[RPM].service==0x21);
    fixture=NULL; car=0; tick(6000);
    IS(reading[RPM],"LIVE"); IS(profile,"MSS60");
    assert(!page.failure[RPM].reason && !page.failure[OIL].reason);
    live_visible(0); live_status(&page);
    assert(!page.confirmed.target && !page.failure[RPM].reason && !page.failure[OIL].reason);
}

static void backup_errors(void) {
    static const Signal signals[]={RPM,CLT,OIL};
    static const unsigned standard[]={0x22f40c,0x22f405,0x22f45c};
    Observation id={.type=OBS_ID,.info.id={"exact","MSS60",0x12,1,0,0x4a5a,1,0}};
    Snapshot empty={0};
    status_reset();
    status_complete(&id,now,0);
    for (unsigned i=0;i<3;++i) {
        Signal signal=signals[i];
        Observation profile={.type=OBS_READ,.rc=1,.nrc=0x31,.info.read={signal,0,0x21f0,3,0x2c}};
        Observation backup={.type=OBS_READ,.rc=2,.info.read={signal,0,standard[i],0,0}};
        status_complete(&profile,now,0);
        status_complete(&backup,now,0);
        status_snapshot(&page,&empty,1,0);
        IS(reading[signal],"REJECTED");
        assert(page.failure[signal].request==0x21f0 && page.failure[signal].service==0x2c);
        status_sample(signal);
        status_snapshot(&page,&empty,1,0);
        IS(reading[signal],"STALE"); assert(!page.failure[signal].reason);
        status_complete(&backup,now,0);
        status_snapshot(&page,&empty,1,0);
        IS(reading[signal],"NO REPLY"); assert(page.failure[signal].request==standard[i]);
    }
    /* Unmatched standard trials have a service, but never become a
       confirmed identity or follow the next vehicle discovery. */
    status_reset();
    Observation trial={.type=OBS_READ,.rc=1,.nrc=0x11,.info.read={RPM,0,0x22f40c,3,0x22}};
    status_complete(&trial,now,0);
    status_snapshot(&page,&empty,1,0);
    assert(!page.confirmed.target && page.failure[RPM].service==0x22);
    status_complete(&(Observation){.type=OBS_ROUTE},now,0);
    status_snapshot(&page,&empty,1,0);
    assert(!page.confirmed.target && !page.failure[RPM].reason);
    status_reset();
}

int main(void) {
    now=0xffffff00u;
    live_visible(1);
    live_status(&page);
    IS(connection,"CHECKING"); IS(match,"WAITING"); IS(reading[RPM],"WAITING");
    assert(page.age_ms==UINT32_MAX);
    /* Simulate a hidden/reopened app between work and completion. */
    live_poll(); assert(job); pending=1; job(arg); pending=0;
    live_status(&page); IS(connection,"CHECKING"); assert(page.busy);
    live_visible(0); live_visible(1); deliver_one();
    tick(0); IS(connection,"CHECKING"); assert(!page.tester);

    route_note="private; FA open=-1 net=-1";
    route_error=CFW_CAR_OPEN+1;
    fixture=answer; unavailable=route_error;
    tick(100); hmi();
    IS(connection,"OPEN FAILED"); IS(network,"UNKNOWN"); IS(match,"WAITING");
    assert(page.reason==0x81 && page.age_ms==100);
    IS(reading[RPM],"OFFLINE"); IS(reading[OIL],"OFFLINE");
    IS(reading[CLT],"OFFLINE"); IS(reading[VOLT],"OFFLINE"); IS(reading[FUEL],"OFFLINE");
    unsigned before=calls+route_calls+discovery_calls;
    for (int i=0; i<1000; ++i) live_status(&page);
    assert(!job && calls+route_calls+discovery_calls==before);
    now+=1501; tick(0);
    IS(reading[SPEED],"STALE"); IS(reading[RANGE],"LIVE");
    now+=8500; tick(0); IS(reading[RANGE],"STALE");
    route_note="no hint";
    tick(60000);
    IS(connection,"OPEN FAILED"); IS(network,"UNKNOWN");
    assert(page.reason==0x81 && !page.tester && !page.responder);

    /* The same app session recovers and the useful KWP response survives
       a later UDS rejection and a secondary-address timeout. */
    variant=0xaf33; revision=2;
    route_error=unavailable=0;
    route_note="secret; FA reply=40; F2 reply=12";
    next_sweep();
    IS(connection,"OPEN"); IS(network,"--"); IS(match,"UNMATCHED");
    IS(protocol,"KWP"); IS(profile,"--");
    assert(!page.reason && page.tester==0xf2 && page.responder==0x12);
    assert(page.identified && page.target==0x12 && page.revision==2 && page.variant==variant);
    route_note="route reused, no new probe";
    variant=0xbb33; next_sweep(); assert(page.variant==variant);
    assert(page.tester==0xf2 && page.responder==0x12);
    unavailable=CFW_CAR_MOST; next_sweep();
    IS(connection,"OPEN"); IS(match,"MOST ERROR"); IS(reading[RPM],"MOST ERROR");
    assert(!page.reason && !page.identified && !page.nrc);
    unavailable=0; fault=1; group_fixture=failed_scan;
    unsigned scans=discovery_calls;
    next_sweep();
    group_fixture=NULL;
    assert(discovery_calls>scans);
    IS(connection,"OPEN"); assert(!page.reason);
    IS(match,"NO REPLY"); IS(reading[RPM],"NO REPLY");
    assert(!page.identified && !page.variant && !page.revision && !page.nrc);
    fault=4; next_sweep(); IS(match,"REJECTED"); assert(page.nrc==0x31);
    fault=0; variant=0x3233; next_sweep();
    IS(match,"COMPATIBLE"); IS(profile,"MEVD174K"); IS(reading[RPM],"LIVE");
    IS(reading[CLT],"LIVE"); assert(page.identified && !page.nrc);
    now+=3500; tick(0);
    IS(reading[RPM],"STALE"); IS(reading[CLT],"STALE");
    assert(page.age_ms>=3500);
    unavailable=CFW_CAR_LOST; tick(200);
    IS(connection,"LOST"); IS(reading[RPM],"OFFLINE");
    assert(!page.tester && !page.responder && page.reason==0x11);
    unavailable=0; tick(4000);
    IS(connection,"OPEN"); IS(reading[RPM],"LIVE"); assert(!page.reason);

    /* An actual KWP revision of zero must survive the snapshot. */
    fixture=NULL; car=0; live_visible(1); tick(1000);
    IS(match,"EXACT"); IS(profile,"MSS60"); IS(protocol,"KWP");
    assert(page.identified && !page.revision && page.variant==0x4a5a);
    IS(reading[VOLT],"LIVE"); IS(reading[FUEL],"LIVE");
    IS(reading[RPM],"LIVE"); IS(reading[OIL],"LIVE"); IS(reading[CLT],"LIVE");
    car=2; live_visible(1); tick(1000);
    IS(match,"EXACT"); IS(protocol,"UDS"); IS(profile,"MEVD172");
    assert(page.identified && !page.variant && page.revision==0x0f13f0);
    car=3; live_visible(1); tick(1000);
    IS(match,"NO REPLY"); IS(reading[VOLT],"LIVE"); IS(reading[FUEL],"LIVE");
    IS(reading[RPM],"NO REPLY");
    const uint8_t bad[]={0xff,0xff};
    live_data(231,bad,2); live_data(236,bad,2); tick(0);
    IS(speed_event,"UNSUPPORTED"); IS(range_event,"UNSUPPORTED");
    IS(reading[SPEED],"UNSUPPORTED"); IS(reading[RANGE],"UNSUPPORTED");
    hmi(); live_visible(0); live_status(&page);
    IS(speed_event,"--"); IS(range_event,"--"); IS(profile,"--"); IS(protocol,"--");
    assert(!page.active && !page.busy && !page.identified && page.age_ms==UINT32_MAX);
    stages();
    retries();
    backup_errors();
    puts("Diagnostic snapshots: redaction, route errors, retry history, negative services, recovery and expiry passed");
}
