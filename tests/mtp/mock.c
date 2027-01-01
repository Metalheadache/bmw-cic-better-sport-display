/* Simulate the executable from its entry point to the last close. All channel
   handles, arming, idle checks, report files and elapsed time are in memory. */
#include "mtp.h"
#define MTP_MOCK_IMPLEMENTATION
#include "qnx_mock.h"
#include <assert.h>
#include <stdio.h>
#include <stdlib.h>

typedef enum {
    E84, E84_ALT, UDS, M3, E89, MSV70, UNKNOWN_ID, MOIP, REMOTE, ALTERNATE,
    NO_RX_HANDLE, NO_TX_HANDLE, LATE, IN_USE, OCCUPIED_AFTER_ID, BAD_SOCKET,
    TIME_ERROR, BAD_TIME, ARM_FAIL, BAD_ACK, RX_ERROR, BAD_FRAME, BAD_REGISTRY,
    NO_REGISTRY, MISSING_TESTER, NET_OFF, TESTER_REMOVED, NO_RESPONSE, SHORT_ID,
    BAD_RPM, STALE, SINGLE, ZERO, BLOCK_REJECTED, NO_MEASUREMENT, CLOSE_ERROR,
    WRAP, NO_KEY, WRONG_KEY, SECOND_USB, SHORT_WRITE, REPORT_CLOSE_ERROR,
    REPORT_OPEN_ERROR, LONG_KEY, OVERLOAD, ZERO_LENGTH, OCCUPIED_AFTER_SAMPLE,
    OTHER_VENDOR, SLOW_HANDSHAKE, EMPTY_ID, SHORT_BLOCK, BAD_SOCKET_CLOSE,
    TX_CLOSE_ERROR, OCCUPIED_AT_REG, LATE_SAMPLE, LOADER_ERROR, NO_CREATE,
    NO_EXIT, THREAD_ERROR, SLEEP_ERROR, FROZEN_CLOCK
} Case;
enum { RX=37, TX=41, SOCK=22 };
struct MockFile { int usb, output, open; };
typedef struct { unsigned len; Byte data[600]; } Frame;
static struct {
    Case test;
    unsigned long long now;
    unsigned armed, watchdog, clock_calls, sockets, attempts, opened, closed;
    unsigned stage, tester, beats, requests, packed, standard, offered, remote;
    unsigned head, tail;
    int rx, tx, socket;
    Frame q[10];
    File file;
    char log[1024], usb[1024];
    unsigned saved, marks, lookups, exit_code;
    unsigned long long started;
    void *(*guard)(void *);
} m;
#ifdef HOST_THREADS
#include "thread.h"
#endif
static unsigned count;
static void check(int ok, const char *why) {
    if (!ok) {
        fprintf(stderr,"MTP test %d, %s\n%s\n",m.test,why,m.log);
        abort();
    }
}
static unsigned word(const Byte *p) { return p[0]*256u+p[1]; }
static void put(Byte *p, unsigned n) { p[0]=(Byte)(n>>8); p[1]=(Byte)n; }
static Byte *frame(unsigned n, unsigned kind) {
    if (m.head==m.tail) m.head=m.tail=0;
    assert(m.tail<sizeof m.q/sizeof m.q[0]);
    Frame *f=&m.q[m.tail++];
    assert(n>=4 && n<=sizeof f->data);
    f->len=n;
    memset(f->data,0,n);
    put(f->data,n); put(f->data+2,kind);
    return f->data;
}
static void registry(void) {
    if (m.test==NO_REGISTRY) return;
    if (m.test==SLOW_HANDSHAKE) { m.now+=12500; return; }
    if (m.test==ZERO_LENGTH) { put(frame(4,0),0); return; }
    if (m.test==BAD_FRAME) { put(frame(4,0),CAPACITY+1); return; }
    if (m.test==NET_OFF) { frame(4,0x0a00); return; }
    if (m.test==MOIP) {
        frame(4,0x0304);
        Byte *p=frame(16,0x02db);
        put(p+6,0x0200); put(p+8,0x0a01); put(p+10,0x0c00);
        put(p+14,0x06fa);
        return;
    }
    put(frame(6,0x04db)+4,0x0123);
    put(frame(6,0x0bdb)+4,0x0124);
    frame(4,0x0500);
    /* Tester at the end of a 104-entry list, as on the reported E84.
       The first device ID looks like a tester but isn't one. */
    Byte *p=frame(424,0x0701);
    put(p+4,m.test==BAD_REGISTRY ? 105 : 104);
    put(p+8,0x06fa);
    if (m.test!=MISSING_TESTER) {
        unsigned id=m.test==E84_ALT ? 0xf4 : m.test==MSV70 ? 0xf0 : 0xf7;
        put(p+420,m.test==REMOTE ? 0x0345 : 0x0123);
        put(p+422,0x0600+id);
        if (m.test==ALTERNATE) put(p+418,0x06f2);
    }
}
static Byte *answer(unsigned n) {
    Byte *b=frame(14+n,m.test==MOIP ? 0x02db : 0x0200);
    b[6]=6; b[7]=(Byte)m.tester; b[9]=0x50; b[10]=0x0c;
    b[12]=0x12; b[13]=(Byte)m.tester;
    return b+14;
}
static void negative(unsigned service, unsigned nrc) {
    Byte *b=answer(3);
    b[0]=0x7f; b[1]=(Byte)service; b[2]=(Byte)nrc;
}
static void identity(void) {
    if (m.test==UDS) { negative(0x1a,0x11); return; }
    if (m.test==SHORT_ID) { put(answer(14),0x5a80); return; }
    unsigned id=m.test==M3 ? 0x4a5a : m.test==E89 ? 0x4d57 :
                m.test==MSV70 ? 0x3334 : m.test==UNKNOWN_ID ? 0x7a57 :
                m.test==E84_ALT ? 0x3233 : 0x5a4a;
    unsigned index=id==0x5a4a || id==0x3233 ? 1 : 0;
    Byte *b=answer(m.test==E84_ALT ? 60 : 31);
    put(b,0x5a80); put(b+10,index); put(b+12,id); b[18]=index ? 8 : 4;
    if (m.test==OTHER_VENDOR) b[18]=4;
    if (m.test==EMPTY_ID) put(b+12,0xffff);
    memcpy(b+4,"SECRET",6);
    memcpy(b+19,"DO-NOT-SHARE",12);
}
static void rpm(unsigned did) {
    int generic=did==0xf40c;
    unsigned n=generic ? ++m.standard : ++m.packed;
    if (m.test==NO_MEASUREMENT || (m.test==BLOCK_REJECTED && !generic)) {
        negative(0x22,0x31); return;
    }
    if (m.test==SINGLE && n==2) return;
    if (m.test==SHORT_BLOCK && !generic) {
        Byte *b=answer(15); b[0]=0x62; put(b+1,did); put(b+13,3200);
        return;
    }
    if (m.test==STALE) {
        /* Look-alikes with wrong ECU, tester, DID and asynchronous-close
           indication must all be ignored even with a plausible payload. */
        for (int i=0;i<4;i++) {
            Byte *b=answer(generic ? 5 : 43);
            b[0]=0x62; put(b+1,did); put(b+(generic ? 3 : 13),4000);
            if (!i) b[-2]=0x13;
            if (i==1) b[-1]=0xfa;
            if (i==2) b[2]++;
            if (i==3) b[-3]=0x12;
        }
        return;
    }
    if (generic) {
        Byte *b=answer(5); b[0]=0x62; put(b+1,did);
        put(b+3,m.test==BAD_RPM ? 0xffff : n==1 ? 3200 : 3216);
    } else if (m.test==E89 || m.test==MSV70) {
        Byte *b=answer(47); b[0]=0x62; put(b+1,did); put(b+10,n==1 ? 775 : 778);
    } else {
        Byte *b=answer(43); b[0]=0x62; put(b+1,did);
        put(b+13,m.test==BAD_RPM ? 0xffff : m.test==ZERO ? 0 : n==1 ? 2858 : 2865);
    }
}
static void transmit(const Byte *b, unsigned n) {
    static const Byte offer[]={0,8,6,0xdb,0,1,0,2}, ready[]={0,4,1,9};
    assert(word(b)==n);
    if (!m.stage) {
        assert(n==sizeof offer && !memcmp(b,offer,n));
        m.stage++; m.offered++;
    } else if (m.stage==1) {
        assert(n==sizeof ready && !memcmp(b,ready,n));
        m.stage++; registry();
    } else if (n==4) {
        assert(word(b+2)==0x0501);
        m.beats++;
    } else if (m.stage==2) {
        unsigned tester=m.test==MOIP ? 0xfa : m.test==E84_ALT ? 0xf4 :
                m.test==MSV70 ? 0xf0 : m.test==ALTERNATE && m.offered==2 ? 0xf2 : 0xf7;
        assert(n==8 && word(b+2)==0x0100 && word(b+4)==0x0506);
        assert(b[6]==tester && b[7]==(m.test==MOIP ? 0 : 0xdb));
        m.stage++; m.tester=tester;
        if (m.test==TESTER_REMOVED) {
            Byte *p=frame(12,0x0701); put(p+6,1);
            put(p+8,0x0123); put(p+10,0x0600+tester);
        }
    } else {
        assert(n==16 || n==17);
        assert(word(b+2)==0x02db && b[6]==6 && b[7]==m.tester);
        assert(word(b+8)==0x0050 && b[10]==0 && b[11]==(m.test!=MOIP));
        assert(b[12]==m.tester && b[13]==0x12);
        unsigned code=n==16 ? word(b+14) : word(b+15);
        assert(n==16 ? code==0x1a80 :
               (b[14]==0x22 && (code==0xf150 || code==0x4000 || code==0xf40c)));
        m.requests++;
        if (m.test==REMOTE) {
            if (!word(b+4)) return;
            assert(word(b+4)==0x0345);
            m.remote++;
        } else assert(!word(b+4));
        if (m.test==NO_RESPONSE || (m.test==ALTERNATE && m.tester==0xf7)) return;
        if (code==0x1a80) identity();
        else if (code==0xf150) {
            if (m.test!=UDS) { negative(0x22,0x31); return; }
            Byte *p=answer(6); put(p,0x62f1); put(p+2,0x500f); put(p+4,0x1810);
        } else {
            negative(0x22,0x78);
            rpm(code);
        }
    }
}

