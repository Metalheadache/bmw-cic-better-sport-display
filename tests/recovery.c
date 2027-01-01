/* Drive the real CFW worker with synthetic replies, including partial blocks.
   Each accepted job gets one transport call at most. */
#include "bus.h"
#include "live/provider.h"
#include <stdarg.h>
#include <stdio.h>
#include <math.h>
static char messages[32768];
static unsigned used, primary, alternate, dynamic, oil_direct;
static int deny_cluster, bad_block;
static Snapshot snap;
static enum { SILENT, REFUSE_UDS, UNKNOWN, OFFLINE, KWP, PARTIAL, DIRECT, SHORT, UDS, FAILED, WRONG_SUPPLIER } mode;

void cfw_log(const char *fmt,...) {
    va_list args;
    va_start(args,fmt);
    int len=vsnprintf(messages+used,sizeof messages-used,fmt,args);
    va_end(args);
    assert(len>0 && (unsigned)len+2 < sizeof messages-used);
    used+=len;
    messages[used++]='\n';
    messages[used]=0;
    assert(!strstr(messages,"secret") && !strstr(messages,"private") && !strstr(messages,"FAKE-SERIAL"));
}

static int negative(CfwCarReply *r) {
    r->nrc=0x31;
    return 1;
}
static int answer(unsigned target,const CfwCarStep *s,unsigned n,CfwCarReply *r) {
    const uint8_t *b=s[n-1].bytes;
    if(target==0x60 && deny_cluster)return -1;
    if(target==0x60 && b[0]==0x21){
        if(b[1]==0x21){memcpy(r->bytes,"\x61\x21\x37\x78",4);r->size=4;return 0;}
        if(b[1]==10){r->bytes[0]=0x61;r->bytes[1]=10;r->bytes[8]=19;r->bytes[9]=64;r->size=10;return 0;}
    }
    if(target!=0x12 || mode==SILENT)return 2;
    if(mode==REFUSE_UDS){
        if(s[0].size!=3 || memcmp(b,"\x22\xf1\x50",3))return 2;
        memcpy(r->bytes,"\x7f\x22\x31",3);r->size=3;
        return negative(r);
    }
    if(mode==OFFLINE){
        r->nrc=CFW_CAR_LOST;
        memcpy(r->bytes,"FAKE-SERIAL",11);r->size=11;
        return -1;
    }
    if(b[0]==0x1a){
        if(mode==UDS)return 2;
        r->bytes[0]=0x5a;r->bytes[1]=0x80;
        r->bytes[11]=2;r->bytes[12]=mode==UNKNOWN?0xaf:0x32;r->bytes[13]=0x33;
        r->bytes[18]=mode==WRONG_SUPPLIER?4:8;r->size=31;
        memcpy(r->bytes+19,"FAKE-SERIAL",11);
        return 0;
    }
    if(!memcmp(b,"\x22\xf1\x50",3)){
        if(mode!=UDS)return 2;
        memcpy(r->bytes,"\x62\xf1\x50\x0f\x18\x10",6);r->size=6;return 0;
    }
    if(!memcmp(b,"\x22\xf4\x42",3))return 2;
    if(n==1 && s[0].size==3 && b[0]==0x22 && b[1]==0xf4) {
        assert(b[2]==0x0c || b[2]==5 || b[2]==0x5c);
        return negative(r);
    }
    assert(mode!=UNKNOWN);
    if(!memcmp(b,"\x22\x40\x00",3)){
        ++primary;
        if(mode==DIRECT || mode==FAILED || mode==WRONG_SUPPLIER)return negative(r);
        memcpy(r->bytes,"\x62\x40\x00",3);
        r->bytes[13]=0x0a;r->bytes[14]=0xc4;r->bytes[22]=mode==PARTIAL?0xff:0x8f;
        r->size=mode==SHORT?23:mode==UDS?31:43;
        return 0;
    }
    if(n==3){
        ++dynamic;
        if(mode==UDS){
            assert(!memcmp(b,"\x22\xf3\x03",3));
            if(bad_block){memcpy(r->bytes,"\x62\xf3\x03",3);r->size=3;return 0;}
            return negative(r);
        }
        assert(!memcmp(b,"\x21\xf0",2) && s[1].bytes[5]==0x44 && s[1].bytes[6]==2);
        if(mode==DIRECT || mode==FAILED || mode==WRONG_SUPPLIER)return negative(r);
        memcpy(r->bytes,"\x61\xf0\x00\xb8",4);r->size=4;
        return 0;
    }
    assert(n==1 && b[0]==0x22 && mode!=WRONG_SUPPLIER);
    unsigned did=b[1]*256u+b[2];
    if(did==0x4402 && mode==UDS){
        ++oil_direct;
        memcpy(r->bytes,"\x62\x44\x02\x00\xb8",5);r->size=5;return 0;
    }
    ++alternate;
    if(mode==FAILED)return 2;
    if(did==0x4807 || did==0x5822)return negative(r);
    if(did==0x5819){memcpy(r->bytes,"\x62\x58\x19\x05\x64",5);r->size=5;return 0;}
    if(did==0x5805){memcpy(r->bytes,"\x62\x58\x05\x90",4);r->size=4;return 0;}
    if(did==0x4408){memcpy(r->bytes,"\x62\x44\x08\x03\x7a",5);r->size=5;return 0;}
    assert(0);return 2;
}
static void run(unsigned ms) {
    for(unsigned i=0;i<ms;i+=20){
        unsigned before=calls+route_calls+discovery_calls;
        live_poll();finish();
        assert(calls+route_calls+discovery_calls-before<=1);
        now+=20;
    }
    live_snapshot(&snap);
}
static void reset(int scenario) {
    mode=scenario;
    live_visible(1);
    used=primary=alternate=dynamic=oil_direct=calls=route_calls=id_calls=aux_calls=discovery_calls=0;
    messages[0]=0;
}
static void expect(Signal signal,double value) {
    if(!snap.item[signal].valid || fabs(snap.item[signal].value-value)>.01)
        fprintf(stderr,"signal=%u expected=%g got=%g valid=%d\n%s",signal,value,snap.item[signal].value,snap.item[signal].valid,messages);
    assert(snap.item[signal].valid && fabs(snap.item[signal].value-value)<.01);
}
static void meters(void) {
    expect(VOLT,14.2);expect(FUEL,38.5);
}
static void missing(void) {
    assert(!snap.item[RPM].valid && !snap.item[OIL].valid && !snap.item[CLT].valid);
}
/* Enter the three-second wait after two silent identification rounds.
   Use the app clock instead of assuming how many fallback reads ran. */
