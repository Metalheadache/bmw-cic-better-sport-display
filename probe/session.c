/* Native channel protocol and response layouts adapted from BMW CIC Sport
 * Data (see NOTICE.md and licenses/Sport-Data.txt). No external PID input.
 * The probe never starts a diagnostic session on TCP, defines a measurement
 * block, addresses a group, requests a VIN or writes to a controller. */
#include "mtp.h"

typedef enum { HELLO, SETTLE, KWP_ID, UDS_ID, PACKED, STANDARD } Phase;
typedef enum { WAIT, ACCEPTED, REJECTED, FAILED, EXPIRED } Step;
enum { GMTP=1, MOIP=2 };
static const Byte testers[] = {0xf7, 0xfa, 0xf4, 0xf0, 0xf2};
typedef struct {
    Report *r;
    Tick end;
    unsigned listed, online, seen, frames;
    unsigned local, real, destination, device[sizeof testers];
    enum { GENERIC, BOSCH, SIEMENS } layout;
    Byte frame[CAPACITY];
} Session;

static unsigned be(const Byte *b) { return b[0]*256u+b[1]; }
static Step fail(Session *s, Result error) {
    s->r->result=error;
    return FAILED;
}

static int remaining(Session *s, Tick until) {
    Tick now;
    if (!io_clock(&now)) { fail(s,CLOCK_ERROR); return -1; }
    int total=(int)(s->end-now), part=(int)(until-now);
    if (total<=0) { fail(s,LIMIT); return -1; }
    if (part<=0) return 0;
    return part<total ? part : total;
}

static int send_frame(Session *s, const Byte *data, Tick until) {
    int left=remaining(s,until);
    if (left<0) return 0;
    if (!left || !io_send(data,be(data),left>500 ? 500u : (unsigned)left)) {
        fail(s,IO_ERROR);
        return 0;
    }
    return 1;
}

static void entries(Session *s, const Byte *p, unsigned count, unsigned add) {
    for (unsigned i=0;i<count;i++,p+=4) {
        if (p[2]!=6) continue;
        for (unsigned k=0;k<sizeof testers;k++) if (p[3]==testers[k]) {
            if (add) {
                s->listed |= 1u<<k;
                s->device[k]=be(p);
            } else if (!s->device[k] || s->device[k]==be(p)) {
                s->listed &= ~(1u<<k);
                s->device[k]=0;
            }
        }
    }
}

/* No assumption about which generation of framing the channel carries. */
static Step control(Session *s, unsigned n, Tick until) {
    Byte *b=s->frame;
    Report *r=s->r;
    if (b[2]==6) {
        if (n!=8 || b[3]!=0xdb || be(b+4)!=1) return fail(s,INVALID);
    } else if (n==6 && b[3]==0xdb && (b[2]==4 || b[2]==11)) {
        if (b[2]==4) s->local=be(b+4);
        else s->real=be(b+4);
    } else if (b[2]==5 && b[3]==0 && n==4) {
        static const Byte beat[]={0,4,5,1};
        if (!send_frame(s,beat,until)) return FAILED;
        r->beats++;
    } else if (n==4 && (b[2]==10 || b[2]==3)) {
        if (b[2]==10 ? b[3]==0 : (b[3]==5 || b[3]==2)) return fail(s,OFFLINE);
        if (b[2]==10 ? b[3]==1 : b[3]==4) s->online=1;
    } else if (b[2]==7 && b[3]==1) {
        if (n<8 || r->protocol==MOIP) return fail(s,INVALID);
        unsigned add=be(b+4), del=be(b+6);
        if (8+4*(add+del)!=n) return fail(s,INVALID);
        r->protocol=GMTP;
        entries(s,b+8,add,1);
        entries(s,b+8+4*add,del,0);
        /* Native GMTP can deliver the initial registry without a status. */
        s->online=s->seen=1;
    } else if (b[2]==2 && n>=12 && (b[3]==0xdb || b[3]<=1) &&
               be(b+6)==0x0200 && b[8]==10 && b[9]<=1 && be(b+10)==0x0c00) {
        if (r->protocol==GMTP) return fail(s,INVALID);
        unsigned off=b[9]?12:13;
        if (n<off || ((n-off)&3)) return fail(s,INVALID);
        if (b[9]) {
            s->seen=1;
            r->protocol=MOIP;
            s->listed=0;
        } else if (!s->seen) return WAIT;
        entries(s,b+off,(n-off)/4,b[9] || b[12]!=2);
    }
    if (r->tester) for (unsigned k=0;k<sizeof testers;k++)
        if (r->tester==testers[k] && !(s->listed & (1u<<k))) return fail(s,LOST);
    return WAIT;
}