int fake_clock(int id, Clock *ts) {
#ifdef HOST_THREADS
    if (worker()) {
        assert(id==2);
        if (mode==CLOCK_FAULT) return -1;
        unsigned long long now=m.started+elapsed;
        ts->sec=(int)(now/1000);
        ts->nsec=(int)(now%1000)*1000000;
        return 0;
    }
#endif
    assert(id==2 && !m.armed);
    m.clock_calls++;
    ts->sec=(int)(m.now/1000);
    ts->nsec=m.test==BAD_TIME ? 1000000000 : (int)(m.now%1000)*1000000;
    return m.test==TIME_ERROR ? -1 : 0;
}
int fake_usleep(unsigned us) {
    assert(us && us<=500000 && us%1000==0);
#ifdef HOST_THREADS
    if (worker()) {
        if (mode==SLEEP_FAULT) return -1;
        elapsed+=us/1000;
        assert(elapsed<=30000);
        return 0;
    }
#endif
    assert(!m.armed);
    if (m.test==SLEEP_ERROR) return -1;
    if (m.test==FROZEN_CLOCK) return 0;
    m.now+=us/1000;
    return 0;
}
static int fake_create(unsigned *id, const void *attr, void *(*fn)(void *), void *arg) {
    assert(!id && !attr && fn && !arg && !m.guard && !m.watchdog);
    assert(m.lookups==3 && !m.sockets && !m.attempts && !m.log[0]);
    if (m.test==THREAD_ERROR) return 11;
    m.guard=fn;
    m.started=m.now;
    m.watchdog=1;
#ifdef HOST_THREADS
    if (mode) {
        pthread_t thread;
        assert(!pthread_create(&thread,NULL,guard_main,NULL));
    }
#endif
    return 0;
}
static void fake_finish(int status) {
#ifdef HOST_THREADS
    if (mode) thread_finish(status);
#endif
    assert(m.watchdog && !m.armed && !m.file.open && !m.socket && !m.rx && !m.tx);
    assert(status==0 || status==124);
    m.exit_code=(unsigned)status;
    m.watchdog=0;
}
void *fake_dlopen(const char *path, int flags) {
    assert(!path && flags==2 && !m.sockets && !m.attempts && !m.lookups);
    return m.test==LOADER_ERROR ? NULL : &m;
}
void *fake_dlsym(void *handle, const char *name) {
    assert(handle==&m && !m.watchdog);
    if (!strcmp(name,"pthread_create")) {
        assert(!(m.lookups&1));
        m.lookups|=1;
        return m.test==NO_CREATE ? NULL : (void *)fake_create;
    }
    assert(!strcmp(name,"_exit") && !(m.lookups&2));
    m.lookups|=2;
    return m.test==NO_EXIT ? NULL : (void *)fake_finish;
}
int fake_socket(int domain, int type, int proto) {
    assert(m.watchdog && !m.armed && !m.socket && domain==2 && type==1 && proto==0);
    if (m.test==BAD_SOCKET) return -1;
    m.sockets++;
    return m.socket=SOCK;
}
int fake_bind(int fd, const void *address, unsigned n) {
    static const Byte expected[16]={16,2,0x27,0xe2,127,0,0,1};
    assert(!m.armed && fd==SOCK && m.socket==fd && n==16 && !memcmp(address,expected,n));
    if (m.test==OCCUPIED_AT_REG && m.offered) return -1;
    if (m.test==OCCUPIED_AFTER_SAMPLE && m.packed) return -1;
    return m.test==IN_USE || (m.test==OCCUPIED_AFTER_ID && m.requests) ? -1 : 0;
}
int fake_release(int fd) {
    assert(!m.armed && fd==SOCK && m.socket==fd);
    m.socket=0;
    return m.test==BAD_SOCKET_CLOSE ? -1 : 0;
}
int fake_open(const char *name, int flags) {
    assert(!flags && !m.socket && !m.armed && m.watchdog);
#ifdef HOST_THREADS
    if (mode==BLOCK_OPEN || mode==CLOCK_FAULT || mode==SLEEP_FAULT) stall();
#endif
    if (!strcmp(name,"mtp03-out")) {
        assert(!m.rx && !m.tx);
        m.attempts++;
        if (m.test==NO_RX_HANDLE || (m.test==LATE && m.attempts<3)) return -1;
        m.stage=0;
        m.head=m.tail=0;
        m.opened++;
        return m.rx=RX;
    }
    assert(!strcmp(name,"mtp03-in") && m.rx && !m.tx);
    if (m.test==NO_TX_HANDLE || m.test==TX_CLOSE_ERROR) return -1;
    m.opened++;
    return m.tx=TX;
}
int fake_close(int fd) {
    assert(!m.armed && (fd==RX || fd==TX));
    int *owned=fd==RX ? &m.rx : &m.tx;
    assert(*owned==fd);
    *owned=0;
    m.closed++;
    return (m.test==CLOSE_ERROR || m.test==TX_CLOSE_ERROR) && fd==RX ? -1 : 0;
}
int fake_timer(int id, int flags, const void *event, const unsigned long long *ns,
               unsigned long long *old) {
    assert(!m.armed && id==2 && flags==0x50 && !event && !old);
    assert(*ns>0 && *ns<=12500000000ULL && !(*ns%1000000));
    if (m.test==ARM_FAIL) return -1;
    m.armed=(unsigned)(*ns/1000000);
    return 0x10; /* Previous flags, a successful nonzero return. */
}
int fake_exchange(int fd, const void *data, unsigned n, void *out, unsigned cap) {
    assert(m.armed && m.rx==RX && m.tx==TX && !m.socket && m.watchdog);
    unsigned timeout=m.armed;
    m.armed=0;
    if (fd==TX) {
        assert(timeout<=500 && cap==4 && n>=4 && n<=17);
        transmit(data,n);
        unsigned ack=m.test==BAD_ACK ? n-1 : n;
        memcpy(out,&ack,4);
    } else {
        assert(fd==RX && n==4 && cap==CAPACITY && *(const unsigned *)data==cap);
        for (unsigned i=0;i<cap;i++) assert(((Byte *)out)[i]==0);
        if (m.test==RX_ERROR) return -1;
        if (m.test==OVERLOAD) {
            /* An endlessly readable stream must terminate at the frame limit. */
            put(out,4);
            assert(++m.head<=1024);
            return 0;
        }
        if (m.head==m.tail) { m.now+=timeout; return -260; }
        if (m.test==LATE_SAMPLE && m.packed==2) m.now+=timeout;
        Frame *f=&m.q[m.head++];
        assert(f->len<=cap);
        memcpy(out,f->data,f->len);
    }
    m.now++;
    return 0; /* Successful reply status, never a byte count. */
}

