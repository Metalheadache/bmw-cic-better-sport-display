/* Sport Link. A separate process reads only fixed local demand records.
 * The vehicle protocol, profile checks and units come from app/live.
 * No network server, CFW service replacement or raw diagnostic mailbox. */
#include "transport.h"
#include "live/provider.h"
#include "live/link.h"
#include <stdio.h>
#include <stdlib.h>
#include <stdarg.h>
#ifdef LINK_HOST
#include <unistd.h>
#include <fcntl.h>
#define LINK_CREATE (O_WRONLY|O_CREAT|O_TRUNC)
#include <time.h>
#include <pthread.h>
#include <signal.h>
#define DATA "./"
#else
typedef struct { int sec,nsec; } LinkClock;
typedef unsigned pthread_t;
extern int pthread_create(pthread_t *, const void *, void *(*)(void *),void *);
extern int kill(int,int);
extern int clock_gettime(int,LinkClock *);
extern int usleep(unsigned);
extern int write(int,const void *,unsigned);
extern void _exit(int) __attribute__((noreturn));
/* Stock cicfw-app 0.12.7 cfw_file_read / cfw_file_write. The NTO
 * entry points take 32-bit offsets and the create/truncate mask 0x301. */
#define LINK_CREATE 0x301
extern int open(const char *,int,...);
extern long lseek(int,long,int);
extern int read(int,void *,unsigned);
extern int close(int);
extern int unlink(const char *);
#define DATA "/mnt/hbdebug/cicfw/data/sport-display/"
#endif

static int parent;
static unsigned tester,engine,failed,active,route_failed;
static uint32_t pulse,checked;
static LinkRequest request;
static int out=-1;

uint32_t cfw_time_ms(void) {
#ifdef LINK_HOST
    struct timespec t;
    if(clock_gettime(CLOCK_MONOTONIC,&t)) _exit(125);
    return (uint32_t)t.tv_sec*1000u+(uint32_t)t.tv_nsec/1000000u;
#else
    LinkClock t;
    if(clock_gettime(2,&t) || (unsigned)t.nsec>=1000000000u) _exit(125);
    return (unsigned)t.sec*1000u+(unsigned)t.nsec/1000000u;
#endif
}

static void progress(void) {
    __atomic_store_n(&pulse,cfw_time_ms(),__ATOMIC_RELEASE);
}
static void *guard(void *arg) {
    (void)arg;
    /* The launcher owns this process. Never let a blocked name_open,
       message, close or file operation orphan a diagnostic session. */
    for(;;) {
        if(usleep(500000) || kill(parent,0)) _exit(124);
        uint32_t last=__atomic_load_n(&pulse,__ATOMIC_ACQUIRE);
        if(cfw_time_ms()-last>6000u) _exit(124);
    }
}

void cfw_log(const char *format,...) {
    char line[320];
    va_list args;
    va_start(args,format);
    int n=vsnprintf(line,sizeof line,format,args);
    va_end(args);
    if(n<0) return;
    if((unsigned)n>=sizeof line) n=sizeof line-1;
    line[n++]='\n';
    (void)write(1,line,(unsigned)n);
}

static int demand(LinkRequest *r) {
    int in=open(DATA LINK_REQUEST,0);
    if(in<0) return 0;
    long offset=lseek(in,-(long)sizeof *r,2);
    int ok=offset>=0 && (unsigned long)offset<LINK_LIMIT*sizeof *r &&
        offset%sizeof *r==0 && read(in,r,sizeof *r)==sizeof *r;
    close(in);
    return ok && r->magic==LINK_VERSION && r->sequence && r->turbo<=1 &&
        r->road<=2 && r->checksum==LINK_SUM(r,LinkRequest) &&
        cfw_time_ms()-r->stamp<=LINK_LEASE;
}

static int same(const LinkRequest *r) {
    return r->token==request.token && r->born==request.born;
}
int mt_allowed(void) {
    uint32_t now=cfw_time_ms();
    if(!active || failed) return 0;
    progress();
    if(now-checked>=100u) {
        LinkRequest next;
        if(!demand(&next) || !same(&next) ||
           (int32_t)(next.sequence-request.sequence)<0) {
            failed=1;
            return 0;
        }
        request=next;
        checked=now;
    }
    return cfw_time_ms()-request.stamp<=LINK_LEASE;
}
int cfw_job_cancelled(void) {return !mt_allowed();}
int cfw_job(CfwJobFn work,CfwJobFn done,void *ctx) {
    if(!mt_allowed()) return -1;
    work(ctx);
    done(ctx);
    return 0;
}
int cfw_car_ready(CfwCarReply *reply) {
    memset(reply,0,sizeof *reply);
    if(!mt_allowed()) return -1;
    reply->size=(unsigned)snprintf((char *)reply->bytes,sizeof reply->bytes,
                                  "MTP03; %02X reply=%02X",tester,engine);
    return 0;
}
int cfw_car_query(unsigned ecu,const CfwCarStep *steps,unsigned count,
                  uint32_t age,uint32_t timeout,CfwCarReply *reply) {
    (void)age;
    int rc=mt_query(ecu,steps,count,timeout,reply);
    if(rc<0 && reply->nrc==CFW_CAR_LOST && mt_allowed()) {
        route_failed=1;
        failed=1;
    }
    return rc;
}
int cfw_car_identify_all(unsigned target,const CfwCarStep *r,CfwCarIdent *dst,
                         unsigned n,uint32_t timeout,uint32_t idle) {
    /* Native route selection already requires a direct physical ID.
       Never broadcast a discovery request on the private channel. */
    (void)target;(void)r;(void)dst;(void)n;(void)timeout;(void)idle;
    return 0;
}

