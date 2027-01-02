/* Standalone Sport Display diagnostic reader. See hybrid/NOTICE.md.
 * Adapter derived from CFW 0.12.7 src/diag/moip.c and src/diag/diagd.c.
 * Reuse the native framing, registry, tester discovery and Neutrino IPC
 * implementation. No listener, shared daemon replacement or arbitrary RPC. */
#include "transport.h"
#include "../app/live/n57/diag.h"
#include <string.h>

#define SPORT_MTP_COMPANION 1
#ifdef HYBRID_TEST
#error The companion must use QNX IPC
#endif

/* Neutrino 6.3 SH-4 ABI, as in the freestanding probe. */
extern int name_open(const char *, int);
extern int name_close(int);
extern int TimerTimeout(int, int, const void *, const unsigned long long *, unsigned long long *);
extern int MsgSend_r(int, const void *, unsigned, void *, unsigned);
#undef CLOCK_MONOTONIC
#undef ETIMEDOUT
#define CLOCK_MONOTONIC 2
#define ETIMEDOUT 260
#define _NTO_TIMEOUT_SEND (1<<4)
#define _NTO_TIMEOUT_REPLY (1<<6)

typedef unsigned char Byte;
typedef uint32_t cicfw_u32;
typedef N57DiagFrame CicFwDiagFrame;
enum { CICFW_MOIP_EV_DIAG=1, CICFW_MOIP_EV_ERROR };
typedef struct { int type, a, b; CicFwDiagFrame frame; } CicFwMoipEvent;
/* Internal native session fields only. No CFW ABI or socket state. */
typedef struct {
    int sock, network, snapshot, registered, gateway, listed;
    unsigned tester, most_error, most_info;
    Byte models[32];
} CicFwMoip;

static CicFwMoip session={.sock=-1};
static Byte protocol[256], late[256];
static uint32_t open_limit;
static int opening;
static unsigned avoid_once;
static uint32_t cicfw_clock_ms(void) { return cfw_time_ms(); }
static long left_ms(uint32_t deadline)
{
    uint32_t now=cfw_time_ms();
    int32_t left=(int32_t)(deadline-now);
    if (opening && (int32_t)(open_limit-now)<left) left=(int32_t)(open_limit-now);
    return left;
}

/* Called only for 06/<our tester>, function 0050, by native_event.
 * Refuse oversized replies instead of allowing an apparent prefix match. */
static int cicfw_moip_parse(const Byte *b, unsigned n, unsigned tester, CicFwMoipEvent *ev)
{
    /* Byte 11 is a transport flag, not an address. native_event has
     * already removed asynchronous close notices (12). */
    if (n<12 || b[7]!=tester) return -1;
    if (b[10]==0x0c || b[10]==0x0d) {
        if (n<15 || n-14>sizeof ev->frame.bytes) return -1;
        ev->type=CICFW_MOIP_EV_DIAG;
        ev->frame.source=b[12];
        ev->frame.target=b[13];
        ev->frame.size=n-14;
        memcpy(ev->frame.bytes,b+14,n-14);
    } else if (b[10]==0x0f || b[10]==0x09) {
        unsigned off=b[10]==0x0f ? 12 : 14;
        if (n<off+1) return -1;
        ev->type=CICFW_MOIP_EV_ERROR;
        ev->a=b[off];
        ev->b=n>off+1 ? b[off+1] : 0;
    }
    return 0;
}

static int cicfw_moip_send(CicFwMoip *,unsigned,unsigned,const Byte *,unsigned,uint32_t);
static int cicfw_moip_receive(CicFwMoip *,CicFwDiagFrame *,uint32_t);
static void cicfw_moip_close(CicFwMoip *);
#include "../hybrid/native.inc"

static void cicfw_moip_close(CicFwMoip *m)
{
    if (native.owner==m) {
        channel_close();
        memset(&native,0,sizeof native);
    }
    memset(m,0,sizeof *m);
    m->sock=-1;
    memset(protocol,0,sizeof protocol);
    memset(late,0,sizeof late);
}

static int cicfw_moip_send(CicFwMoip *m,unsigned ecu,unsigned tester,const Byte *q,
                           unsigned n,uint32_t deadline)
{
    if (m!=native.owner || !m->registered || m->network!=1 || m->tester!=tester ||
        !q || !n || n>N57_REQUEST_BYTES || left_ms(deadline)<=0) return -1;
    Byte b[14+N57_REQUEST_BYTES]={0,(Byte)(14+n),2,0xdb,0,0,6,(Byte)tester,
                                  0,0x50,0,0,(Byte)tester,(Byte)ecu};
    m->most_error=m->most_info=0;
    memcpy(b+14,q,n);
    return native_tx(b,14+n,deadline);
}