static Step identity(Session *s, Phase phase, const Byte *b, unsigned n) {
    Report *r=s->r;
    if (phase==KWP_ID) {
        if (n<2 || be(b)!=0x5a80) return WAIT;
        if (n!=31 && n!=60) return REJECTED;
        unsigned id=be(b+12), idx=be(b+10);
        if (!id || id==65535 || idx==65535) return REJECTED;
        r->id=id; r->index=idx; r->supplier=b[18];
        if ((id==0x3233 || id==0x5a4a) && idx>=1 && b[18]==8)
            { r->profile="MEVD174K"; s->layout=BOSCH; }
        else if (id==0x4d57 && !idx && b[18]==4) { r->profile="MSV80"; s->layout=SIEMENS; }
        else if (id==0x3334 && (idx==0 || idx==256) && b[18]==4) { r->profile="MSV70"; s->layout=SIEMENS; }
        else if (id==0x4a5a && !idx) r->profile="MSS60";
    } else {
        if (n<3 || b[0]!=0x62 || be(b+1)!=0xf150) return WAIT;
        if (n!=6 || b[3]!=0x0f || !be(b+4) || be(b+4)==65535) return REJECTED;
        r->uds=1; r->id=be(b+4);
        if (r->id==0x1810) { r->profile="MEVD1724"; s->layout=BOSCH; }
    }
    if (!r->profile) r->profile="UNKNOWN";
    return ACCEPTED;
}

static Step reply(Session *s, Phase phase, unsigned n) {
    Byte *b=s->frame;
    Report *r=s->r;
    if (n<15 || b[2]!=2 || (b[3]!=0xdb && b[3]>1) ||
        b[6]!=6 || b[7]!=r->tester || be(b+8)!=0x0050 ||
        (b[10]!=0x0c && b[10]!=0x0d) || b[11]==0x12 ||
        b[12]!=0x12 || b[13]!=r->tester) return WAIT;
    b+=14; n-=14;
    if (n==3 && b[0]==0x7f && b[1]==(phase==KWP_ID?0x1a:0x22)) {
        if (b[2]==0x78) return WAIT;
        r->rejected=b[1];
        r->nrc=b[2];
        return REJECTED;
    }
    if (phase==KWP_ID || phase==UDS_ID) return identity(s,phase,b,n);
    unsigned did=phase==PACKED ? 0x4000 : 0xf40c;
    if (n<3 || b[0]!=0x62 || be(b+1)!=did) return WAIT;
    unsigned rpm4;
    if (phase==STANDARD && n==5) rpm4=be(b+3);
    else if (phase==PACKED && s->layout==SIEMENS && n==47)
        rpm4=4*be(b+10);
    else if (phase==PACKED && s->layout==BOSCH && n==43) rpm4=be(b+13);
    else return REJECTED;
    if (rpm4==0) { r->result=ENGINE_ZERO; return REJECTED; }
    if (rpm4<4*200 || rpm4>4*9500) return REJECTED;
    r->read_id=did;
    r->rpm[r->samples++]=(rpm4+2)/4;
    return ACCEPTED;
}

static Step receive(Session *s, Phase phase, Tick until) {
    while (s->frames<1024) {
        int left=remaining(s,until);
        if (left<0) return FAILED;
        if (!left) return EXPIRED;
        int n=io_receive(s->frame,CAPACITY,(unsigned)left);
        if (!n) return EXPIRED;
        if (n<0) return fail(s,IO_ERROR);
        if (n<4 || n>CAPACITY || be(s->frame)!=(unsigned)n) return fail(s,INVALID);
        left=remaining(s,until);
        if (left<0) return FAILED;
        if (!left) return EXPIRED;
        s->frames++;
        if (control(s,(unsigned)n,until)==FAILED) return FAILED;
        if (phase==HELLO) {
            if (s->seen && s->online && s->listed) return ACCEPTED;
        } else if (phase!=SETTLE) {
            Step st=reply(s,phase,(unsigned)n);
            if (st!=WAIT) return st;
        }
    }
    return fail(s,LIMIT);
}