static int report(unsigned state,const Snapshot *s,uint32_t peak,unsigned turbo) {
    LinkFrame f={0};
    f.magic=LINK_VERSION;f.state=state;
    f.token=request.token;f.born=request.born;f.sequence=request.sequence;
    f.stamp=cfw_time_ms();f.tester=tester;f.engine=engine;
    f.turbo=turbo;f.peak_epoch=peak;
    if(s) {
        LiveStatus a;
        live_status(&a);
        f.target=a.identified ? a.target : 0;
        f.protocol=!strcmp(a.protocol,"KWP") ? 1 : !strcmp(a.protocol,"UDS") ? 2 : 0;
        f.revision=a.revision;f.variant=a.variant;
        f.profile=link_profile(a.profile);
        f.match=link_code(a.match);
        for(unsigned i=0;i<SIGNALS;i++) {
            f.status[i]=link_code(a.reading[i]);
            if(!s->item[i].valid) continue;
            f.valid|=1u<<i;
            f.stamp_ms[i]=s->item[i].timestamp;
            memcpy(f.value[i],&s->item[i].value,sizeof(double));
        }
    }
    f.checksum=LINK_SUM(&f,LinkFrame);
    /* Overwrite one small, buffered slot. The reader rejects torn frames.
       No file creation, appends, fsync or directory churn per sample. */
    return out>=0 && lseek(out,0,0)==0 && write(out,&f,sizeof f)==sizeof f;
}

static void serve(void) {
    uint32_t start=cfw_time_ms(),peak=request.peak_epoch;
    active=1; failed=route_failed=0; checked=start;
    tester=engine=0;
    out=open(DATA LINK_RESPONSE,LINK_CREATE,0644);
    if(out<0) { active=0; return; }
    cfw_log("Sport Link: probing MTP03");
    if(!report(LINK_TRY,NULL,peak,0) || mt_open(&tester,&engine)) goto stop;
    cfw_log("Sport Link: MTP03 tester=%02X engine=%02X",tester,engine);
    live_visible(1);
    uint32_t last=cfw_time_ms(),emit=last-50;
    while(mt_allowed()) {
        unsigned turbo=request.turbo;
        if(peak!=request.peak_epoch) { peak=request.peak_epoch; live_reset_peak(); }
        live_turbo(turbo);
        link_speed_mode(request.road);
        live_poll();
        if(!mt_allowed()) break;
        uint32_t now=cfw_time_ms();
        if(now-emit>=45u) {
            Snapshot s;
            live_snapshot(&s);
            if(s.item[RPM].valid || s.item[CLT].valid || s.item[OIL].valid) last=now;
            if(now-last>6000u) { route_failed=1; break; }
            if(!report(LINK_READ,&s,peak,turbo)) break;
            emit=now;
        }
        usleep(12000);
    }
    live_visible(0);
    if(route_failed) mt_avoid_tester(tester);
stop:
    mt_close();
    active=0;
    (void)report(LINK_STOP,NULL,peak,0);
    close(out);out=-1;
    if(mt_quarantined()) _exit(123);
    cfw_log("Sport Link: released MTP03 after %u ms",cfw_time_ms()-start);
}

int main(int argc,char **argv) {
    if(argc!=2 || (parent=atoi(argv[1]))<=1 || kill(parent,0)) return 2;
    pthread_t tid;
    progress();
    if(pthread_create(&tid,NULL,guard,NULL)) return 3;
    /* A file left behind by a crash, CIC restart or previous boot cannot
       trigger a probe. Observe a fresh, advancing foreground lease first. */
    unsigned watching=0,spent=0;
    for(;;) {
        LinkRequest next;
        progress();
        if(demand(&next)) {
            if(!watching || !same(&next)) {
                request=next;
                watching=1;
                spent=0;
            } else if(!spent && (int32_t)(next.sequence-request.sequence)>0 &&
                      (int32_t)(next.stamp-request.stamp)>0) {
                request=next;
                spent=1;
                serve();
            }
        } else if(watching) {
            if(spent) (void)unlink(DATA LINK_RESPONSE);
            watching=0;
        }
        usleep(watching ? 125000 : 350000);
    }
}
