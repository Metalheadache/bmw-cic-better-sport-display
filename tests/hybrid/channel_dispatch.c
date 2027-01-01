/* Include the patched stock translation unit, using only the target branch.
 * The simulated clock and QNX IPC are the only active transports. */
#include <errno.h>
#include <stdlib.h>
#include <sys/socket.h>
#include <time.h>
#include <unistd.h>
#define CHANNEL_DISPATCH 1
#include "channel.c"
static int virtual_time(clockid_t id, struct timespec *t) {
    assert(!io.timeout && id==CLOCK_MONOTONIC);
    t->tv_sec=io.now/1000;
    t->tv_nsec=(io.now%1000)*1000000;
    return 0;
}
static int unexpected_socket(int family, int type, int protocol) {
    (void)family; (void)type; (void)protocol;
    abort();
}
static int unexpected_close(int fd) {
    (void)fd;
    abort(); /* The logical socket marker must never close stdin. */
}
#define socket unexpected_socket
#define close unexpected_close
#define clock_gettime virtual_time
#include "src/diag/moip.c"

/* While stopped inside each mocked native OS call, fast-forward the
 * observer's clock. The daemon must be able to inspect an armed guard
 * without taking a mutex that the worker holds across that call. */
static void check_guard(void) {
    unsigned saved=io.now;
    assert(!pthread_mutex_trylock(&gate));
    assert(!pthread_mutex_unlock(&gate));
    assert(!hybrid_stalled());
    io.now+=10000;
    assert(hybrid_stalled());
    io.now=saved;
}
static void guard_lifecycle(void) {
    io.now=0xffffff00u;
    CHECK(!hybrid_stalled());
    hybrid_begin(io.now+500);
    io.now+=3499;
    CHECK(!hybrid_stalled());
    io.now++;
    CHECK(hybrid_stalled());
    CHECK(hybrid_end(-1)==-1 && !hybrid_stalled());
    hybrid_begin(io.now+1);
    CHECK(hybrid_end(7)==7);
    io.now+=5000;
    CHECK(!hybrid_stalled());
}

enum Scenario { NORMAL, UNKNOWN_INDEX, NEGATIVES, MALFORMED, REMOVED, OFFLINE, F2_ONLY };
static enum Scenario scenario;
static unsigned beats, tester, registrations, id_tries;
static void response(unsigned n, unsigned type) {
    assert(!io.bytes && n<=CAP);
    io.bytes=n;
    memset(io.reply,0,n);
    io.reply[0]=(Byte)(n>>8);
    io.reply[1]=(Byte)n;
    io.reply[2]=(Byte)(type>>8);
    io.reply[3]=(Byte)type;
}
/* A full MOIP registry arrives as 0A01 or as an 0A00 change 4.
 * A malformed change 0/1 must not evict a valid tester. */
