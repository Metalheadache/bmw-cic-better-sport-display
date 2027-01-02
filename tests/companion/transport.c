/* Exercise the released transport with the QNX ABI boundary mocked. Neither
 * host nor SH-4 test opens a socket, uses USB or communicates with a car. */
#include "../../companion/transport.h"
#include <string.h>
#ifdef MTP_SIM
extern void sim_fail(unsigned);
#define assert(x) ((x) ? (void)0 : sim_fail(__LINE__))
#define main run_tests
#else
#include <assert.h>
#include <stdio.h>
#include "../../app/live/n57/diag.h"
#include "../../app/live/engine.h"
#endif

typedef unsigned char Byte;
enum { RX=0, TX=37, MAX=4096 };
enum { STANDARD, GMTP, F2_ONLY, SECONDARY, ROUTED, OFF, MALFORMED, ABORT_OPEN, ABORT_RX, REVOKED, INVALID_ID };
enum { HEALTHY, NEGATIVE, NEG_CLEAR, FAIL_DEFINE, PENDING, SLOW, SILENT, STALE, ERROR,
       LOSS, NOISE, OVERSIZE, DROP_LEASE, CORRUPT, LOST_NETWORK, INVALID_UDS, LOST_MOST, REFUSE_ID, BAD_ID };
static struct {
    unsigned now, timer, arms, transfers, opens, closes, sends, ids, reads, active, allowed;
    unsigned rx, tx, tester, reg, beat, miss_tx, fail_close, fail_arm, bad_ack;
    unsigned flavor, fault, queued, next, supplied;
    Byte packets[10][MAX];
} io;
uint32_t cfw_time_ms(void) { assert(!io.timer); return io.now; }
int mt_allowed(void) { assert(!io.timer); return io.allowed; }

int name_open(const char *s,int flags)
{
    assert(!flags && io.allowed && !io.timer);
    if (!strcmp(s,"mtp03-out")) {
        assert(!io.rx && !io.tx);
        io.rx=1;
        if (io.flavor==ABORT_RX) io.allowed=0;
        io.opens++;
        io.queued=io.next=0;
        return RX;
    }
    assert(io.rx && !io.tx && !strcmp(s,"mtp03-in"));
    if (io.miss_tx) return -1;
    io.opens++;
    io.tx=1;
    return TX;
}
int name_close(int fd)
{
    assert(!io.timer);
    if (fd==RX) { assert(io.rx); io.rx=0; }
    else { assert(fd==TX && io.tx); io.tx=0; }
    io.closes++;
    return io.fail_close ? -1 : 0;
}
int TimerTimeout(int id,int flags,const void *event,const unsigned long long *ns,
                 unsigned long long *old)
{
    assert(!io.timer && id==2 && flags==0x50 && !event && !old && ns && *ns);
    if (io.fail_arm) return -1;
    io.arms++;
    io.timer=(unsigned)(*ns/1000000u);
    assert(io.timer && io.timer<=2500);
    return 0x40;
}