static void lost_primary(int protocol) {
    reset(protocol);run(3000);expect(RPM,689);
    unsigned ids=id_calls+8;
    mode=SILENT;
    for(unsigned i=0;i<1000 && id_calls<ids;++i)run(20);
    assert(id_calls==ids && discovery_calls==2);
    missing();meters();
}
static void retry_primary(void) {
    for(int i=0;i<2;++i) {
        int protocol=i?UDS:KWP;
        lost_primary(protocol);
        unsigned ids=id_calls, routes=route_calls;
        run(400);missing();assert(id_calls==ids);
        mode=protocol;run(500);
        assert(id_calls==ids+1 && route_calls==routes);
        expect(RPM,689);expect(CLT,59.25);expect(OIL,90);meters();
    }
    lost_primary(KWP);
    unsigned ids=id_calls;
    run(2800);missing();meters();
    assert(id_calls==ids+2);
    run(400);assert(id_calls>ids+2); /* The full sweep was not postponed. */
    run(10000);missing();meters();
    assert(id_calls==ids+2+4+5+4); /* No more extra IDs on permanent loss. */
    ids=id_calls;run(7000);missing();assert(id_calls==ids);
    lost_primary(KWP);
    ids=id_calls;
    mode=UNKNOWN;run(2800);missing();meters();
    assert(id_calls==ids+1 && !strstr(messages,"trying standard"));

    /* E89 wakes between the KWP timeout and the UDS refusal. Only a
       previously working KWP ID may be retried in this case. */
    for(int i=0;i<2;++i) {
        lost_primary(i?UDS:KWP);
        ids=id_calls+6;
        run(2800);mode=REFUSE_UDS;
        for(unsigned n=0;n<60 && id_calls<ids;++n)run(20);
        assert(id_calls==ids);
        mode=i?UDS:KWP;run(1000);
        if(i) {missing();assert(id_calls==ids);}
        else {expect(RPM,689);assert(id_calls==ids+1);}
    }
}
int main(void) {
    fixture=answer;
    now=0xffffff00u;
    reset(SILENT);run(6000);missing();meters();
    assert(strstr(messages,"probe-tester=FA responder=40") && strstr(messages,"result=timeout"));
    assert(id_calls==12 && route_calls==3 && discovery_calls==2 && aux_calls>=5);
    reset(UNKNOWN);run(6000);missing();meters();
    assert(strstr(messages,"result=unmatched") && strstr(messages,"variant=AF33"));
    assert(!primary && !alternate);
    mode=KWP;run(7000);meters();expect(RPM,689);expect(CLT,59.25);expect(OIL,90);
    assert(strstr(messages,"result=compatible") && strstr(messages,"profile=MEVD174K matched=0001"));
    assert(primary && dynamic && !alternate);
    mode=SILENT;run(6500);missing();meters();
    assert(strstr(messages,"restarting identification"));
    mode=KWP;run(8000);expect(RPM,689);meters();

    retry_primary();
    reset(PARTIAL);run(3000);expect(RPM,689);expect(CLT,60);expect(OIL,90);
    assert(strstr(messages,"coolant profile target=12 request=224000 result=invalid-reply"));
    assert(strstr(messages,"coolant direct target=12 request=225805 result=ok"));
    assert(!strstr(messages,"rpm direct"));
    reset(SHORT);run(3000);expect(RPM,690);expect(CLT,60);expect(OIL,90);
    reset(DIRECT);run(3000);expect(RPM,690);expect(CLT,60);expect(OIL,89);meters();
    unsigned logs=used;
    run(60000);expect(RPM,690);expect(CLT,60);expect(OIL,89);meters();
    assert(used==logs && primary==2 && dynamic==1 && alternate>500);
    assert(strstr(messages,"negative-reply") && strstr(messages,"oil direct target=12 request=224408 result=ok"));
    reset(UDS);run(4000);expect(RPM,689);expect(CLT,59.25);expect(OIL,90);meters();
    assert(dynamic==1 && oil_direct>=4 && !alternate && strstr(messages,"result=exact"));
    bad_block=1;reset(UDS);run(4000);expect(OIL,90);meters();
    assert(dynamic==1 && oil_direct>=4 && !alternate);
    bad_block=0;deny_cluster=1;reset(KWP);run(6000);
    assert(primary>70 && !snap.item[VOLT].valid && !snap.item[FUEL].valid);
    expect(RPM,689);expect(CLT,59.25);expect(OIL,90);
    deny_cluster=0;
    reset(WRONG_SUPPLIER);run(4500);missing();meters();assert(!alternate);
    reset(FAILED);run(10000);missing();meters();
    assert(alternate && calls<110 && strstr(messages,"restarting identification"));
    route_note="secret; FA reply=40; F2 reply=12";
    reset(KWP);run(4000);
    assert(strstr(messages,"probe-tester=F2 responder=12") && !strstr(messages,"responder=40"));
    const char *notes[]={"secret; FA open=-1 net=-1","secret; FA open=-1 net=1; F2 open=-2 net=0",
                         "private; F2 open=-3 net=1","secret; FA open=-1 net=-","private net=10"};
    const char *hints[]={"unknown","off","on","unreported","unreported"};
    for (unsigned i=0; i<sizeof notes/sizeof notes[0]; ++i) {
        route_note=notes[i];
        reset(OFFLINE);route_error=CFW_CAR_OPEN+1;run(2900);
        char want[64];snprintf(want,sizeof want,"reason=81 network=%s",hints[i]);
        assert(!calls && strstr(messages,want));
    }
    route_note="secret; FA reply=40; private";
    reset(OFFLINE);route_error=CFW_CAR_OPEN+2;run(2900);
    assert(!calls && strstr(messages,"connection=open-failed"));
    route_error=0;run(200);
    assert(strstr(messages,"result=connection-lost"));
    mode=KWP;run(20000);expect(RPM,689);meters();
    puts("Discovery, partial N20 blocks, direct retries, service loss, recovery and log redaction passed");
    return 0;
}