/* The complete request inventory. No client can supply a target or payload. */
static Step query(Session *s, Phase phase) {
    static const Byte jobs[][3]={{0x1a,0x80,0},{0x22,0xf1,0x50},
                                 {0x22,0x40,0},{0x22,0xf4,0x0c}};
    Byte p[17]={0,17,2,0xdb,0,0,6,0,0,0x50,0,0,0,0x12};
    Tick now;
    Report *r=s->r;
    if (!io_available()) return fail(s,BUSY);
    if (!io_clock(&now)) return fail(s,CLOCK_ERROR);
    if (r->requests>=7) return fail(s,LIMIT);
    p[1]=phase==KWP_ID ? 16 : 17;
    p[4]=(Byte)(s->destination>>8); p[5]=(Byte)s->destination;
    p[7]=p[12]=(Byte)r->tester;
    p[11]=r->protocol==GMTP;
    for (unsigned i=0;i<3;i++) p[14+i]=jobs[phase-KWP_ID][i];
    r->requests++;
    if (!send_frame(s,p,now+1050)) return FAILED;
    return receive(s,phase,now+1050);
}

static Step identify(Session *s) {
    Step k=query(s,KWP_ID);
    if (k==ACCEPTED || k==FAILED) return k;
    io_pause(50);
    Step u=query(s,UDS_ID);
    return u==EXPIRED && k==REJECTED ? REJECTED : u;
}

void measure(Report *r, unsigned skip_tester) {
    static const Byte offer[]={0,8,6,0xdb,0,1,0,2}, ready[]={0,4,1,9};
    Byte reg[]={0,8,1,0,5,6,0,0};
    Session s={.r=r};
    Tick now;
    if (!io_clock(&now)) { fail(&s,CLOCK_ERROR); return; }
    s.end=now+12500;
    if (!send_frame(&s,offer,s.end) || !send_frame(&s,ready,s.end)) return;
    Step rc=receive(&s,HELLO,now+2400);
    if (rc==FAILED) return;
    if (rc!=ACCEPTED) {
        fail(&s,s.seen && s.online ? NO_TESTER : UNAVAILABLE);
        return;
    }
    unsigned picked=0;
    for (unsigned k=0;k<sizeof testers;k++) if (s.listed & (1u<<k)) {
        r->listed++;
        if (testers[k]!=skip_tester && !r->tester) {
            picked=k;
            r->tester=testers[k];
        }
    }
    if (!r->tester) { fail(&s,NO_TESTER); return; }
    reg[6]=(Byte)r->tester;
    reg[7]=(Byte)(r->protocol==GMTP?0xdb:0);
    if (!io_available()) { fail(&s,BUSY); return; }
    if (!send_frame(&s,reg,s.end)) return;
    if (!io_clock(&now)) { fail(&s,CLOCK_ERROR); return; }
    if (receive(&s,SETTLE,now+1200)==FAILED) return;
    rc=identify(&s);
    unsigned dev=s.device[picked];
    if (rc==EXPIRED && r->protocol==GMTP && dev && dev!=65535 &&
        dev!=s.local && dev!=s.real) {
        s.destination=dev;
        r->routed=1;
        rc=identify(&s);
    }
    if (rc==FAILED) return;
    if (rc!=ACCEPTED) {
        r->alternate=(rc==EXPIRED && r->listed>1);
        fail(&s,NO_ID);
        return;
    }
    r->result=ID_ONLY;
    Phase channel=s.layout==GENERIC ? STANDARD : PACKED;
    io_pause(100);
    rc=query(&s,channel);
    if (rc==FAILED || r->result==ENGINE_ZERO) return;
    if (rc!=ACCEPTED && channel==PACKED) {
        channel=STANDARD;
        io_pause(100);
        rc=query(&s,channel);
    }
    if (rc!=ACCEPTED) return;
    r->result=ONE_SAMPLE;
    if (!io_clock(&now)) { fail(&s,CLOCK_ERROR); return; }
    /* Consume unsolicited messages between samples. */
    if (receive(&s,SETTLE,now+250)==FAILED) return;
    if (query(&s,channel)==ACCEPTED) r->result=CONFIRMED;
}
