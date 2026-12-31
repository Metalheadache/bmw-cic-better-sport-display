/* Exercise the actual polling loop. A speed sample must come from an
   identified ECU, a stopped event or an existing supported speed format. */
#include "bus.h"
#include "live/provider.h"
#include "live/road.h"
#include <stdio.h>
#include <math.h>
void cfw_log(const char *fmt,...) {(void)fmt;}

static int method, speed_calls, scan_mode, reply_mode, just_read;
static Snapshot snap;
static void tick(unsigned count) {
    while (count--) {
        unsigned n=calls+route_calls+discovery_calls;
        live_poll(); finish();
        assert(calls+route_calls+discovery_calls-n<=1);
        now+=20;
    }
    live_snapshot(&snap);
}
static void expect(double v) {
    live_snapshot(&snap);
    if (v<0) assert(!snap.item[SPEED].valid);
    else assert(snap.item[SPEED].valid && fabs(snap.item[SPEED].value-v)<0.001);
}
static void tagged(unsigned raw) {
    const uint8_t b[]={0,0,0,231,raw>>24,raw>>16,raw>>8,raw};
    live_data(231,b,sizeof b);
}
static void reset(int option,int discovery) {
    speed_calls=discovery_calls=just_read=reply_mode=0;
    method=option;
    scan_mode=discovery;
    live_visible(1);
}
static int group(unsigned target,CfwCarIdent *out) {
    assert(scan_mode);
    if (scan_mode==5) return -1;
    if (target==0xdf) return 0;
    *out=(CfwCarIdent){.source=scan_mode==2?0x60:0x12,.size=scan_mode==3?8:24,
                       .bytes={0x5a,0x80,[11]=1,[12]=0x32,[13]=0x33,[18]=8}};
    return 1;
}
static int refuse(CfwCarReply *r) {r->nrc=0x31;return 1;}
static int car_reply(unsigned target,const CfwCarStep *s,unsigned n,CfwCarReply *r) {
    if(target==0x60) return refuse(r);
    if(target!=0x12 || (scan_mode && !(scan_mode==1 && discovery_calls)))return 2;
    const uint8_t *q=s[n-1].bytes;
    if (q[0]==0x1a) {
        *r=(CfwCarReply){.size=31,.bytes={0x5a,0x80,[11]=1,[12]=0x32,[13]=0x33,[18]=8}};
        return 0;
    }
    if(s[n-1].size==3 && !memcmp(q,"\x22\x40\x00",3)) {
        *r=(CfwCarReply){.size=43,.bytes={0x62,0x40,0,[13]=10,[14]=196,[22]=143}};
        return 0;
    }
    if(n==3 && s[1].bytes[5]==0x44){
        memcpy(r->bytes,"\x61\xf0\0\xb8",4);r->size=4;return 0;
    }
    int requested;
    if(n==1 && !memcmp(q,"\x22\xf4\x0d",3))requested=0;
    else if(n==1 && !memcmp(q,"\x22\x5a\xb1",3))requested=1;
    else if(n==3 && s[0].size==3 && s[1].size==8 && !memcmp(s[0].bytes,"\x2c\xf0\x04",3) &&
            !memcmp(s[1].bytes,"\x2c\xf0\x02\x01\x02\x5a\xb1\x01",8) &&
            !memcmp(q,"\x21\xf0",2))requested=2;
    else return refuse(r);
    ++speed_calls;just_read=1;
    if (requested!=method) return refuse(r);
    static const uint8_t a[][5]={{0x62,0xf4,0x0d,27},{0x62,0x5a,0xb1,0x29,0xc0},{0x61,0xf0,0x29,0xc0}};
    r->size=method==1?5:4;
    memcpy(r->bytes,a[method],r->size);
    if (reply_mode==1)r->cached=1;
    if (reply_mode==2)r->size--;
    if (reply_mode==3)r->size++;
    if (reply_mode==4)r->bytes[1]^=1;
    if (reply_mode==5)r->bytes[r->size-1]=r->bytes[r->size-2]=0xff;
    if (reply_mode==6)r->nrc=0x31;
    if (reply_mode==7)return 2;
    if (reply_mode==8)r->bytes[r->size-1]=0xff;
    return 0;
}
static void range_packets(void) {
    unsigned km=0;
    const uint8_t *a=(const uint8_t *)"\0\0\0\xec\0\0\x01\x9a";
    assert(range_event(a,8,&km) && km==410);
    assert(range_event((const uint8_t *)"\0\0\0\xec\x01\x9a",6,&km) && km==410);
    assert(range_event((const uint8_t *)"\0\4\x01\x9a",4,&km) && km==410);
    assert(range_event((const uint8_t *)"\0\4\0\0\x01\x9a",6,&km) && km==410);
    assert(range_event((const uint8_t *)"\0\0\0\xec\0\0\0\0",8,&km) && km==0);
    assert(!range_event((const uint8_t *)"\0\0\0\xe7\0\0\0\x32",8,&km));
    assert(!range_event((const uint8_t *)"\0\0\0\xe7\0\x32",6,&km));
    assert(!range_event((const uint8_t *)"\0\0\0\xec\xff\xff",6,&km));
    assert(!range_event((const uint8_t *)"\0\0\0\xec\0\0\x07\xd1",8,&km));
    assert(!range_event((const uint8_t *)"\0\0\0\xec\x01\0\0\x32",8,&km));
    assert(!range_event((const uint8_t *)"\0\x09\0\x36",4,&km));
    assert(!range_event(a,7,&km) && !range_event(a,9,&km) && !range_event(NULL,8,&km));
    live_visible(1);
    live_data(236,a,8);
    live_snapshot(&snap);
    assert(snap.item[RANGE].valid && snap.item[RANGE].value==410);
    now+=9500;
    live_data(236,(const uint8_t *)"\0\0\0\xe7\0\0\0\x32",8);
    now+=501;live_snapshot(&snap);
    assert(!snap.item[RANGE].valid);
}
int main(void) {
    range_packets();
    fixture=car_reply;group_fixture=group;
    now=0xfffffe80u;
    reset(0,0);
    for(int i=0;i<4;i++){
        tagged(0);
        for(int k=0;k<50;k++){tick(1);expect(0);}
    }
    assert(!speed_calls);
    tick(26);expect(-1);
    tagged(0);expect(0);
    for(unsigned raw=48;raw<=57;raw++){tagged(raw);expect(raw/10.0);}
    tagged(769);expect(76.9);tagged(1305);expect(130.5);tagged(4000);expect(400);
    tagged(4001);expect(-1);
    tagged(0xffffffffu);expect(-1);
    live_data(231,(const uint8_t *)"\0\0\0\xec\0\0\0\x34",8);expect(-1);
    live_data(231,(const uint8_t *)"\0\0\0\xe7\0\x34",6);expect(-1);
    live_data(231,(const uint8_t *)"\0\x09\0\x38\0\x37\0\0",8);expect(87);
    live_data(231,(const uint8_t *)"\0\4\0\0\0\x34",6);expect(52);
    tick(38);expect(-1);
    for(int option=0;option<3;option++){
        reset(option,0);tagged(52);tick(60);expect(5.2);assert(!speed_calls);tick(110);
        expect(option?83.5:27);
        assert(snap.item[RPM].valid && snap.item[OIL].valid && speed_calls>=5 && speed_calls<=13);
        tagged(260);expect(26);
        tagged(0);expect(0);int before=speed_calls;tick(60);expect(0);
        assert(speed_calls==before);
        for(int bad=1;bad<=8;bad++){
            if (bad==8 && option!=0) continue;
            reset(option,0);reply_mode=bad;tagged(52);tick(140);expect(-1);
            assert(speed_calls==3 && snap.item[RPM].valid);
        }
    }
    /* A newer park event supersedes an outstanding worker reply. */
    reset(0,0);tagged(52);
    for(int i=0;i<100 && !just_read;i++){
        live_poll();
        if(job){
            pending=1;job(arg);pending=0;
            if(just_read)tagged(0);
            job=NULL;done(arg);
        }
        now+=20;
    }
    assert(just_read);expect(0);
    reset(3,0);tagged(52);tick(1000);expect(-1);
    assert(speed_calls==3 && snap.item[RPM].valid);
    reset(0,1);tick(200);assert(discovery_calls==1 && snap.item[RPM].valid);
    for(int i=2;i<=5;i++){
        reset(0,i);tagged(52);tick(1000);expect(-1);
        assert(!snap.item[RPM].valid && !speed_calls);
        assert(discovery_calls==((i==4 || i==5)?1:2));
    }
    puts("Speed framing, 1 Hz zero, 3 ECU paths, stale replies, backoff and functional discovery passed");
}
