/* Private ABI boundary for a standalone QNX 6.3 SH-4 process.
 * Native channel layout adapted from Sport Data, src/plat/plat_qnx_sh4.c.
 * Native headers and libraries are not copied into the package. */
#include "mtp.h"
#ifdef PROBE_HOST
#include "qnx_mock.h"
#else
typedef struct { int sec, nsec; } Clock;
typedef void File;
extern int clock_gettime(int, Clock *);
extern int usleep(unsigned);
extern void *dlopen(const char *, int);
extern void *dlsym(void *, const char *);
extern int name_open(const char *, int);
extern int name_close(int);
extern int TimerTimeout(int, int, const void *, const unsigned long long *, unsigned long long *);
extern int MsgSend_r(int, const void *, unsigned, void *, unsigned);
extern int socket(int,int,int);
extern int bind(int,const void *,unsigned);
extern int close(int);
extern int write(int,const void *,unsigned);
extern File *fopen(const char *,const char *);
extern unsigned fread(void *,unsigned,unsigned,File *);
extern unsigned fwrite(const void *,unsigned,unsigned,File *);
extern int fclose(File *);
extern void *memset(void *,int,unsigned);
#endif

enum { MONOTONIC=2, SEND_REPLY=(1<<4)|(1<<6), TIMED_OUT=-260 };
static int rx=-1, tx=-1;

/* Check whether the stock localhost endpoint is occupied. Never listen,
 * accept, contact a client, or retain the port while using the channels.
 * This is an idle check, not an interprocess lock. */
int io_available(void) {
    /* QNX sockaddr_in, AF_INET, port 10210 and INADDR_LOOPBACK. */
    static const Byte addr[16]={16,2,0x27,0xe2,127,0,0,1};
    int fd=socket(2,1,0);
    if (fd<0) return 0;
    int ok=bind(fd,addr,sizeof addr)==0;
    return close(fd)==0 && ok;
}

int io_clock(Tick *now) {
    Clock ts;
    if (clock_gettime(MONOTONIC,&ts) || (unsigned)ts.nsec>=1000000000u) return 0;
    *now=(unsigned)ts.sec*1000u+(unsigned)ts.nsec/1000000u;
    return 1;
}
void io_pause(unsigned ms) { (void)usleep(ms*1000u); }

/* A native open, close or deferred IPC unblock can outlast a message timer.
 * Keep the process guard independent of the channel and of the reporter.
 * These two values are initialized before thread creation and never changed
 * during its lifetime. The worker has no pointer into the main thread's stack. */
typedef int (*CreateThread)(unsigned *, const void *, void *(*)(void *), void *);
typedef void (*ExitProcess)(int);
static ExitProcess finish;
static Tick started;
static void *watchdog(void *unused) {
    (void)unused;
    Tick now;
    unsigned last=30000;
    while (io_clock(&now)) {
        unsigned elapsed=now-started;
        /* A successful sleep must advance the monotonic clock. */
        if (elapsed>=30000 || elapsed==last) break;
        last=elapsed;
        unsigned left=30000-elapsed;
        if (usleep((left<500 ? left : 500)*1000u)!=0) break;
    }
    /* No logs, file flushes or library teardown while another thread may
     * be blocked inside one of those calls. */
    finish(124);
    return 0;
}

static Result arm_watchdog(void) {
    if (!io_clock(&started)) return CLOCK_ERROR;
    /* Only already-loaded symbols. Both are audited separately against
     * stock 0.12.7 cicfw-app. A missing capability prevents channel use. */
    void *self=dlopen(0,2 /* RTLD_NOW */);
    if (!self) return NO_WATCHDOG;
    CreateThread create=(CreateThread)dlsym(self,"pthread_create");
    finish=(ExitProcess)dlsym(self,"_exit");
    if (!create || !finish || create(0,0,watchdog,0)!=0) return NO_WATCHDOG;
    return START;
}

/* Passing a null notification selects SIGEV_UNBLOCK. Nothing that can
 * enter the kernel may run between arming the timer and the message. */
static int exchange(int fd, const void *msg, unsigned n, void *out, unsigned cap, unsigned ms) {
    if (!ms || ms>12500) return -1;
    unsigned long long ns=(unsigned long long)ms*1000000u;
    if (TimerTimeout(MONOTONIC,SEND_REPLY,0,&ns,0)<0) return -1;
    return MsgSend_r(fd,msg,n,out,cap);
}
int io_send(const Byte *b, unsigned n, unsigned ms) {
    unsigned ack=0;
    return exchange(tx,b,n,&ack,sizeof ack,ms)>=0 && ack==n;
}
int io_receive(Byte *b, unsigned capacity, unsigned ms) {
    memset(b,0,capacity);
    int status=exchange(rx,&capacity,sizeof capacity,b,capacity,ms);
    if (status==TIMED_OUT) return 0;
    if (status<0) return -1;
    /* Status is the server return code, not the byte count. */
    int n=b[0]*256+b[1];
    return n ? n : -1;
}

