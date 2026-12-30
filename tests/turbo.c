/* E70 N55 using the stock job interface with synthetic ECU replies. */
#include "bus.h"
#include <math.h>
#include <stdio.h>
#include "live/provider.h"

void cfw_log(const char *fmt,...){(void)fmt;}
enum Fault { GOOD, REFUSED, TRUNCATED, EXTRA, PREFIX, CACHED, INVALID_MAP,
             INVALID_BARO, INVALID_OIL, LOST };
static enum Fault group_fault;
static unsigned map_calls,baro_calls,oil_calls,groups,rpm_calls;
static int map_hpa,baro_hpa,iat,unmatched,missing_baro,missing_map,drop;
static int pressure_reply;

static void word(uint8_t *p,unsigned raw){
    p[0]=raw>>8;
    p[1]=raw;
}
static int car_reply(unsigned target,const CfwCarStep *q,unsigned n,CfwCarReply *r){
    if(target==0x60){
        if(!memcmp(q->bytes,"\x21\x21",2))
            *r=(CfwCarReply){.size=4,.bytes={0x61,0x21,0x37,0x78}};
        else if(!memcmp(q->bytes,"\x21\x0a",2))
            *r=(CfwCarReply){.size=10,.bytes={0x61,0x0a,[8]=19,[9]=64}};
        else return 2;
        return 0;
    }
    assert(target==0x12);
    if(n==1 && q->size==2 && !memcmp(q->bytes,"\x1a\x80",2)){
        *r=(CfwCarReply){.size=31,.bytes={0x5a,0x80,[11]=unmatched?3:1,[12]=0x4d,[13]=0x56}};
        return 0;
    }
    if(drop){r->nrc=CFW_CAR_LOST;return -1;}
    if(n==1 && q->size==3 && !memcmp(q->bytes,"\x22\x40\0",3)){
        ++rpm_calls;
        *r=(CfwCarReply){.size=43,.bytes={0x62,0x40,0,[13]=31,[14]=64,[21]=iat,[22]=184}};
        return 0;
    }
    assert(n==3 && q[0].size==3 && !memcmp(q[0].bytes,"\x2c\xf0\x04",3));
    assert(q[2].size==2 && !memcmp(q[2].bytes,"\x21\xf0",2));
    const uint8_t *d=q[1].bytes;
    *r=(CfwCarReply){.size=4,.bytes={0x61,0xf0}};
    unsigned map=(unsigned)round(map_hpa/.078125),baro=(unsigned)round(baro_hpa/.0390625);
    if(q[1].size==20){
        assert(!memcmp(d,"\x2c\xf0\x02\x01\x02\x42\x05\x01"
                         "\x02\x03\x02\x42\x01\x01\x02\x05\x02\x44\x02\x01",20));
        /* Never group until each single job has succeeded. */
        assert(map_calls && baro_calls && oil_calls && !unmatched);
        groups++;
        pressure_reply=1;
        r->size=8;
        word(r->bytes+2,map);word(r->bytes+4,baro);word(r->bytes+6,200);
        switch(group_fault){
            case GOOD: break;
            case REFUSED: r->nrc=0x31;return 1;
            case TRUNCATED: --r->size;break;
            case EXTRA: ++r->size;break;
            case PREFIX: r->bytes[1]=0xf1;break;
            case CACHED: r->cached=1;break;
            case INVALID_MAP: word(r->bytes+2,0xffff);break;
            case INVALID_BARO: word(r->bytes+4,0xffff);break;
            case INVALID_OIL: word(r->bytes+6,0xffff);break;
            case LOST: r->nrc=CFW_CAR_LOST;return -1;
        }
        return 0;
    }
    assert(q[1].size==8 && !memcmp(d,"\x2c\xf0\x02\x01\x02",5) && d[7]==1);
    if(d[5]==0x44 && d[6]==2){++oil_calls;word(r->bytes+2,200);return 0;}
    assert(d[5]==0x42 && !unmatched);
    if(d[6]==1){
        ++baro_calls;
        if(missing_baro){r->nrc=0x31;return 1;}
        word(r->bytes+2,baro);
    }else{
        assert(d[6]==5);
        ++map_calls;
        if(missing_map)return 2;
        word(r->bytes+2,map);
        pressure_reply=1;
    }
    return 0;
}

static void begin(int enabled){
    live_visible(1);live_turbo(enabled);
    map_calls=baro_calls=oil_calls=groups=rpm_calls=0;
    map_hpa=2000;baro_hpa=1000;iat=104;
    unmatched=missing_baro=missing_map=drop=0;
    group_fault=GOOD;
}
static Sample get(Signal id){
    Snapshot snap;
    live_snapshot(&snap);
    return snap.item[id];
}
static void check(Signal id,double value){
    Sample a=get(id);
    assert(a.valid && fabs(a.value-value)<.001);
}
static void tick(unsigned n){
    while(n--){
        unsigned before=calls;
        live_poll();finish();
        assert(calls-before<=1);
        now+=20;
    }
}
/* Pause after the worker has produced a reading but before CFW has
   delivered it on the app thread. The caller must deliver_one(). */