static Byte *push(unsigned size,unsigned type)
{
    assert(size<=MAX);
    if (io.queued==io.next) io.queued=io.next=0;
    assert(io.queued<10);
    Byte *p=io.packets[io.queued++];
    memset(p,0,size);
    p[0]=(Byte)(size>>8); p[1]=(Byte)size;
    p[2]=(Byte)(type>>8); p[3]=(Byte)type;
    return p;
}
static Byte *channel(unsigned ecu,unsigned n)
{
    Byte *p=push(14+n,io.flavor==STANDARD ? 0x02db : 0x0201);
    p[6]=6; p[7]=(Byte)io.tester; p[9]=0x50;
    p[10]=0x0c; p[11]=io.flavor!=STANDARD;
    p[12]=(Byte)ecu; p[13]=(Byte)io.tester;
    return p+14;
}
static void neg(unsigned ecu,unsigned service,unsigned code)
{
    Byte *p=channel(ecu,3);
    p[0]=0x7f; p[1]=(Byte)service; p[2]=(Byte)code;
}
#ifndef MTP_SIM
static const EngineDef *profile;
static unsigned kwp_size;
#endif
static void id(unsigned ecu,const Byte *q)
{
    io.ids++;
    if (io.flavor==ROUTED && !io.active) return;
    if (io.flavor==F2_ONLY && io.tester!=0xf2) return;
    if (io.flavor==SECONDARY && ecu!=0x13) return;
    if (io.fault==REFUSE_ID) { neg(ecu,q[0],0x31); return; }
    if (io.fault==BAD_ID) { memcpy(channel(ecu,3),"\x62\xf1\x50",3); return; }
    if (io.fault==STALE) {
        neg(ecu,0x22,0x31);
        memcpy(channel(ecu,3),"\x62\xf1\x50",3);
        /* This is the old RPM reading. It must be drained by the ID barrier. */
        memcpy(channel(ecu,5),"\x62\xf4\x0c\x7f\xff",5);
        io.fault=HEALTHY;
    }
#ifndef MTP_SIM
    if (profile) {
        assert(profile->address==ecu);
        if (!profile->kwp) {
            if (q[0]==0x1a) { neg(ecu,0x1a,0x12); return; }
            Byte *p=channel(ecu,6);
            memcpy(p,"\x62\xf1\x50",3);
            p[3]=(Byte)(profile->diag>>16);
            p[4]=(Byte)(profile->diag>>8);
            p[5]=(Byte)profile->diag;
        } else {
            assert(q[0]==0x1a);
            Byte *p=channel(ecu,kwp_size);
            p[0]=0x5a; p[1]=0x80;
            p[10]=(Byte)(profile->diag>>8);
            p[11]=(Byte)profile->diag;
            const char *variant=*profile->variant=='*' ? "4D58" : profile->variant;
            assert(n57_hex(variant,p+12,4)>0);
        }
        return;
    }
#endif
    if (io.flavor==INVALID_ID) {
        neg(ecu,q[0],0x31);
        return;
    }
    if (io.flavor==SECONDARY) {
        if (q[0]==0x1a) neg(ecu,0x1a,0x12);
        else memcpy(channel(ecu,6),"\x62\xf1\x50\x0f\x1a\x20",6);
    } else if (q[0]==0x1a) {
        Byte *p=channel(ecu,31);
        p[0]=0x5a; p[1]=0x80;
        p[11]=1; p[12]=0x32; p[13]=0x33; p[18]=8;
    } else memcpy(channel(ecu,6),"\x62\xf1\x50\x0f\x18\x10",6);
}