static int cicfw_moip_receive(CicFwMoip *m,CicFwDiagFrame *f,uint32_t deadline)
{
    for (unsigned i=0;i<256;i++) {
        CicFwMoipEvent ev;
        int r=native_event(m,&ev,deadline);
        if (r<0 || m->network!=1 || !mt_allowed()) break;
        if (!r) return 0;
        if (ev.type==CICFW_MOIP_EV_ERROR) {
            /* Reply heading back to the gateway, as handled by stock CFW. */
            if (ev.a==4 && ev.b==0x0c) continue;
            return -1;
        }
        if (ev.type==CICFW_MOIP_EV_DIAG) { memcpy(f,&ev.frame,sizeof *f); return 1; }
    }
    /* A preceding gateway 04/0C must not mask lease expiry, channel
     * damage, network loss, deregistration or a flood of invalid traffic. */
    m->most_error=m->most_info=0;
    return -1;
}

int mt_quarantined(void) { return channel_fault; }
void mt_close(void) { cicfw_moip_close(&session); }

void mt_avoid_tester(unsigned previous) { avoid_once=previous; }

int mt_open(unsigned *tester,unsigned *engine)
{
    if (!tester || !engine) return -1;
    *tester=*engine=0;
    if (native.owner || !mt_allowed()) return -1;
    opening=1;
    open_limit=cfw_time_ms()+18000u;
    int rc=hybrid_native_open(&session,0,avoid_once,engine);
    avoid_once=0;
    opening=0;
    if (rc || !mt_allowed()) {
        mt_close();
        *engine=0;
        return -1;
    }
    *tester=session.tester;
    return 0;
}

static int identity(const Byte *q,unsigned n)
{
    if (n==2 && q[0]==0x1a && q[1]==0x80) return 1;
    return n==3 && !memcmp(q,"\x22\xf1\x50",3) ? 2 : 0;
}

/* Whole-job validation before the first IPC send. A volatile measurement
 * block must be cleared, defined and read as one job. No stand-alone block
 * manipulation, DTC access, arbitrary commands or functional broadcasts. */
static int permitted(unsigned ecu,const CfwCarStep *steps,unsigned count)
{
    if (!steps || !count || count>CFW_CAR_STEPS_MAX) return 0;
    for (unsigned i=0;i<count;i++)
        if (!steps[i].bytes || steps[i].size<2 || steps[i].size>N57_REQUEST_BYTES) return 0;
    const Byte *q=steps[0].bytes;
    unsigned n=steps[0].size;
    if (ecu==0x60)
        return count==1 && ((n==2 && q[0]==0x21 && (q[1]==0x0a || q[1]==0x21)) ||
               (n==3 && q[0]==0x22 && (be16(q+1)==0xd10d || be16(q+1)==0x2010)));
    if (ecu==0x63) return count==1 && n==3 && !memcmp(q,"\x22\x17\x0c",3);
    if (ecu!=0x12 && ecu!=0x13) return 0;
    if (count==1)
        return identity(q,n) || (n==3 && q[0]==0x22 && q[1]!=0xf2 && q[1]!=0xf3) ||
               (n<=34 && q[0]==0x2c && q[1]==0x10 &&
                n57_request_allowed(q,n,(const Byte *)"\x6c\x10",2));
    if (count!=3) return 0;
    const Byte *d=steps[1].bytes,*r=steps[2].bytes;
    unsigned size=steps[1].size;
    if (n==3 && !memcmp(q,"\x2c\xf0\x04",3))
        return size>=8 && steps[2].size==2 && !memcmp(r,"\x21\xf0",2) &&
               !memcmp(d,"\x2c\xf0",2) && n57_request_allowed(d,size,(const Byte *)"\x6c\xf0",2);
    return n==4 && !memcmp(q,"\x2c\x03\xf3\x03",4) && size>=8 &&
           steps[2].size==3 && !memcmp(r,"\x22\xf3\x03",3) &&
           !memcmp(d,"\x2c\x01\xf3\x03",4) &&
           n57_request_allowed(d,size,(const Byte *)"\x6c\x01\xf3\x03",4);
}

