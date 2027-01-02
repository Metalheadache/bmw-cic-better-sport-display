/* Drive the production app through its public API. The companion is a fake
 * file peer. No native channel, network or real vehicle is used. */
#include "../bus.h"
#include "live/provider.h"
#include "live/link.h"
#include <math.h>
#include <stdio.h>
#include "live/n57/diag.h"
#include "live/engine.h"
#ifndef SPORT_LINK_CLIENT
#error Enable the client for this fixture.
#endif

enum Fault {
    GOOD, MISSING, SHORT, CHECKSUM, VERSION, OLD_SESSION, WRONG_TOKEN, NO_SEQUENCE,
    FUTURE_SEQUENCE, OLD_SEQUENCE, EXPIRED, FUTURE, BAD_STATE, TESTER, ENGINE,
    PROFILE, PROTOCOL, MATCH, TARGET, REVISION, VARIANT, READING, INVALID_END
};
static const char unknown[]="; FA open=-1 net=-1";
static struct {
    LinkRequest journal[LINK_LIMIT];
    unsigned count, writes, appends, removals, reads, state, truncated;
    enum Fault fault;
    unsigned fail_write, fail_append, fail_remove, no_engine, late_peak, age;
    double rpm;
} peer;
static LiveStatus page;
static Snapshot data;
#define IS(field,value) assert(!strcmp(page.field,value))

void cfw_log(const char *fmt,...){(void)fmt;}
uint32_t cfw_unix_time(void){assert(pending);return 1700000000u+now/1000;}
static LinkRequest latest(void){
    assert(peer.count);
    return peer.journal[peer.count-1];
}
static int store(int where,const char *key,const void *src,uint32_t n,int append){
    assert(pending && where==CFW_DATA && !strcmp(key,LINK_REQUEST));
    assert(n==sizeof(LinkRequest));
    LinkRequest r;
    memcpy(&r,src,n);
    assert(r.magic==LINK_VERSION && r.checksum==LINK_SUM(&r,LinkRequest));
    assert(r.road<=2 && r.turbo<=1 && r.stamp==now && r.sequence);
    if(r.sequence==1){
        assert(!peer.count && !append && r.born==now);
    }else{
        LinkRequest prev=latest();
        assert(r.sequence==prev.sequence+1 && r.born==prev.born && r.token==prev.token);
        assert(r.stamp-prev.stamp>=LINK_HEARTBEAT || r.turbo!=prev.turbo ||
               r.peak_epoch!=prev.peak_epoch || r.road!=prev.road);
    }
    if(append){
        ++peer.appends;
        if(peer.fail_append)return -1;
    }else{
        ++peer.writes;
        if(peer.fail_write)return -1;
        peer.count=0;
    }
    assert(peer.count<LINK_LIMIT);
    peer.journal[peer.count++]=r;
    return 0;
}
int cfw_file_write(int w,const char *k,const void *s,uint32_t n){return store(w,k,s,n,0);}
int cfw_file_append(int w,const char *k,const void *s,uint32_t n){return store(w,k,s,n,1);}
int cfw_file_remove(int w,const char *key){
    assert(pending && w==CFW_DATA && !strcmp(key,LINK_REQUEST));
    ++peer.removals;
    if(peer.fail_remove)return -1;
    peer.count=0;
    return 0;
}
static void value(LinkFrame *f,Signal id,double v,uint32_t age){
    f->valid|=1u<<id;
    f->stamp_ms[id]=now-age;
    f->status[id]=link_code("LIVE");
    memcpy(f->value[id],&v,sizeof v);
}
static LinkFrame reply(void){
    LinkRequest r=latest();
    LinkFrame f={.magic=r.magic,.born=r.born,.token=r.token,.sequence=r.sequence,
                 .stamp=now,.state=peer.state,.peak_epoch=r.peak_epoch,.turbo=r.turbo};
    if(peer.state==LINK_READ){
        f.tester=0xf7; f.engine=f.target=0x12;
        f.protocol=1; f.revision=1; f.variant=0x3233; f.match=link_code("EXACT");
        for(unsigned i=0;i<sizeof engines/sizeof *engines;i++)
            if(!strcmp(engines[i].name,"MEVD174K")){f.profile=i+1;break;}
        assert(f.profile);
        if(!peer.no_engine){
            value(&f,RPM,peer.rpm,peer.age);
            value(&f,OIL,92,peer.age);
            value(&f,CLT,80,peer.age);
        }
        value(&f,VOLT,14.2,0);
        value(&f,FUEL,38.5,0);
        /* The helper cannot override a fresh cluster event or supply a gear. */
        value(&f,SPEED,85,0);
        value(&f,RANGE,120,0);
        value(&f,GEAR,3,0);
        if(r.turbo){
            value(&f,BOOST,0.85,0);
            value(&f,IAT,32,0);
            value(&f,PEAK_BOOST,1.25,12500);
            if(peer.late_peak)--f.peak_epoch;
        }
    }
    switch(peer.fault){
    case VERSION: ++f.magic; break;
    case OLD_SESSION: --f.born; break;
    case WRONG_TOKEN: ++f.token; break;
    case NO_SEQUENCE: f.sequence=0; break;
    case FUTURE_SEQUENCE: ++f.sequence; break;
    case OLD_SEQUENCE: f.sequence-=4; break;
    case EXPIRED: f.stamp-=LINK_FRESH+1; break;
    case FUTURE: ++f.stamp; break;
    case BAD_STATE: f.state=99; break;
    case TESTER: f.tester=0xff; break;
    case ENGINE: f.engine=0x60; break;
    case PROFILE: f.profile=65535; break;
    case PROTOCOL: f.protocol=3; break;
    case MATCH: f.match=LINK_LABELS; break;
    case TARGET: f.target=256; break;
    case REVISION: f.revision=0x1000000; break;
    case VARIANT: f.variant=65536; break;
    case READING: f.status[RPM]=LINK_LABELS; break;
    default: break;
    }
    f.checksum=LINK_SUM(&f,LinkFrame);
    if(peer.fault==CHECKSUM)f.value[RPM][0]^=1;
    return f;
}
long cfw_file_read(int w,const char *key,uint32_t pos,void *dst,uint32_t n){
    assert(pending && w==CFW_DATA && dst);
    if(!strcmp(key,LINK_REQUEST)){
        if(!peer.count)return -1;
        unsigned size=peer.count*sizeof(LinkRequest)-peer.truncated;
        assert(pos<=size);
        if(n>size-pos)n=size-pos;
        memcpy(dst,(const char *)peer.journal+pos,n);
        return n;
    }
    assert(!strcmp(key,LINK_RESPONSE) && !pos && n==sizeof(LinkFrame));
    ++peer.reads;
    if(peer.fault==MISSING)return -1;
    LinkFrame f=reply();
    if(peer.fault==SHORT)--n;
    memcpy(dst,&f,n);
    return n;
}

