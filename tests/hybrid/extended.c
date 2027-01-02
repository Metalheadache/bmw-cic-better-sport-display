/* Host drive through the upstream CFW worker and app's actual live provider.
 * Stub only app time, logging and the port of the foreground client. */
#include <cicfw/app.h>
#include <cicfw/diagc.h>
#include <assert.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <pthread.h>
#include <unistd.h>
#include <signal.h>
#include "live/provider.h"

static CicFwDiagClient client;
static uint32_t start_time;
#ifdef SPORT_LINK_TEST
#include <fcntl.h>
#include <errno.h>
#include <sys/stat.h>
#define CF_APP_DATA_ROOT "."
#define CF_APP_USB_ROOTS "./usb"
static const char *app_id="sport-display", *app_dir=".";
#include "stock-files.inc"
#else
uint32_t cfw_time_ms(void) { return cicfw_clock_ms()-start_time; }
#endif
void cfw_log(const char *fmt,...) { (void)fmt; }
#include "stock-worker.inc"
static CicFwDiagClient *car(void) { assert(in_job()); return &client; }
#include "stock-adapter.inc"

static void sample(unsigned now) {
    static const Signal keys[]={RPM,CLT,OIL,VOLT,FUEL,SPEED,RANGE};
    Snapshot s;
    LiveStatus status;
    live_snapshot(&s);
    unsigned jobs_before=job_end;
    live_status(&status);
    assert(job_end==jobs_before && status.active && status.busy==!!live_pending());
    printf("%u,%s",now,status.profile);
    for (unsigned i=0;i<sizeof keys/sizeof *keys;i++) {
        Sample v=s.item[keys[i]];
        if (v.valid) printf(",%.3f",v.value);
        else putchar(',');
    }
#ifdef SPORT_LINK_TEST
    printf(",%s,%s,%s,%s,%u",status.transport,status.connection,status.network,status.match,status.reason);
    const Signal extra[]={BOOST,IAT,PEAK_BOOST};
    for (unsigned i=0;i<sizeof extra/sizeof *extra;++i) {
        Sample v=s.item[extra[i]];
        if(v.valid) printf(",%.3f",v.value);
        else putchar(',');
    }
#endif
    putchar('\n');
}

int main(int argc,char **argv) {
    assert(argc==3 && atoi(argv[1])>1024 && atoi(argv[1])<=65535);
    cicfw_diagc_init(&client);
    client.port=atoi(argv[1]);
    client.path=NULL;
    client.cancel=&cancelled;
    unsigned duration=atoi(argv[2]),next=0,hmi_due=0;
    start_time=cicfw_clock_ms();
    live_visible(1);
#ifdef SPORT_LINK_TEST
    int reset=0;
    live_turbo(getenv("TURBO_DRIVE")!=NULL);
#endif
    puts("ms,profile,rpm,coolant,oil,volts,fuel,speed,range"
#ifdef SPORT_LINK_TEST
         ",route,connection,network,match,reason,boost,iat,peak"
#endif
    );
    for (;;) {
        unsigned now=cicfw_clock_ms()-start_time;
        if (now>=duration) break;
        if (now<next) {
            usleep((next-now)*1000);
            continue;
        }
        next=now+20;
        finish_jobs();
        if (now>=hmi_due) {
            unsigned raw=200+(now/100)%1000;
            uint8_t speed[]={0,0,0,231,0,0,raw>>8,raw&255},range[]={0,0,0,236,0,0,3,9};
            live_data(231,speed,8);
            live_data(236,range,8);
            hmi_due+=250;
        }
#ifdef SPORT_LINK_TEST
        if(getenv("TURBO_DRIVE") && !reset && now>9000) {
            live_reset_peak();
            reset=1;
        }
#endif
        sample(now);
        live_poll();
    }
    live_visible(0);
    pthread_mutex_lock(&job_lock);
    cancelled=1;
    pthread_cond_broadcast(&job_ready);
    pthread_mutex_unlock(&job_lock);
    if (job_started) pthread_join(job_thread,NULL);
    finish_jobs();
    LiveStatus status;
    live_status(&status);
    assert(!status.active);
    cicfw_diagc_close(&client);
    return 0;
}