int fake_write(int fd, const void *data, unsigned n) {
    assert(fd==1 && !m.armed);
#ifdef HOST_THREADS
    if (mode==BLOCK_LOG) stall();
#endif
    unsigned pos=(unsigned)strlen(m.log);
    assert(pos+n<sizeof m.log);
    memcpy(m.log+pos,data,n);
    return (int)n;
}
File *fake_fopen(const char *path, const char *mode) {
    assert(!m.rx && !m.tx && !m.file.open && !m.armed);
    int usb=!strncmp(path,"/fs/usb1/",9);
    int output=!strcmp(mode,"ab");
    assert(!strcmp(path,output ? (usb ? "/fs/usb1/MTP03.TXT" : "/fs/usb0/MTP03.TXT")
                               : (usb ? "/fs/usb1/MTP03.OK" : "/fs/usb0/MTP03.OK")));
    if (output) {
        assert(m.test!=NO_KEY && m.test!=WRONG_KEY && usb==(m.test==SECOND_USB));
        assert(m.marks && !m.saved && m.test!=LONG_KEY);
        if (m.test==REPORT_OPEN_ERROR) return NULL;
    } else {
        assert(!strcmp(mode,"rb"));
        if (m.test==NO_KEY || usb!=(m.test==SECOND_USB)) return NULL;
    }
    m.file=(File){usb,output,1};
    return &m.file;
}
unsigned fake_fread(void *buf, unsigned width, unsigned size, File *f) {
    const char *key=m.test==WRONG_KEY ? "SPORT-MTP-FAKE\n" : "SPORT-MTP-TEST\n";
    if (m.test==LONG_KEY) key="SPORT-MTP-TEST\nx";
    assert(f->open && !f->output && width==1 && size>=strlen(key));
    memcpy(buf,key,strlen(key));
    m.marks++;
    return (unsigned)strlen(key);
}
unsigned fake_fwrite(const void *buf, unsigned width, unsigned n, File *f) {
    assert(f->open && f->output && width==1 && n<sizeof m.usb);
#ifdef HOST_THREADS
    if (mode==BLOCK_USB) stall();
#endif
    memcpy(m.usb,buf,n);
    m.saved=f->usb+1;
    return m.test==SHORT_WRITE ? n-1 : n;
}
int fake_fclose(File *f) {
    assert(f->open);
    f->open=0;
    return f->output && m.test==REPORT_CLOSE_ERROR ? -1 : 0;
}