static int registry(CicFwMoip *m, int change, Byte model) {
    CicFwMoipEvent ev;
    unsigned off=change<0 ? 12 : 13;
    response(off+4,0x02db);
    io.reply[6]=2;
    io.reply[8]=10;
    io.reply[9]=(Byte)(change<0);
    io.reply[10]=12;
    if (change>=0) io.reply[12]=(Byte)change;
    io.reply[off+1]=0x47;
    io.reply[off+2]=6;
    io.reply[off+3]=model;
    return native_event(m,&ev,io.now+250);
}
static void registry_changes(void) {
    CicFwMoip m={.sock=0,.network=1,.tester=0xf7};
    memset(&io,0,sizeof io);
    memset(&native,0,sizeof native);
    hybrid_begin(250);
    CHECK(!hybrid_end(channel_open(0,250)));
    native.owner=&m;
    CHECK(registry(&m,-1,0xf7)==1 && m.snapshot);
    m.registered=1;
    CHECK(registry(&m,0,0xf7)==1);
    CHECK(registry(&m,1,0xf7)==1);
    CHECK(registry(&m,3,0xf2)==1 && m.models[30]==0x84);
    CHECK(registry(&m,2,0xf2)==1 && m.models[30]==0x80);
    CHECK(registry(&m,4,0xf2)==-1 && m.models[30]==4 && !native.devices[0]);
    cicfw_moip_close(&m);
    CHECK(io.closed==2 && !native.owner && !hybrid_stalled());
}
static void diag(unsigned target, unsigned n) {
    response(n+14,0x0200);
    io.reply[6]=6;
    io.reply[7]=(Byte)tester;
    io.reply[9]=0x50;
    io.reply[10]=0x0c;
    io.reply[12]=(Byte)target;
    io.reply[13]=(Byte)tester;
}
static void sent(const unsigned char *q, unsigned n) {
    static const Byte offer[]={0,8,6,0xdb,0,1,0,2}, ready[]={0,4,1,9};
    Byte *b=io.reply;
    if (n==8 && !memcmp(q,offer,n)) return;
    if (n==4 && !memcmp(q,ready,n)) {
        response(4,0x0500);
    } else if (n==4 && !memcmp(q,heartbeat,n)) {
        beats++;
        response(424,0x0701);
        b[5]=scenario==MALFORMED ? 105 : 104;
        b[422]=6; b[423]=0xf7;
        if (scenario==F2_ONLY) {
            b[418]=6; b[419]=0xfa;
            b[414]=6; b[415]=0xf2;
        }
    } else if (n==8) {
        static const Byte reg[]={0,8,1,0,5,6};
        assert(!memcmp(q,reg,sizeof reg) && q[7]==0xdb);
        tester=q[6];
        registrations++;
        if (scenario==REMOVED) {
            response(12,0x0701);
            b[7]=1; b[10]=6; b[11]=(Byte)tester;
        } else if (scenario==OFFLINE) response(4,0x0a00);
    } else {
        assert((n==16 || n==17) && q[1]==n && q[2]==2 && q[3]==0xdb);
        assert(q[6]==6 && q[7]==tester && q[9]==0x50 && q[11]==1 && q[12]==tester);
        if (n==17 && q[14]==0x22 && q[15]==0xf4 && q[16]==0x0c) {
            diag(q[13],5);
            b[14]=0x62; b[15]=0xf4; b[16]=0x0c; b[17]=12; b[18]=128;
#ifdef HYBRID_SOAK
            b[17]=(Byte)(expected*4u>>8); b[18]=(Byte)(expected*4u);
#endif
            return;
        }
        id_tries++;
        if (scenario==F2_ONLY && tester!=0xf2) return;
        if (scenario==NEGATIVES) {
            diag(q[13],3);
            b[14]=0x7f; b[15]=q[14]; b[16]=0x31;
        } else if (n==16) {
            assert(q[14]==0x1a && q[15]==0x80);
            diag(q[13],31);
            b[14]=0x5a; b[15]=0x80;
            b[24]=scenario==UNKNOWN_INDEX?255:0;
            b[25]=scenario==UNKNOWN_INDEX?255:1;
            b[26]=0x5a; b[27]=0x4a; b[32]=8;
        } else {
            assert(q[14]==0x22 && q[15]==0xf1 && q[16]==0x50);
            diag(q[13],6);
            b[14]=0x62; b[15]=0xf1; b[16]=0x50; b[17]=15; b[18]=24; b[19]=16;
        }
    }
}
static void exercise(enum Scenario which, int expect_success) {
    CicFwMoip m={.sock=-1}, other={.sock=-1};
    CicFwDiagFrame f;
    unsigned identified=0, spare=0;
    const Byte rpm[]={0x22,0xf4,0x0c};
    const Byte invalid[]={0x00};
    memset(&io,0,sizeof io);
    io.now=0xfffffff0u;
    scenario=which;
    beats=tester=registrations=id_tries=0;
    int rc=hybrid_native_open(&m,0,0,&identified);
    CHECK(beats && io.arms==io.sends+io.receives && !io.timeout);
    if (expect_success) {
        CHECK(!rc && identified==0x12 && m.registered && m.tester==tester);
        CHECK(hybrid_native_open(&other,0,0,&spare)==-1 && io.rx && io.tx);
        CHECK(cicfw_moip_send(&m,0x12,tester,invalid,sizeof invalid,io.now+30)==-1);
        CHECK(!cicfw_moip_send(&m,0x12,tester,rpm,sizeof rpm,io.now+30));
        CHECK(cicfw_moip_receive(&m,&f,io.now+30)==1);
        CHECK(f.source==0x12 && f.target==tester && f.size==5 && f.bytes[0]==0x62);
        CHECK(f.bytes[1]==0xf4 && f.bytes[2]==0x0c && 256*f.bytes[3]+f.bytes[4]==3200);
        CHECK(!cicfw_moip_receive(&m,&f,io.now+30));
        cicfw_moip_close(&m);
    } else CHECK(rc==-1 && !identified);
    CHECK(!io.rx && !io.tx && io.closed==io.acquired && m.sock==-1 && !m.registered);
    cicfw_moip_close(&m);
    CHECK(io.closed==io.acquired);
    io.now+=10000;
    CHECK(!hybrid_stalled());
}
int main(void) {
    guard_lifecycle();
    registry_changes();
    exercise(NORMAL,1);
    CHECK(id_tries==1 && registrations==1);
    exercise(UNKNOWN_INDEX,1);
    CHECK(id_tries==2);
    exercise(NEGATIVES,0);
    CHECK(id_tries>=2);
    exercise(MALFORMED,0);
    CHECK(!registrations && !id_tries);
    exercise(REMOVED,0);
    CHECK(registrations && !id_tries);
    exercise(OFFLINE,0);
    CHECK(registrations && !id_tries);
    exercise(F2_ONLY,1);
    CHECK(tester==0xf2 && registrations>=2);
    printf("%u patched CFW dispatcher checks passed through mocked QNX IPC.\n",tests);
    return 0;
}