static void run(Report *r, unsigned skip) {
    if (!io_available()) { r->result=BUSY; return; }
    for (int tries=0;tries<3;tries++) {
        rx=name_open("mtp03-out",0);
        if (rx>=0) {
            tx=name_open("mtp03-in",0);
            if (tx>=0) break;
            int rc=name_close(rx);
            rx=-1;
            if (rc<0) { r->result=IO_ERROR; return; }
            r->result=TX_MISSING;
        } else r->result=RX_MISSING;
        if (tries<2) io_pause(300);
    }
    if (rx<0 || tx<0) return;
    if (!io_available()) r->result=BUSY;
    else measure(r,skip);
    int rc=name_close(rx);
    if (name_close(tx)<0 || rc<0) { r->result=IO_ERROR; r->alternate=0; }
    rx=tx=-1;
}

/* Only bounded status fields enter the log. No arbitrary data from the
 * channel, raw frames, controller part numbers or VIN. */
static char logline[640];
static unsigned used;
static void append(const char *p) {
    while (*p && used<sizeof logline) logline[used++]=*p++;
}
static void hex(unsigned n, unsigned width) {
    while (width && used<sizeof logline)
        logline[used++]="0123456789ABCDEF"[(n>>(4*--width))&15];
}
static void number(unsigned n) {
    if (n>=10) number(n/10);
    if (used<sizeof logline) logline[used++]=(char)('0'+n%10);
}
static void format(const Report *r) {
    static const char *const labels[]={
        "INCOMPLETE","BUSY_OR_UNAVAILABLE","NO_RX","NO_TX","CLOCK_ERROR",
        "CHANNEL_ERROR","INVALID_FRAME","NO_REGISTRY","NO_TESTER","NETWORK_OFF",
        "TESTER_LOST","LIMIT","NO_ID","ID_ONLY","ZERO_RPM","ONE_SAMPLE","RPM_OK",
        "WATCHDOG_UNAVAILABLE"
    };
    append("result="); append(labels[r->result]);
    if (r->protocol) append(r->protocol==1 ? " protocol=GMTP" : " protocol=MOIP");
    if (r->tester) { append(" tester="); hex(r->tester,2); }
    if (r->listed) { append(" listed="); number(r->listed); }
    if (r->routed) append(" remote_retry=1");
    if (r->profile) {
        append(" ecu="); append(r->profile);
        append(r->uds ? " uds=0F" : " kwp="); hex(r->id,4);
        if (!r->uds) {
            append("/"); hex(r->index,4);
            append(" vendor="); hex(r->supplier,2);
        }
    }
    if (r->rejected) { append(" last_negative="); hex(r->rejected,2); append("/"); hex(r->nrc,2); }
    if (r->samples) {
        append(" reading="); hex(r->read_id,4);
        append(" rpm="); number(r->rpm[0]);
        if (r->samples==2) { append(","); number(r->rpm[1]); }
    }
    append(" requests="); number(r->requests);
    append(" heartbeats="); number(r->beats); append("\n");
}

/* Only a stick with the explicit opt-in marker receives a report. */
static int usb(const char *marker, const char *path) {
    File *f=fopen(marker,"rb");
    if (!f) return 0;
    static const char key[]="SPORT-MTP-TEST\n";
    char buf[sizeof key];
    unsigned n=fread(buf,1,sizeof buf,f);
    fclose(f);
    if (n!=sizeof key-1) return 0;
    for (unsigned i=0;i<n;i++) if (buf[i]!=key[i]) return 0;
    f=fopen(path,"ab");
    if (!f) return -1;
    unsigned written=fwrite(logline,1,used,f);
    return fclose(f)==0 && written==used ? 1 : -1;
}

int main(void) {
    Report a={0}, b={0};
    used=0;
    append("Sport MTP " PROBE_VERSION " BEGIN\n");
    a.result=arm_watchdog();
    int guarded=a.result==START;
    (void)write(1,logline,used);
    unsigned header=used;
    if (guarded) run(&a,0);
    format(&a);
    if (a.alternate) {
        io_pause(200);
        run(&b,a.tester);
        format(&b);
    }
    append("END\n");
    (void)write(1,logline+header,used-header);
    int saved=usb("/fs/usb0/MTP03.OK","/fs/usb0/MTP03.TXT");
    if (!saved) saved=usb("/fs/usb1/MTP03.OK","/fs/usb1/MTP03.TXT");
    if (saved<0) (void)write(1,"USB write failed\n",17);
    /* Files are closed. Terminate both threads together, even if the
     * scheduler has not yet dispatched the guard. Never join a sleeper. */
    if (guarded) finish(0);
    return 0;
}
