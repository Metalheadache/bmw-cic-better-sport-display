/* Exercise the target IPC branch. HYBRID_TEST selects a different transport.
 * The optional patched CFW test includes this harness for native dispatch. */
#include <assert.h>
#include <stdio.h>
#include <string.h>
#ifdef HYBRID_TEST
#error Target channel coverage requires HYBRID_TEST to be undefined
#endif
#define HYBRID_CHANNEL_TEST 1
#define _NTO_TIMEOUT_SEND 0x10
#define _NTO_TIMEOUT_REPLY 0x40
#ifdef ETIMEDOUT
#undef ETIMEDOUT
#endif
#define ETIMEDOUT 260
#ifndef CLOCK_MONOTONIC
#define CLOCK_MONOTONIC 2
#endif

#ifdef CHANNEL_DISPATCH
static void check_guard(void);
#else
#define check_guard() ((void)0)
#endif
enum { RX=0, TX=43, CAP=4096 };
static struct {
    unsigned now, rx_delay, tx_delay, cost, timeout;
    unsigned opens, acquired, closed, arms, sends, receives;
    int rx, tx, miss_rx, miss_tx, close_rx, close_tx;
    int fail_arm, status, bad_ack;
    unsigned char reply[CAP];
    unsigned bytes;
} io;
static int name_open(const char *name, int flags) {
    assert(!io.timeout && !flags && !io.tx);
    check_guard();
    io.opens++;
    if (!strcmp(name,"mtp03-out")) {
        assert(!io.rx);
        io.now+=io.rx_delay;
        if (io.miss_rx) return -1;
        io.rx=1;
        io.acquired++;
        return RX; /* A zero handle is valid. */
    }
    assert(!strcmp(name,"mtp03-in") && io.rx);
    io.now+=io.tx_delay;
    if (io.miss_tx) return -1;
    io.tx=1;
    io.acquired++;
    return TX;
}
static int name_close(int fd) {
    assert(!io.timeout);
    check_guard();
    io.closed++;
    if (fd==RX) {
        assert(io.rx);
        io.rx=0;
        return io.close_rx ? -1 : 0;
    }
    assert(fd==TX && io.tx);
    io.tx=0;
    return io.close_tx ? -1 : 0;
}
static int TimerTimeout(int clockid, int flags, const void *event,
                        const unsigned long long *ns, unsigned long long *old) {
    assert(!io.timeout && !event && !old && clockid==CLOCK_MONOTONIC);
    assert(flags==0x50 && ns && *ns>0 && !(*ns%1000000));
    io.arms++;
    if (io.fail_arm) return -1;
    io.timeout=(unsigned)(*ns/1000000);
    return 0x40; /* Previously armed flags, a successful nonzero result. */
}
static unsigned budget;
static unsigned char heartbeat[]={0,4,5,1};
static void sent(const unsigned char *request, unsigned n);
static int MsgSend_r(int fd, const void *request, unsigned n, void *reply, unsigned cap) {
    unsigned timeout=io.timeout;
    assert(io.rx && io.tx && timeout && (!budget || timeout==budget));
    io.timeout=0;
    check_guard();
    io.now+=io.cost;
    if (fd==TX) {
        unsigned ack=io.bad_ack ? n-1 : n;
        assert(timeout<=500 && cap==sizeof ack);
        memcpy(reply,&ack,sizeof ack);
        io.sends++;
        sent(request,n);
    } else {
        const unsigned char *p=reply;
        assert(fd==RX && n==sizeof cap && *(const unsigned *)request==cap);
        for (unsigned i=0;i<cap;i++) assert(!p[i]);
        io.receives++;
        if (!io.bytes && !io.status) {
            io.now+=timeout;
            return -ETIMEDOUT;
        }
        assert(io.bytes<=cap);
        memcpy(reply,io.reply,io.bytes);
        io.bytes=0;
    }
    return io.status; /* Reply status is independent of transferred length. */
}
static unsigned tests;
#define CHECK(x) do { assert(x); tests++; } while (0)
#ifndef CHANNEL_DISPATCH
typedef unsigned char Byte;
typedef unsigned cicfw_u32;
static long left_ms(cicfw_u32 deadline) {
    assert(!io.timeout); /* Arming and MsgSend_r must be adjacent. */
    return (long)(int)(deadline-io.now);
}
#include "../../hybrid/channel.inc"
static void sent(const unsigned char *b, unsigned n) {
    assert(n==sizeof heartbeat && !memcmp(b,heartbeat,n));
}
static void reset(void) {
    channel_close();
    assert(!io.rx && !io.tx && !io.timeout && io.acquired==io.closed);
    channel_fault=0; /* Begin a new simulated service process. */
    memset(&io,0,sizeof io);
    io.now=1000;
    budget=0;
}
static void handles(void) {
    unsigned char b[4];
    reset();
    CHECK(channel_open(0,io.now)==-1 && !io.opens);
    CHECK(channel_open(1,io.now-1)==-1 && !io.opens);
    CHECK(channel_send(heartbeat,4,io.now+1)==-1 && !io.arms);
    CHECK(channel_recv(b,sizeof b,io.now+1)==-1 && !io.arms);
    io.miss_rx=1;
    CHECK(channel_open(0,io.now+2)==-1 && io.opens==1 && !io.closed);
    io.miss_rx=0;
    io.miss_tx=1;
    CHECK(channel_open(0,io.now+2)==-1 && io.closed==1 && !io.rx);
    io.miss_tx=0;
    CHECK(!channel_open(0,io.now+2) && io.rx && io.tx);
    CHECK(channel_open(1,io.now+2)==-1 && io.opens==5);
    channel_close();
    channel_close();
    CHECK(io.closed==3 && !io.rx && !io.tx);
    reset();
    io.rx_delay=10;
    CHECK(channel_open(0,io.now+10)==-1 && io.opens==1 && io.closed==1);
    io.tx_delay=2;
    CHECK(channel_open(0,io.now+11)==-1 && io.opens==3 && io.closed==3);
    CHECK(!channel_open(0,io.now+13));
    for (unsigned i=0;i<3;i++) {
        reset();
        io.close_rx=i!=1;
        io.close_tx=i==1;
        io.miss_tx=i==2;
        CHECK(channel_open(0,io.now+1)==(i==2?-1:0));
        channel_close();
        CHECK(channel_fault && io.closed==(i==2?1u:2u));
        CHECK(channel_open(0,io.now+1)==-1 && io.opens==2);
    }
}
static void transmit(void) {
    reset();
    io.now=0xfffffff0u;
    CHECK(!channel_open(10200,io.now+30));
    CHECK(channel_send(heartbeat,4,io.now)==-1 && !io.arms);
    io.fail_arm=1;
    CHECK(channel_send(heartbeat,4,io.now+900)==-1 && !io.sends && io.arms==1);
    io.fail_arm=0;
    budget=500;
    CHECK(!channel_send(heartbeat,4,io.now+2000));
    budget=32;
    io.cost=31;
    CHECK(!channel_send(heartbeat,4,io.now+32) && io.now==15);
    io.cost=32;
    CHECK(channel_send(heartbeat,4,io.now+32)==-1);
    io.cost=0;
    io.bad_ack=1;
    CHECK(channel_send(heartbeat,4,io.now+32)==-1);
    io.bad_ack=0;
    io.status=-ETIMEDOUT;
    CHECK(channel_send(heartbeat,4,io.now+32)==-1);
    io.status=-5;
    CHECK(channel_send(heartbeat,4,io.now+32)==-1);
    io.status=7;
    budget=1;
    CHECK(!channel_send(heartbeat,4,io.now+1));
    CHECK(io.arms==io.sends+1 && io.sends==7 && !io.timeout);
}
static void receive_frames(void) {
    static const unsigned lengths[]={0,1,2,3,4,255,256,424,4095,4096,4097,65535};
    Byte frame[CAP];
    reset();
    CHECK(!channel_open(0,io.now+2));
    CHECK(channel_recv(NULL,CAP,io.now+10)==-1 && !io.arms);
    CHECK(channel_recv(frame,3,io.now+10)==-1 && !io.arms);
    CHECK(channel_recv(frame,CAP,io.now)==0 && !io.arms);
    io.fail_arm=1;
    CHECK(channel_recv(frame,CAP,io.now+50)==-1 && io.arms==1 && !io.receives);
    io.fail_arm=0;
    io.now=0xfffffff0u;
    budget=32;
    CHECK(!channel_recv(frame,CAP,io.now+32) && io.now==16);
    io.status=-ETIMEDOUT;
    CHECK(!channel_recv(frame,CAP,io.now+32));
    io.status=-3;
    CHECK(channel_recv(frame,CAP,io.now+32)==-1);
    budget=7000; /* More than 2^32 ns. */
    for (unsigned i=0;i<sizeof lengths/sizeof lengths[0];i++) {
        unsigned n=lengths[i];
        io.reply[0]=(Byte)(n>>8);
        io.reply[1]=(Byte)n;
        io.bytes=n>CAP ? 4 : n<4 ? 4 : n;
        io.status=(i&1)?7:0;
        memset(frame,0xa5,sizeof frame);
        CHECK(channel_recv(frame,CAP,io.now+7000)==(n>=4 && n<=CAP?(int)n:-1));
    }
    io.reply[0]=0;
    io.reply[1]=4;
    budget=20;
    for (io.cost=19;io.cost<=21;io.cost++) {
        io.bytes=4;
        CHECK(channel_recv(frame,CAP,io.now+20)==(io.cost<20 ? 4 : 0));
    }
    CHECK(io.arms==io.receives+1 && !io.timeout);
}
int main(void) {
    handles();
    transmit();
    receive_frames();
    reset();
    printf("%u native QNX channel checks passed with mocked IPC.\n",tests);
    return 0;
}
#endif