static void read_job(unsigned ecu,const Byte *q,unsigned n)
{
    io.reads++;
    unsigned clear=q[0]==0x2c && (q[1]==3 || (q[1]==0xf0 && n==3));
    switch (io.fault) {
    case NEGATIVE: neg(ecu,q[0],0x22); return;
    case NEG_CLEAR: if (clear) { neg(ecu,0x2c,0x31); return; } break;
    case FAIL_DEFINE: if (!clear) { neg(ecu,0x2c,0x31); return; } break;
    case INVALID_UDS: if (clear) { memcpy(channel(ecu,4),"\x6c\x03\xf3\x04",4); return; } break;
    case PENDING: neg(ecu,q[0],0x78); break;
    case SLOW: neg(ecu,q[0],0x78); return;
    case SILENT: return;
    case NOISE:
        memcpy(channel(ecu,3),"\x62\xf4\x0c",3);
        neg(0x7a,q[0],0x31);
        neg(ecu,0x21,0x31);
        memcpy(channel(ecu,5),"\x62\xf4\x0d\x44\x44",5);
        channel(ecu,5)[-1]=0xf1;
        channel(ecu,5)[-7]=0xf1;
        channel(ecu,5)[-3]=0x12;
        break;
    case ERROR: {
        Byte *p=channel(ecu,2);
        p[-4]=15; p[-2]=2; p[-1]=14;
        return;
    }
    case LOST_MOST: {
        Byte *p=channel(ecu,2);
        p[-4]=15; p[-2]=4; p[-1]=12;
        push(4,0x0305); return;
    }
    case LOSS: push(4,0x0600);return;
    case LOST_NETWORK: push(4,0x0305); return;
    case CORRUPT: push(5,0x0701); return;
    case OVERSIZE: (void)channel(ecu,513); return;
    case DROP_LEASE: io.allowed=0; break;
    }
    if (q[0]==0x2c && q[1]!=0x10) {
        if (q[1]==0xf0) memcpy(channel(ecu,2),"\x6c\xf0",2);
        else {
            Byte *p=channel(ecu,4);
            p[0]=0x6c; memcpy(p+1,q+1,3);
        }
    } else {
        unsigned width=q[0]==0x22 ? 3 : 2;
        Byte *p=channel(ecu,width+2);
        p[0]=(Byte)(q[0]+0x40); memcpy(p+1,q+1,width-1);
        p[width]=12; p[width+1]=128;
        if (io.fault==NOISE) p[-3]=0x10;
    }
}
static void sent(const Byte *pkt,unsigned n)
{
    assert(io.allowed && n>=4 && pkt[0]*256u+pkt[1]==n);
    if (n==8 && !memcmp(pkt,"\x00\x08\x06\xdb\x00\x01\x00\x02",8)) {
        if (io.flavor==ABORT_OPEN) io.allowed=0;
        return;
    }
    if (n==4 && !memcmp(pkt,"\x00\x04\x01\x09",4)) {
        push(4,0x0500);
    } else if (n==4 && !memcmp(pkt,"\x00\x04\x05\x01",4)) {
        io.beat++;
        if (io.flavor==STANDARD) {
            push(4,0x0304);
            Byte *p=push(16,0x02db);
            p[6]=2; p[8]=10; p[9]=1; p[10]=12; p[14]=6; p[15]=0xfa;
        } else {
            Byte *p=push(20,0x0701);
            p[5]=io.flavor==MALFORMED ? 4 : 3;
            p[9]=io.flavor==ROUTED ? 0x47 : 0;
            p[10]=6; p[11]=0xf7; p[14]=6; p[15]=0xfa; p[18]=6; p[19]=0xf2;
        }
    } else if (n==8) {
        assert(!memcmp(pkt,"\x00\x08\x01\x00\x05\x06",6));
        assert(pkt[7]==(io.flavor==STANDARD ? 0 : 0xdb));
        io.reg++; io.tester=pkt[6];
        if (io.flavor==OFF) push(4,0x0a00);
        if (io.flavor==REVOKED) {
            Byte *p=push(12,0x0701);
            p[7]=1; p[10]=6; p[11]=(Byte)io.tester;
        }
    } else {
        assert(n>=16 && pkt[2]==2 && pkt[3]==0xdb && pkt[6]==6 && pkt[7]==io.tester);
        assert(pkt[9]==0x50 && pkt[10]==0 && pkt[11]==(io.flavor!=STANDARD));
        assert(pkt[12]==io.tester && pkt[4]==0);
        io.active=pkt[5];
        assert(!io.active || (io.flavor==ROUTED && io.active==0x47));
        const Byte *q=pkt+14;
        if (q[0]==0x1a || (q[0]==0x22 && q[1]==0xf1 && q[2]==0x50)) id(pkt[13],q);
        else read_job(pkt[13],q,n-14);
    }
}
int MsgSend_r(int fd,const void *request,unsigned n,void *reply,unsigned cap)
{
    assert(io.rx && io.tx && io.timer);
    io.transfers++;
    unsigned budget=io.timer;
    io.timer=0;
    if (fd==TX) {
        assert(budget<=500 && cap==sizeof n);
        unsigned ack=io.bad_ack ? n-1 : n;
        memcpy(reply,&ack,sizeof ack); io.sends++;
        sent(request,n);
    } else {
        assert(fd==RX && n==sizeof cap && *(const unsigned *)request==cap);
        if (io.queued==io.next) {
            io.now+=budget;
            return -260;
        }
        Byte *p=io.packets[io.next++];
        unsigned size=p[0]*256u+p[1];
        assert(size<=cap);
        memcpy(reply,p,size);
    }
    io.now++;
    return 0;
}

