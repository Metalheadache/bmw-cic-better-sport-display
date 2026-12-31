/* End-to-end scheduler tests with synthetic, deliberately conflicting replies.
   No VIN, raw controller serials or geographic assumptions. */
#include "bus.h"
#include "live/provider.h"
#include "live/supplement.h"
#include <stdio.h>
#include <math.h>
static enum { S65, MSV, N20, UNKNOWN, QUIET, MALFORMED, NO_PROFILE } model;
static unsigned standard, standard_bad, standard_rpm, standard_temp, extras, count5802;
static unsigned reject_oil, reject_all, bad_size, bad_voltage, wrong_vendor, lost;
static unsigned voltage, auxiliary_mask, bad_packet, id_rev, intermittent, invalid_temp;
static Snapshot snap;
void cfw_log(const char *fmt,...) {(void)fmt;}

static int nocall(CfwCarReply *r,unsigned service) {
    *r=(CfwCarReply){.nrc=0x31,.size=3,.bytes={0x7f,service,0x31}};
    return 1;
}
static int word(CfwCarReply *r,unsigned off,unsigned v) {
    r->size=off+2;
    r->bytes[off]=v>>8;
    r->bytes[off+1]=v;
    return 0;
}
static int send_reply(unsigned target,const CfwCarStep *s,unsigned n,CfwCarReply *r) {
    const uint8_t *b=s[n-1].bytes;
    if (target==0x60 || target==0x63) {
        if (target==0x63) auxiliary_mask|=4;
        if (target==0x60 && b[0]==0x21 && b[1]==0x21) auxiliary_mask|=1;
        return nocall(r,b[0]);
    }
    if (target!=0x12) return 2;
    if (b[0]==0x1a || (b[0]==0x22 && b[1]==0xf1)) {
        if (model==QUIET) return 2;
        if (model==NO_PROFILE || b[0]==0x22) return nocall(r,b[0]);
        unsigned v=model==S65 ? 0x4a5a : model==MSV ? 0x4d57 :
                   model==N20 ? 0x5a4a : 0xabcd;
        *r=(CfwCarReply){.size=model==MALFORMED ? 12 : 31,
            .bytes={0x5a,0x80,[4]=0x07,0x85,0x43,0x18,[11]=model==N20?1:id_rev,
                    v>>8,v,[18]=wrong_vendor ? 0xff : model==N20 ? 8 : 4}};
        return 0;
    }
    if (b[0]==0x22 && b[1]==0xf4) {
        if (b[2]==0x42) {
            auxiliary_mask|=2;
            return nocall(r,b[0]);
        }
        assert(n==1 && s[0].size==3 && (b[2]==0x0c || b[2]==5 || b[2]==0x5c));
        if (b[2]==0x0c) standard_rpm++;
        else standard_temp++;
        if (!standard || (intermittent && standard_rpm>1)) return nocall(r,b[0]);
        *r=(CfwCarReply){.size=4,.bytes={0x62,0xf4,b[2],b[2]==5 ? 130 : 140}};
        if (b[2]==0x0c) word(r,3,3400);
        switch (standard_bad) {
            case 1: r->size++;break;
            case 2: r->size--;break;
            case 3: r->bytes[2]^=1;break;
            case 4: r->cached=1;break;
            case 5: r->bytes[3]=r->bytes[4]=0xff;break;
            case 6: r->nrc=0x31;break;
        }
        return 0;
    }
    assert(model==S65 || model==MSV || model==N20);
    if (lost) {lost=0;r->nrc=CFW_CAR_LOST;return -1;}
    if (reject_all) return nocall(r,s[0].bytes[0]);
    if (n==1 && b[0]==0x22 && b[1]==0x40 && b[2]==0) {
        *r=(CfwCarReply){.size=model==MSV ? 47 : 43,.bytes={0x62,0x40,0}};
        if (model==MSV) {
            r->bytes[10]=3;r->bytes[11]=7;
            r->bytes[19]=invalid_temp ? 255 : 184;
            r->bytes[30]=invalid_temp ? 255 : 200;
            if (bad_packet) r->size=bad_packet;
        } else {
            r->bytes[13]=11;r->bytes[14]=42;r->bytes[22]=172;
        }
        return 0;
    }
    if (n==1 && b[0]==0x22 && b[1]==0x42) {
        assert(model==N20 && (b[2]==1 || b[2]==5));
        *r=(CfwCarReply){.bytes={0x62,0x42,b[2]}};
        return word(r,3,b[2]==1 ? 25600 : 16640);
    }
    if (n==1 && model==N20) {
        if (b[1]!=0x44 || b[2]!=2) return nocall(r,b[0]);
        *r=(CfwCarReply){.bytes={0x62,0x44,2}};
        return word(r,3,184);
    }
    assert(n==3 && s[1].size==8 && !memcmp(b,"\x21\xf0",2));
    const uint8_t *d=s[1].bytes;
    if (model!=S65) return nocall(r,0x2c);
    assert(d[5]==0x58);
    unsigned raw;
    switch (d[6]) {
        case 0: raw=800;break;
        case 2: raw=3622;++count5802;break;
        case 3:
            assert(auxiliary_mask==7);
            ++voltage;raw=bad_voltage ? 256 : 144;break;
        case 28: if (reject_oil) return nocall(r,0x2c);raw=3752;break;
        default: ++extras;return nocall(r,0x2c);
    }
    *r=(CfwCarReply){.bytes={0x61,0xf0}};
    word(r,2,raw);
    if (bad_size) r->size=bad_size;
    return 0;
}
static void start(unsigned id) {
    standard=standard_bad=standard_rpm=standard_temp=extras=count5802=0;
    reject_oil=reject_all=bad_size=bad_voltage=wrong_vendor=lost=0;
    voltage=auxiliary_mask=bad_packet=id_rev=intermittent=invalid_temp=0;
    model=id;fixture=send_reply;live_visible(1);live_turbo(0);
}
static void run(unsigned ms) {
    for (unsigned t=0;t<ms;t+=20) {
        unsigned before=calls+route_calls+discovery_calls;
        live_poll();finish();now+=20;
        assert(calls+route_calls+discovery_calls-before<=1);
    }
    live_snapshot(&snap);
}
static void expect(Signal key,double v) {
    assert(snap.item[key].valid && fabs(snap.item[key].value-v)<0.01);
}
static void blank(void) {
    assert(!snap.item[RPM].valid && !snap.item[CLT].valid && !snap.item[OIL].valid);
}
int main(void) {
    now=0xffffff80u;
    start(S65);run(7000);expect(RPM,800);expect(OIL,102);expect(CLT,89);expect(VOLT,14.4);
    assert(voltage && count5802 && !extras);
    start(S65);bad_voltage=1;run(7000);expect(RPM,800);assert(voltage && !snap.item[VOLT].valid);
    start(S65);reject_oil=standard=1;run(5500);
    expect(RPM,800);expect(OIL,100);expect(CLT,90);assert(!count5802);
    start(S65);run(3000);assert(count5802);
    lost=reject_oil=1;count5802=0;run(10000);assert(!count5802 && !snap.item[CLT].valid);
    start(S65);wrong_vendor=1;run(3000);expect(OIL,102);assert(!count5802);
    start(S65);id_rev=1;run(3000);expect(RPM,800);assert(!count5802);
    for (unsigned n=3;n<=6;++n) if(n!=4) {
        start(S65);bad_size=n;run(6000);blank();assert(!count5802 && !snap.item[VOLT].valid);
    }
    start(MSV);run(5500);expect(RPM,775);expect(OIL,102);expect(CLT,90);
    for (unsigned n=46;n<=48;n+=2) {
        start(MSV);bad_packet=n;run(3800);assert(!snap.item[OIL].valid);
    }
    start(MSV);wrong_vendor=1;run(3800);assert(!snap.item[OIL].valid);
    start(MSV);invalid_temp=1;run(3800);expect(RPM,775);
    assert(!snap.item[CLT].valid && !snap.item[OIL].valid);
    start(N20);live_turbo(1);run(6000);expect(BOOST,.3);expect(PEAK_BOOST,.3);
    expect(RPM,714.5);expect(CLT,81);expect(OIL,90);
    start(S65);standard=reject_all=1;run(5000);expect(RPM,850);expect(CLT,90);expect(OIL,100);
    start(UNKNOWN);standard=1;run(6000);expect(RPM,850);expect(CLT,90);expect(OIL,100);
    standard=0;model=S65;run(1600);expect(RPM,800);expect(CLT,89);expect(OIL,102);
    for (unsigned n=1;n<=6;++n) {
        start(UNKNOWN);standard=1;standard_bad=n;run(10000);blank();
    }
    start(MALFORMED);standard=1;run(30000);blank();assert(!standard_rpm && !standard_temp);
    start(QUIET);standard=intermittent=1;run(30000);blank();assert(standard_rpm && !standard_temp);
    start(QUIET);run(90000);blank();assert(standard_rpm<8 && !standard_temp);
    for(unsigned k=0;k<2;k++){
        start(k?NO_PROFILE:QUIET);standard=1;run(30000);
        expect(RPM,850);expect(CLT,90);expect(OIL,100);
        LiveStatus page;live_status(&page);assert(!page.confirmed.target);
    }
    puts("S65, N20, MSV80, fallback sources, identity proof, malformed frames and recovery passed");
}