static void hold_pressure(void){
    for(int i=0;i<100;i++){
        pressure_reply=0;
        live_poll();
        if(job){
            pending=1;job(arg);pending=0;
            if(pressure_reply)return;
            deliver_one();
        }
        now+=20;
    }
    assert(0);
}
static void capture(void){
    now=0xfffff800u;
    begin(0);tick(150);
    assert(!map_calls && !baro_calls && !groups && rpm_calls>20);
    assert(!get(IAT).valid && !get(BOOST).valid && !get(PEAK_BOOST).valid);
    live_turbo(1);tick(100);
    assert(groups>5 && map_calls==1 && baro_calls==1);
    check(IAT,30);check(RPM,2000);check(CLT,90);check(OIL,102);
    assert(get(IAT).timestamp==get(RPM).timestamp);
    check(BOOST,1);check(PEAK_BOOST,1);
    /* A one-sample peak between UI redraws must survive the next sample. */
    map_hpa=2300;hold_pressure();deliver_one();
    map_hpa=700;tick(50);
    check(BOOST,-.3);check(PEAK_BOOST,1.3);
    unsigned requests=groups+map_calls+baro_calls;
    live_turbo(0);tick(600);
    assert(groups+map_calls+baro_calls==requests);
    check(PEAK_BOOST,1.3);assert(!get(BOOST).valid && !get(IAT).valid);
    live_turbo(1);tick(60);check(PEAK_BOOST,1.3);
    live_reset_peak();tick(40);
    check(BOOST,-.3);assert(!get(PEAK_BOOST).valid);
    map_hpa=1900;baro_hpa=900;tick(30);check(BOOST,1);check(PEAK_BOOST,1);
    iat=255;tick(165);assert(!get(IAT).valid);check(RPM,2000);
    iat=104;tick(10);check(IAT,30);
    live_visible(0);
    assert(!get(BOOST).valid && !get(IAT).valid && !get(PEAK_BOOST).valid);
}
static void expiry(void){
    begin(1);tick(100);check(PEAK_BOOST,1);
    map_hpa=2400;hold_pressure();
    live_reset_peak();deliver_one();
    assert(!get(PEAK_BOOST).valid);check(BOOST,1);
    map_hpa=1400;tick(30);check(PEAK_BOOST,.4);
    map_hpa=2700;hold_pressure();now+=BOOST_TTL_MS+1;deliver_one();
    assert(!get(BOOST).valid);check(PEAK_BOOST,.4);
    hold_pressure();live_turbo(0);live_turbo(1);deliver_one();
    assert(!get(BOOST).valid);check(PEAK_BOOST,.4);
    hold_pressure();live_visible(0);live_visible(1);deliver_one();
    assert(!get(BOOST).valid && !get(PEAK_BOOST).valid);
    tick(100);check(BOOST,1.7);
    drop=1;tick(20);assert(!get(BOOST).valid && !get(PEAK_BOOST).valid && !get(IAT).valid);
    drop=0;map_hpa=1400;tick(200);check(PEAK_BOOST,.4);
}
static void faults(void){
    for(unsigned f=REFUSED; f<=LOST; ++f){
        begin(1);
        group_fault=f;
        hold_pressure();deliver_one();check(BOOST,1);
        map_hpa=2300;
        hold_pressure();deliver_one();
        assert(groups==1);
        if(f==LOST)assert(!get(PEAK_BOOST).valid);
        else check(PEAK_BOOST,f==INVALID_OIL?1.3:1);
        map_hpa=1600;tick(300);
        assert(groups==1 && map_calls>3 && baro_calls>1 && oil_calls>1);
        check(BOOST,.6);check(RPM,2000);check(OIL,102);
    }
    begin(1);missing_baro=1;tick(500);
    assert(!map_calls && !groups && !get(BOOST).valid && !get(PEAK_BOOST).valid);
    check(IAT,30);check(RPM,2000);
    begin(1);missing_map=1;tick(500);
    assert(map_calls==3 && !groups && !get(BOOST).valid && !get(PEAK_BOOST).valid);
    check(IAT,30);check(OIL,102);check(VOLT,14.2);
    begin(1);group_fault=REFUSED;tick(100);
    missing_baro=1;tick(400);assert(!get(BOOST).valid);check(PEAK_BOOST,1);
    unsigned old=map_calls;tick(40);assert(map_calls==old);
    begin(1);group_fault=REFUSED;tick(100);
    missing_map=1;tick(120);assert(!get(BOOST).valid);check(PEAK_BOOST,1);
    missing_map=0;tick(140);check(BOOST,1);
    /* A compatible but unknown KWP index may retain its existing gauges.
       It does not authorize new pressure requests or IAT decoding. */
    begin(1);unmatched=1;tick(200);
    assert(!baro_calls && !map_calls && !groups && !get(IAT).valid);
    check(RPM,2000);
}
int main(void){
    fixture=car_reply;
    capture();expiry();faults();
    puts("N55 grouped and individual readings, pressure validity, session peak and late jobs passed");
    return 0;
}