static void reset(unsigned flavor)
{
    mt_close();
    assert(io.opens==io.closes && !io.rx && !io.tx && !io.timer);
    assert(io.transfers==io.arms);
    memset(&io,0,sizeof io);
    io.now=0xffffff00u;
    io.flavor=flavor;
    io.allowed=1;
}
static void start(unsigned flavor,unsigned expected)
{
    unsigned tester,engine;
    reset(flavor);
    assert(!mt_open(&tester,&engine));
    assert(io.reg && io.beat && tester==expected && io.tester==expected);
    assert(engine==(flavor==SECONDARY ? 0x13u : 0x12u));
}
static void blocked(unsigned flavor)
{
    unsigned tester,engine;
    reset(flavor);
    assert(mt_open(&tester,&engine)<0 && !tester && !engine);
    assert(io.now-0xffffff00u<=18000u && !io.rx && !io.tx);
}
static const Byte rpm[]={0x22,0xf4,0x0c};
static const CfwCarStep read_rpm={rpm,3};
static CfwCarReply answer;
static void check_rpm(void)
{
    assert(!mt_query(0x12,&read_rpm,1,300,&answer));
    assert(answer.size==5 && !answer.nrc && !answer.cached);
    assert(!memcmp(answer.bytes,"\x62\xf4\x0c\x0c\x80",5));
}
static void discovery(void)
{
    unsigned tester,engine;
    reset(GMTP);
    io.allowed=0;
    assert(mt_open(&tester,&engine)<0 && !io.opens);
    io.allowed=1;io.miss_tx=1;
    assert(mt_open(&tester,&engine)<0 && io.closes==1);
    start(STANDARD,0xfa); check_rpm();
    start(GMTP,0xf7); check_rpm();
    assert(mt_open(&tester,&engine)<0 && io.opens==2);
    mt_avoid_tester(0xf7);
    start(GMTP,0xfa); check_rpm();
    mt_avoid_tester(0xfa);
    start(GMTP,0xf2); check_rpm();
    mt_avoid_tester(0xf2);
    start(GMTP,0xf7); check_rpm();
    /* A single available tester can still recover after a transient. */
    mt_avoid_tester(0xfa);
    start(STANDARD,0xfa); check_rpm();
    start(GMTP,0xf7);
    start(F2_ONLY,0xf2);
    assert(io.reg==3);
    start(SECONDARY,0xf7);
    assert(!mt_query(0x13,&read_rpm,1,300,&answer));
    start(ROUTED,0xf7); check_rpm(); assert(io.active==0x47);
    blocked(OFF); blocked(MALFORMED); blocked(REVOKED); blocked(INVALID_ID);
    blocked(ABORT_RX); assert(io.opens==1 && !io.sends);
    blocked(ABORT_OPEN); assert(io.sends==1);
}
static void faults(void)
{
    start(GMTP,0xf7);
    io.fault=NOISE; check_rpm();
    io.fault=PENDING; check_rpm();
    io.fault=NEGATIVE;
    assert(mt_query(0x12,&read_rpm,1,300,&answer)==1 && answer.nrc==0x22 && answer.size==3);
    unsigned before=io.now;
    io.fault=SLOW;
    assert(mt_query(0x12,&read_rpm,1,300,&answer)==2 && !answer.size);
    assert(io.now-before==2001);
    unsigned ids=io.ids;
    io.fault=STALE;
    check_rpm(); assert(io.ids==ids+1);
    io.fault=ERROR;
    assert(mt_query(0x12,&read_rpm,1,300,&answer)<0 && answer.nrc==CFW_CAR_MOST);
    io.fault=STALE; check_rpm();
    io.fault=SILENT;
    assert(mt_query(0x12,&read_rpm,1,300,&answer)==2 && !answer.size);
    unsigned reads=io.reads;
    io.fault=BAD_ID;
    assert(mt_query(0x12,&read_rpm,1,300,&answer)==2 && io.reads==reads);
    io.fault=REFUSE_ID;
    assert(mt_query(0x12,&read_rpm,1,300,&answer)==2 && io.reads==reads);
    check_rpm();
    unsigned lost[]={LOSS,LOST_NETWORK,CORRUPT,OVERSIZE,DROP_LEASE,LOST_MOST};
    for (unsigned i=0;i<sizeof lost/sizeof *lost;i++) {
        io.fault=lost[i];
        assert(mt_query(0x12,&read_rpm,1,300,&answer)<0 && answer.nrc==CFW_CAR_LOST);
        assert(!io.rx && !io.tx && !answer.size);
        start(GMTP,0xf7); check_rpm();
    }
    io.fail_arm=1;
    assert(mt_query(0x12,&read_rpm,1,300,&answer)<0 && !io.rx);
    start(GMTP,0xf7); io.bad_ack=1;
    assert(mt_query(0x12,&read_rpm,1,300,&answer)<0 && !io.rx);
    start(GMTP,0xf7); io.allowed=0;
    assert(mt_query(0x12,&read_rpm,1,300,&answer)<0 && !io.rx && !io.reads);
}
#define STEP(s) {(const Byte *)(s),sizeof(s)-1}
static void jobs(void)
{
    const CfwCarStep kwp[]={STEP("\x2c\xf0\x04"),STEP("\x2c\xf0\x02\x01\x02\x58\x00\x01"),STEP("\x21\xf0")};
    const CfwCarStep uds[]={STEP("\x2c\x03\xf3\x03"),STEP("\x2c\x01\xf3\x03\x44\x02\x01\x02"),STEP("\x22\xf3\x03")};
    const CfwCarStep meter[]={STEP("\x21\x0a"),STEP("\x21\x21"),STEP("\x22\x20\x10"),STEP("\x22\xd1\x0d"),STEP("\x22\x17\x0c")};
    start(GMTP,0xf7);
    for (unsigned i=0;i<5;i++) assert(!mt_query(i==4 ? 0x63 : 0x60,meter+i,1,250,&answer));
    for (unsigned k=0;k<2;k++) {
        const CfwCarStep *s=k ? uds : kwp;
        io.fault=NEG_CLEAR;
        assert(!mt_query(0x12,s,3,250,&answer) && !answer.nrc && answer.size==4+k);
        io.fault=FAIL_DEFINE;
        unsigned read=io.reads;
        assert(mt_query(0x12,s,3,250,&answer)==1 && answer.nrc==0x31 && io.reads==read+2);
        io.fault=DROP_LEASE;
        read=io.reads;
        assert(mt_query(0x12,s,3,250,&answer)==-1 && !io.rx && io.reads==read+1);
        start(GMTP,0xf7);
    }
    io.fault=INVALID_UDS;
    assert(mt_query(0x12,uds,3,250,&answer)==2 && !answer.size && io.reads==1);
    start(GMTP,0xf7);
    const CfwCarStep bad[]={STEP("\x14\xff\xff"),STEP("\x2e\xf4\x0c"),STEP("\x2c\x04\xf3\x03"),STEP("\x21\xf0"),STEP("\x22\xf3\x03"),STEP("\x19\x02\x01"),STEP("\x31\x01\x02"),{0,3},{rpm,129}};
    for (unsigned i=0;i<sizeof bad/sizeof *bad;i++)
        assert(mt_query(0x12,bad+i,1,300,&answer)<0 && !answer.size && !answer.nrc);
    CfwCarStep malformed[]={kwp[0],kwp[1],uds[2]};
    assert(mt_query(0x12,malformed,3,200,&answer)<0);
    malformed[2]=kwp[2]; malformed[1]=(CfwCarStep)STEP("\x2c\xf0\x02\x01\x03\x58\x00\x01");
    assert(mt_query(0x12,malformed,3,200,&answer)<0);
    assert(mt_query(0x12,kwp,2,200,&answer)<0);
    assert(mt_query(0x12,uds,4,200,&answer)<0);
    assert(mt_query(0x12,uds,3,0,&answer)<0);
    assert(mt_query(0x12,uds,3,2001,&answer)<0);
    assert(mt_query(0x12,0,1,300,&answer)<0);
    assert(mt_query(0x12,uds,1,300,0)<0);
    assert(mt_query(0xdf,&read_rpm,1,200,&answer)<0);
    assert(mt_query(0x60,&read_rpm,1,200,&answer)<0);
    assert(!io.reads);
}
#ifndef MTP_SIM
static void profiles(void)
{
    unsigned total=0;
    for (unsigned i=0;i<sizeof engines/sizeof *engines;i++) {
        const EngineDef *e=engines+i;
        N57Profile p;
        assert(n57_profile_builtin(e->definition,&p)==0);
        profile=e;
        kwp_size=i%2 ? 31 : 60;
        start(e->address==0x12 ? GMTP : SECONDARY,0xf7);
        const CfwCarStep ident[]={STEP("\x22\xf1\x50"),STEP("\x1a\x80")};
        assert(!mt_query(e->address,ident+e->kwp,1,450,&answer));
        N57Response res={.size=answer.size};
        assert(res.size==(e->kwp ? kwp_size : 6));
        memcpy(res.bytes,answer.bytes,res.size);
        assert(engine_lookup(&res,e->address)==e);
        for (unsigned j=0;j<p.job_count;j++) {
            const N57Job *job=p.jobs+j;
            CfwCarStep step[3];
            for (unsigned k=0;k<=job->step_count;k++) {
                const N57Step *q=k==job->step_count ? &job->read : job->steps+k;
                step[k]=(CfwCarStep){q->request,q->size};
            }
            assert(!mt_query(e->address,step,job->step_count+1,300,&answer));
            assert(!memcmp(answer.bytes,job->read.prefix,job->read.prefix_size));
            total++;
        }
    }
    profile=0;
    printf("Transport accepted all %u measurement jobs across %zu engine identity rows.\n",
           total,sizeof engines/sizeof *engines);
}
#endif
int main(void)
{
    discovery(); faults(); jobs();
#ifndef MTP_SIM
    profiles();
#endif
    reset(GMTP);
    unsigned tester,engine;
    assert(!mt_open(&tester,&engine)); io.fail_close=1;
    mt_close();
    assert(mt_quarantined() && io.closes==io.opens && mt_open(&tester,&engine)<0);
    return 0;
}