/* UDS dynamic replies include the DID. A KWP clear or definition may
 * return just 6C F0, or echo its mode and offset. */
static int echoes(const Byte *q,unsigned n,const CicFwDiagFrame *f)
{
    unsigned k=q[0]==0x22 ? 3 : q[0]==0x2c && q[1]!=0x10 && q[1]!=0xf0 ? 4 : 2;
    if (q[0]==0x2c && q[1]==0xf0 && f->size>2)
        k=f->size<n ? f->size : n;
    return f->size>=k && f->bytes[0]==q[0]+0x40 && !memcmp(f->bytes+1,q+1,k-1);
}

static int lost(CfwCarReply *out)
{
    mt_close();
    out->nrc=CFW_CAR_LOST;
    out->size=0;
    return -1;
}

static int exchange(unsigned ecu,const Byte *q,unsigned n,unsigned timeout,CfwCarReply *out)
{
    CicFwMoip *m=&session;
    int ident=identity(q,n);
    /* An old request which is still unanswered can share service 22
     * with a UDS barrier. A 7F 22 alone cannot say which one replied. */
    int ambiguous=ident && late[ecu]==q[0], refused=0;
    memset(out,0,sizeof *out);
    if (cicfw_moip_send(m,ecu,m->tester,q,n,cfw_time_ms()+500u)) return lost(out);
    uint32_t start=cfw_time_ms(), deadline=start+timeout;
    for (unsigned i=0;i<128;i++) {
        CicFwDiagFrame f;
        int rc=cicfw_moip_receive(m,&f,deadline);
        if (rc<0 && !m->most_error) return lost(out);
        if (rc<=0) break;
        if (f.source!=ecu || f.target!=m->tester) continue;
        const Byte *p=f.bytes;
        if (f.size==3 && p[0]==0x7f && p[1]==q[0]) {
            if (p[2]==0x78) { deadline=start+2000u; continue; }
            if (!p[2]) continue;
            if (ambiguous) { refused=1; continue; }
            out->nrc=p[2];
        } else {
            if (!echoes(q,n,&f)) continue;
            if ((ident==1 && f.size<14) || (ident==2 && f.size!=6)) continue;
            if (!ident && (q[0]!=0x2c || q[1]==0x10) &&
                f.size<=(q[0]==0x22 ? 3u : 2u)) continue;
        }
        if (!mt_allowed()) return lost(out);
        if (ident) {
            late[ecu]=0;
            if (!out->nrc) protocol[ecu]=(Byte)ident;
        }
        memcpy(out->bytes,p,f.size);
        out->size=f.size;
        return out->nrc ? 1 : 0;
    }
    /* A single ambiguous refusal does not release the barrier. On the
     * next attempt, a controller without ID support can settle with a
     * second refusal. A missed barrier preserves the old service. */
    if (!ident || !late[ecu] || refused) late[ecu]=ident ? 1 : q[0];
    if (!mt_allowed()) return lost(out);
    if (!m->most_error) return 2;
    out->nrc=CFW_CAR_MOST;
    return -1;
}

int mt_query(unsigned ecu,const CfwCarStep *steps,unsigned count,unsigned timeout,CfwCarReply *out)
{
    if (!out) return -1;
    memset(out,0,sizeof *out);
    if (!timeout || timeout>2000 || !permitted(ecu,steps,count)) return -1;
    if (!session.registered || !mt_allowed()) return lost(out);
    /* As in CFW, the ordered identity reply flushes late readings. No
     * measurements are sent until the old response queue is drained. */
    if (late[ecu] && !identity(steps[0].bytes,steps[0].size)) {
        static const Byte ask[][3]={{0x1a,0x80,0},{0x22,0xf1,0x50}};
        const Byte *q=steps[0].bytes;
        unsigned kwp=q[0]==0x21 || (q[0]==0x2c && (q[1]==0x10 || q[1]==0xf0));
        unsigned k=protocol[ecu] ? protocol[ecu]-1u : !kwp;
        CfwCarReply sync={0};
        int rc=exchange(ecu,ask[k],2+k,timeout,&sync);
        if (rc!=0 && rc!=1) { out->nrc=sync.nrc; return rc; }
    }
    for (unsigned i=0;i<count;i++) {
        int rc=exchange(ecu,steps[i].bytes,steps[i].size,timeout,out);
        /* A clear of a block which did not exist can be refused. */
        if (rc==1 && count==3 && !i) continue;
        if (rc) return rc;
    }
    return 0;
}