/* The UI can read snapshots while a worker owns its copy. No file operations
 * or CFW queries may escape the queued worker. */
static void inspect(void){
    live_status(&page);
    live_snapshot(&data);
    assert(page.busy==!!job);
}
static void poll(void){live_poll();finish();inspect();}
static void run(unsigned ms){
    while(ms){
        unsigned delta=ms>20?20:ms;
        now+=delta;ms-=delta;
        poll();
    }
}
static void hmi(void){
    const uint8_t speed[]={0,0,0,231,0,0,0,0}, range[]={0,0,0,236,0,0,3,9};
    live_data(231,speed,sizeof speed);
    live_data(236,range,sizeof range);
}
static int refused(unsigned target,const CfwCarStep *q,unsigned n,CfwCarReply *r){
    (void)target;(void)q;(void)n;
    r->nrc=route_error?route_error:0x31;
    return route_error?-1:1;
}
static void start(void){
    assert(!job);
    live_visible(0);
    live_turbo(0);
    memset(&peer,0,sizeof peer);
    peer.state=LINK_READ;peer.rpm=853;
    route_error=CFW_CAR_OPEN+1;route_note=unknown;
    route_calls=calls=discovery_calls=0;
    fixture=refused;
    live_visible(1);
    poll();
    /* A preceding active generation must retire its lease before re-entry. */
    for(unsigned i=0;!route_calls && i<LINK_LEASE+600;++i)run(1);
    assert(route_calls==1 && !peer.writes);
    IS(transport,"MOIP");IS(connection,"OPEN FAILED");IS(network,"UNKNOWN");
}
static void trial(void){
    run(3299);
    assert(route_calls==1 && !peer.writes);
    hmi();run(1);
    assert(route_calls==2 && !calls && !discovery_calls && peer.writes==1);
}
static void restart(void){
    /* A long-running previous app can leave a journal whose FIRST demand
       has expired, while its latest renewal is still actively served. */
    now=90000;
    for(unsigned fault=0;fault<4;++fault){
        /* Full and current, bad checksum, interrupted write and empty file. */
        peer.count=fault<2?LINK_LIMIT:1;
        peer.truncated=fault==2?1:fault==3?sizeof(LinkRequest):0;
        unsigned born=now-900*(LINK_LIMIT-1);
        for(unsigned i=0;i<LINK_LIMIT;++i){
            LinkRequest *r=&peer.journal[i];
            *r=(LinkRequest){.magic=LINK_VERSION,.born=born,.stamp=born+900*i,
                             .token=7,.sequence=i+1};
            r->checksum=LINK_SUM(r,LinkRequest)^(fault==1);
        }
        route_calls=0;
        live_visible(1);poll();
        assert(!peer.count && !route_calls && !calls);
        run(LINK_LEASE-1);assert(!route_calls && !calls);
        run(601);assert(route_calls==1 && !calls);
        live_visible(0);
    }
    puts("PASS delayed handover after an interrupted or malformed prior journal");
}
static void eligibility(void){
    const struct {int error;const char *note;} cases[]={
        {0,"; F2 reply=12"},{CFW_CAR_MOST,unknown},{CFW_CAR_LOST,unknown},
        {0x82,unknown},{0x83,unknown},{0x81,"; FA open=-1 net=0"},
        {0x81,"; FA open=-1 net=1"},{0x81,"; FA open=-1 net=-10"},
        {0x81,"; FA open=-1"},{0x81,"; FA open=-1 net=-1; F2 open=-1 net=0"}
    };
    for(unsigned i=0;i<sizeof cases/sizeof *cases;i++){
        start();
        route_error=cases[i].error;route_note=cases[i].note;
        run(30000);
        assert(route_calls>=2 && !peer.writes && !peer.reads);
        IS(transport,"MOIP");
    }
    start();route_error=0;route_note="; FA reply=12";fixture=NULL;
    run(10000);
    assert(calls && !peer.writes && data.item[RPM].valid);
    IS(transport,"MOIP");
    /* A single 81 from the previous open must never count in the next one. */
    start();live_visible(0);live_visible(1);poll();
    assert(route_calls==2 && !peer.writes);
    run(3299);assert(!peer.writes);
    run(1);assert(peer.writes==1);IS(transport,"MTP03");
    puts("PASS eligibility, independent probes and spontaneous CFW recovery");
}
static void reject_frames(void){
    start();peer.state=LINK_TRY;trial();
    IS(transport,"MTP03 TRY");
    run(2900);assert(latest().sequence>4);
    peer.state=LINK_READ;
    for(enum Fault a=MISSING;a<INVALID_END;++a){
        unsigned reads=peer.reads;
        peer.fault=a;run(100);
        assert(peer.reads>reads && !data.item[RPM].valid && !data.item[VOLT].valid);
        IS(transport,"MTP03 TRY");
    }
    peer.fault=GOOD;peer.no_engine=1;run(100);
    IS(transport,"MTP03 TRY");assert(!data.item[VOLT].valid);
    peer.no_engine=0;peer.age=3001;run(100);
    IS(transport,"MTP03 TRY");assert(!data.item[OIL].valid);
    peer.age=0;peer.rpm=NAN;run(100);
    IS(transport,"MTP03");assert(!data.item[RPM].valid && data.item[CLT].valid);
    peer.rpm=854;run(100);assert(data.item[RPM].value==854);
    puts("PASS malformed, torn, stale, cross-session and auxiliary-only replies");
}
static void readings(void){
    start();live_turbo(1);trial();
    IS(transport,"MTP03");IS(connection,"OPEN");
    IS(profile,"MEVD174K");
    assert(page.tester==0xf7 && page.responder==0x12 && page.identified);
    assert(data.item[RPM].value==853 && data.item[OIL].value==92 && data.item[CLT].value==80);
    assert(data.item[VOLT].value==14.2 && data.item[FUEL].value==38.5);
    assert(!data.item[GEAR].valid && data.item[RANGE].value==777);
    assert(data.item[SPEED].valid && data.item[SPEED].value==0 && latest().road==2);
    assert(data.item[BOOST].value==0.85 && data.item[PEAK_BOOST].value==1.25);
    live_reset_peak();peer.late_peak=1;run(100);assert(!data.item[PEAK_BOOST].valid);
    peer.late_peak=0;run(100);assert(data.item[PEAK_BOOST].valid);
    live_turbo(0);run(100);assert(!data.item[BOOST].valid && !data.item[IAT].valid);
    peer.age=501;run(100);assert(!data.item[RPM].valid && data.item[OIL].valid);
    peer.age=3001;run(100);assert(!data.item[OIL].valid && !data.item[CLT].valid);
    peer.age=0;run(100);assert(data.item[RPM].valid);
    /* Frame freshness is separate from the TTL of each reading. */
    hmi();now+=LINK_FRESH;inspect();assert(data.item[OIL].valid);
    ++now;inspect();
    IS(connection,"LOST");IS(reading[OIL],"OFFLINE");
    IS(match,"RETRYING");IS(confirmed.profile,"MEVD174K");
    assert(!page.identified && page.confirmed.target==0x12 && page.confirmed.variant==0x3233);
    assert(!data.item[RPM].valid && !data.item[OIL].valid && !data.item[VOLT].valid);
    assert(data.item[RANGE].value==777 && data.item[SPEED].valid);
    poll();assert(data.item[RPM].valid && page.identified && !page.confirmed.target);
    run(46000);
    assert(peer.writes>=2 && peer.appends>=LINK_LIMIT-1 && route_calls==2 && !calls);
    IS(transport,"MTP03");
    puts("PASS signal expiry, HMI priority, peak epoch, short outage and journal rollover");
}
static void hmi_race(void){
    start();live_turbo(1);trial();
    /* A moving event that falls silent permits a speed query. */
    const uint8_t speed[]={0,0,0,231,0,0,1,144};
    live_data(231,speed,sizeof speed);
    run(1800);
    assert(latest().road==1 && data.item[SPEED].value==85);
    now+=100;live_poll();assert(job);
    pending=1;job(arg);pending=0;
    live_data(231,speed,sizeof speed);
    live_turbo(0);live_reset_peak();
    deliver_one();inspect();
    assert(data.item[SPEED].value==40 && !data.item[BOOST].valid &&
           !data.item[PEAK_BOOST].valid && !data.item[IAT].valid);
    peer.state=LINK_STOP;run(100);
    IS(transport,"MOIP");IS(speed_event,"TAGGED");IS(range_event,"RECEIVED");
    assert(data.item[SPEED].value==40 && data.item[RANGE].value==777);
    puts("PASS newer HMI events, switch and peak reset during an outstanding read");
}
static void rapid_reopen(void){
    unsigned probes=route_calls, released=now;
    assert(!peer.count);
    /* No request file is left. Reopening cannot skip or restart the
       original handover interval, even across a monotonic clock wrap. */
    for(int i=0;i<2;i++){
        live_visible(0);now+=150;live_visible(1);poll();
        assert(!peer.count && route_calls==probes && !data.item[RPM].valid);
    }
    run(LINK_LEASE+599-(now-released));
    assert(route_calls==probes && !calls && !peer.count);
    run(1);assert(route_calls==probes+1 && !peer.count);
}
static void generation(void){
    start();trial();
    unsigned old=latest().token;
    /* Hide, re-open, then deliver an old worker completion. */
    now+=100;live_poll();assert(job);
    pending=1;job(arg);pending=0;
    live_visible(0);live_visible(1);hmi();
    deliver_one();inspect();
    assert(!data.item[RPM].valid && data.item[RANGE].value==777);
    IS(transport,"MOIP");
    poll();
    assert(!peer.count && route_calls==2 && !data.item[RPM].valid);
    rapid_reopen();
    run(3300);assert(latest().token!=old && data.item[RPM].valid);
    /* A worker may be delayed even though its file was fresh on read. */
    now+=100;live_poll();assert(job);
    pending=1;job(arg);pending=0;
    now+=LINK_FRESH+1;deliver_one();inspect();
    assert(!data.item[RPM].valid && !data.item[OIL].valid);
    puts("PASS hide/reopen, stale worker completion and previous-generation lease");
}
static void loss(void){
    start();peer.fault=MISSING;trial();
    run(3100);assert(peer.count);
    run(300);assert(!peer.count);IS(transport,"MOIP");
    start();peer.state=LINK_TRY;trial();
    run(33000);assert(peer.count);
    run(1500);assert(!peer.count);IS(transport,"MOIP");
    start();peer.fail_write=1;trial();assert(!peer.count && !peer.reads);
    start();peer.fail_append=1;trial();
    run(800);assert(!peer.count && !data.item[RPM].valid);
    start();trial();peer.state=LINK_STOP;now+=100;poll();
    assert(!peer.count && !data.item[RPM].valid);
    rapid_reopen();
    start();trial();peer.state=LINK_STOP;peer.fail_remove=1;now+=100;poll();
    assert(peer.count && !data.item[RPM].valid);
    run(2*LINK_LEASE+599);assert(route_calls==2 && !calls);
    run(1);assert(route_calls==3);
    start();trial();peer.no_engine=1;run(6600);
    assert(!peer.count && !data.item[VOLT].valid);
    start();trial();peer.fault=CHECKSUM;
    run(3500);assert(peer.count);IS(connection,"LOST");
    run(200);assert(!peer.count && !data.item[RPM].valid);
    IS(transport,"MOIP");
    run(2000);assert(route_calls==2);
    run(27000);assert(route_calls>2 && peer.writes==1);
    peer.fault=GOOD;
    run(30000);assert(peer.writes==2 && data.item[RPM].valid);
    IS(transport,"MTP03");
    puts("PASS trial bounds, write failures, stop, engine loss, cooldown and retry");
}
int main(void){
    restart();
    eligibility();
    reject_frames();
    readings();
    hmi_race();
    loss();
    now=UINT32_MAX-7000;
    generation();
    live_visible(0);
    puts("PASS monotonic clock rollover");
    return 0;
}