static void has(const char *s) { check(strstr(m.log,s)!=NULL,s); }
static void test(Case c, const char *label) {
    memset(&m,0,sizeof m);
    m.test=c;
    m.now=c==WRAP ? 0xffffffffULL-800 : 50000;
    unsigned long long start=m.now;
    assert(probe_main()==0);
    count++;
    if (c==TIME_ERROR || c==BAD_TIME || c==LOADER_ERROR || c==NO_CREATE ||
        c==NO_EXIT || c==THREAD_ERROR) {
        check(!m.guard && !m.attempts && !m.sockets,"channel used without guard");
    } else check(m.guard && m.exit_code==0,"unexpected termination");
    check(!m.armed && !m.watchdog && !m.rx && !m.tx && !m.socket && !m.file.open &&
          m.opened==m.closed,"leaked handle");
    check(m.now-start<30000 && m.requests<=14,"unbounded execution");
    if (m.offered) {
        check(m.clock_calls>m.requests,"missing monotonic deadline");
        check(m.sockets>=m.requests+2*m.offered,"missing idle check");
    }
    has("Sport MTP " PROBE_VERSION " BEGIN\n");
    has("END\n");
    has(label);
    if (c!=ALTERNATE && strcmp(label,"result=RPM_OK"))
        check(!strstr(m.log,"result=RPM_OK"),"unexpected confirmation");
    check(!strstr(m.log,"SECRET") && !strstr(m.log,"DO-NOT") &&
          !strstr(m.log,"534543524554") && !strstr(m.log,"4F2D4E4F54"),"raw ID leaked");
    if (c==NO_KEY || c==WRONG_KEY || c==LONG_KEY) assert(!m.saved);
    else if (c==SHORT_WRITE || c==REPORT_CLOSE_ERROR || c==REPORT_OPEN_ERROR) has("USB write failed");
    else check(m.saved==(c==SECOND_USB?2:1) && !strcmp(m.log,m.usb),"USB mismatch");
}

/* The freestanding SH-4 simulator has no pthread scheduler. Dispatch the
   saved target callback synchronously at several offsets, including wrap. */
static void guard_test(Case fault, unsigned delay, unsigned expected) {
    assert(m.guard && !m.watchdog);
    m.test=fault;
    m.now=m.started+delay;
    m.watchdog=1;
    m.exit_code=0;
    m.guard(0);
    assert(!m.watchdog && m.exit_code==124 && m.now-m.started==expected);
    count++;
}
#ifdef HOST_THREADS
int main(int argc, char **argv) {
    if (argc==2) {
        mode=atoi(argv[1]);
        assert(mode>=BLOCK_LOG && mode<=LATE_START);
        owner=pthread_self();
        m.now=0xffffffffULL-800;
        probe_main();
        abort(); /* Successful starts must use process-wide _exit. */
    }
#else
int main(void) {
#endif
    test(E84,"result=RPM_OK");
    has("protocol=GMTP tester=F7"); has("ecu=MEVD174K kwp=5A4A/0001 vendor=08");
    has("reading=4000 rpm=715,716"); has("requests=3 heartbeats=1");
    assert(m.beats==1 && m.packed==2 && !m.standard);
    test(E84_ALT,"result=RPM_OK"); has("tester=F4"); has("kwp=3233/0001");
    test(UDS,"result=RPM_OK"); has("ecu=MEVD1724 uds=0F1810"); assert(m.requests==4);
    test(M3,"result=RPM_OK"); has("ecu=MSS60"); has("reading=F40C rpm=800,804");
    assert(!m.packed && m.standard==2);
    test(E89,"result=RPM_OK"); has("ecu=MSV80"); has("reading=4000 rpm=775,778");
    test(MSV70,"result=RPM_OK"); has("tester=F0"); has("ecu=MSV70");
    test(UNKNOWN_ID,"result=RPM_OK"); has("ecu=UNKNOWN"); assert(!m.packed && m.standard==2);
    test(OTHER_VENDOR,"result=RPM_OK"); has("ecu=UNKNOWN"); assert(!m.packed && m.standard==2);
    test(MOIP,"result=RPM_OK"); has("protocol=MOIP tester=FA"); assert(!m.beats);
    test(REMOTE,"result=RPM_OK"); has("remote_retry=1"); assert(m.remote==3);
    test(ALTERNATE,"result=NO_ID protocol=GMTP tester=F7");
    has("result=RPM_OK protocol=GMTP tester=F2"); assert(m.offered==2 && m.opened==4);
    test(NO_RX_HANDLE,"result=NO_RX"); assert(m.attempts==3 && !m.opened);
    test(NO_TX_HANDLE,"result=NO_TX"); assert(m.attempts==3 && m.closed==3);
    test(TX_CLOSE_ERROR,"result=CHANNEL_ERROR"); assert(m.attempts==1 && m.closed==1);
    test(OCCUPIED_AT_REG,"result=BUSY_OR_UNAVAILABLE"); assert(m.stage==2 && !m.requests);
    test(LATE_SAMPLE,"result=ONE_SAMPLE"); assert(m.packed==2);
    test(LATE,"result=RPM_OK"); assert(m.attempts==3);
    test(IN_USE,"result=BUSY_OR_UNAVAILABLE"); assert(!m.opened);
    test(OCCUPIED_AFTER_ID,"result=BUSY_OR_UNAVAILABLE"); assert(m.requests==1);
    test(OCCUPIED_AFTER_SAMPLE,"result=BUSY_OR_UNAVAILABLE"); assert(m.requests==2);
    test(BAD_SOCKET_CLOSE,"result=BUSY_OR_UNAVAILABLE"); assert(!m.opened);
    test(BAD_SOCKET,"result=BUSY_OR_UNAVAILABLE"); assert(!m.opened);
    test(TIME_ERROR,"result=CLOCK_ERROR");
    test(BAD_TIME,"result=CLOCK_ERROR");
    test(LOADER_ERROR,"result=WATCHDOG_UNAVAILABLE");
    test(NO_CREATE,"result=WATCHDOG_UNAVAILABLE");
    test(NO_EXIT,"result=WATCHDOG_UNAVAILABLE");
    test(THREAD_ERROR,"result=WATCHDOG_UNAVAILABLE");
    test(ARM_FAIL,"result=CHANNEL_ERROR"); assert(!m.offered);
    test(BAD_ACK,"result=CHANNEL_ERROR"); assert(m.offered==1 && !m.requests);
    test(RX_ERROR,"result=CHANNEL_ERROR");
    test(OVERLOAD,"result=LIMIT"); assert(m.head==1024 && !m.requests);
    test(SLOW_HANDSHAKE,"result=LIMIT"); assert(!m.requests);
    test(ZERO_LENGTH,"result=CHANNEL_ERROR");
    test(BAD_FRAME,"result=INVALID_FRAME");
    test(BAD_REGISTRY,"result=INVALID_FRAME");
    test(NO_REGISTRY,"result=NO_REGISTRY");
    test(MISSING_TESTER,"result=NO_TESTER");
    test(NET_OFF,"result=NETWORK_OFF");
    test(TESTER_REMOVED,"result=TESTER_LOST"); assert(!m.requests);
    test(NO_RESPONSE,"result=NO_ID"); assert(m.requests==2 && !m.remote);
    test(EMPTY_ID,"result=NO_ID"); assert(!m.standard && !m.packed);
    test(SHORT_BLOCK,"result=RPM_OK"); assert(m.packed==1 && m.standard==2);
    test(SHORT_ID,"result=NO_ID"); assert(!m.standard && !m.packed);
    test(BAD_RPM,"result=ID_ONLY");
    test(STALE,"result=ID_ONLY"); assert(!strstr(m.log," rpm="));
    test(SINGLE,"result=ONE_SAMPLE");
    test(ZERO,"result=ZERO_RPM");
    test(BLOCK_REJECTED,"result=RPM_OK"); has("last_negative=22/31");
    assert(m.packed==1 && m.standard==2);
    test(NO_MEASUREMENT,"result=ID_ONLY");
    test(CLOSE_ERROR,"result=CHANNEL_ERROR");
    test(WRAP,"result=RPM_OK"); assert(m.now>0xffffffffULL);
    guard_test(WRAP,0,30000);
    guard_test(WRAP,29999,30000);
    guard_test(WRAP,30001,30001);
    guard_test(TIME_ERROR,120,120);
    guard_test(SLEEP_ERROR,250,250);
    guard_test(FROZEN_CLOCK,500,500);
    test(NO_KEY,"result=RPM_OK");
    test(WRONG_KEY,"result=RPM_OK");
    test(LONG_KEY,"result=RPM_OK");
    test(REPORT_OPEN_ERROR,"result=RPM_OK");
    test(SECOND_USB,"result=RPM_OK");
    test(SHORT_WRITE,"result=RPM_OK");
    test(REPORT_CLOSE_ERROR,"result=RPM_OK");
    printf("%u simulated MTP process and watchdog tests passed with mocked QNX, TCP and USB.\n",count);
    return 0;
}
