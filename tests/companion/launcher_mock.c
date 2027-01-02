/* Deterministic failures on host and SH-4. The SH-4 test exercises the
 * launcher's actual target prototypes and constants, with no QNX binaries. */
#ifdef __sh__
#include <stdarg.h>
static int fake_errno;
int *__get_errno_ptr(void) {return &fake_errno;}
#else
#define LINK_HOST
#include <assert.h>
#include <errno.h>
#include <pthread.h>
#include <signal.h>
#include <stdio.h>
#include <string.h>
#include <sys/wait.h>
#include <unistd.h>
#define pthread_create mock_create
#define pthread_detach mock_detach
#define getpid mock_pid
#define kill mock_kill
#define usleep mock_sleep
#define waitpid mock_wait
int mock_create(pthread_t *,const void *,void *(*)(void *),void *);
int mock_detach(pthread_t);
int mock_pid(void);
int mock_kill(int,int);
int mock_sleep(unsigned);
int mock_wait(int,int *,int);
#endif
#include "../../companion/launcher.c"

#ifdef __sh__
int snprintf(char *out,unsigned cap,const char *format,...) {
    va_list args;
    va_start(args,format);
    const char *s;
    if (!strcmp(format,"%d")) {
        assert(va_arg(args,int)==321);
        s="321";
    } else {
        assert(!strcmp(format,"%s"));
        s=va_arg(args,const char *);
    }
    va_end(args);
    assert(strlen(s)<cap);
    memcpy(out,s,strlen(s)+1);
    return (int)strlen(s);
}
#endif

enum Case { UNSTARTED, NO_THREAD, NO_SPAWN, INVALID_PID, EXITS, ALREADY_REAPED,
            STOP_BEFORE_START, STOP_DURING_SPAWN, STOP_NORMAL, STOP_STUCK, STOP_BACKOFF };
static enum Case scenario;
static const CicFwModuleV1 *module;
static void *self, *(*thread_main)(void *);
static int calls, interrupts, term, hard, reaped;
static unsigned slept;

int getpid(void) {return 321;}
int pthread_create(pthread_t *t,const void *attr,void *(*mainfn)(void *),void *p) {
    assert(!thread_main && !p && !attr);
    if (scenario==NO_THREAD) return -1;
    *t=(pthread_t)1;
    thread_main=mainfn;
    return 0;
}
int pthread_detach(pthread_t t) {assert(t==(pthread_t)1); return 0;}
static int spawn(void *ctx,const char *path,char *const argv[]) {
    assert(ctx==&calls && !strcmp(path,LINK_PATH) && !strcmp(argv[0],path));
    assert(!strcmp(argv[1],"321") && !argv[2]);
    calls++;
    if (scenario==STOP_DURING_SPAWN) module->shutdown(self);
    if (scenario==STOP_BACKOFF || scenario==NO_SPAWN) return -1;
    if (scenario==INVALID_PID) return calls==1 ? 1 : calls==2 ? 321 : 0;
    return 67;
}
int waitpid(int pid,int *status,int opts) {
    assert(status && pid==67);
    if (!interrupts++) {errno=EINTR; return -1;}
    if (scenario==ALREADY_REAPED) {errno=10; return -1;}
    if (hard) assert(!opts);
    else assert(opts==WNOHANG);
    if (scenario==EXITS || (term && scenario!=STOP_STUCK) || hard) {
        reaped++;
        return pid;
    }
    return 0;
}
int kill(int pid,int sig) {
    assert(pid==67 && !reaped);
    if (sig==SIGTERM) term++;
    else {assert(sig==SIGKILL && term==1);hard++;}
    return 0;
}
int usleep(unsigned us) {
    slept+=us;
    if (scenario==STOP_NORMAL || scenario==STOP_STUCK || scenario==STOP_BACKOFF)
        module->shutdown(self);
    return 0;
}
static void dispatch(void) {
    assert(thread_main);
    assert(!thread_main(NULL));
    thread_main=NULL;
    assert(!read_flag(busy));
}
int main(void) {
    CicFwHostV1 h={0};
    char rows_buf[1][CICFW_ROW_MAX];
    module=cicfw_module_query();
    assert(module && module->struct_size==sizeof *module && !module->event);
#ifdef __sh__
    assert(WNOHANG==64 && SIGTERM==15 && SIGKILL==9 && EINTR==4);
#endif
    h.ctx=&calls; h.dir=LINK_DIR; h.spawn_logged=spawn;
    assert(module->init(NULL,&self)<0);
    h.struct_size=sizeof h;
    assert(module->init(&h,&self)<0);
    h.abi_major=CICFW_MODULE_ABI_MAJOR;
    h.struct_size=offsetof(CicFwHostV1,spawn_logged);
    assert(module->init(&h,&self)<0);
    h.struct_size+=sizeof h.spawn_logged;
    h.spawn_logged=NULL;assert(module->init(&h,&self)<0);
    h.spawn_logged=spawn;h.dir="/tmp";assert(module->init(&h,&self)<0);
    h.dir=LINK_DIR;
    assert(module->init(&h,NULL)<0);
    scenario=NO_THREAD;assert(module->init(&h,&self)<0);
    assert(!read_flag(busy));
    for (scenario=NO_SPAWN;scenario<=STOP_BACKOFF;scenario++) {
        calls=term=hard=interrupts=reaped=0;
        slept=0;
        assert(!module->init(&h,&self) && !calls);
        assert(module->init(&h,&self)<0);
        assert(!module->rows(self,rows_buf,0));
        assert(module->rows(self,rows_buf,1)==1 && strstr(rows_buf[0],"starting"));
        module->select(self,0);
        if (scenario==STOP_BEFORE_START) module->shutdown(self);
        dispatch();
        assert(module->rows(self,rows_buf,1)==1 && strstr(rows_buf[0],"retry"));
        if (scenario<=ALREADY_REAPED) {
            assert(calls==4 && slept==14000000 && !term && !hard);
            assert(reaped==(scenario==EXITS?4:0));
            module->select(self,1);assert(!thread_main);
            module->select(self,0);assert(thread_main);
            module->shutdown(self);dispatch();assert(calls==4);
        } else if (scenario==STOP_BEFORE_START) assert(!calls);
        else if (scenario==STOP_BACKOFF) assert(calls==1 && !term && !hard);
        else assert(calls==1 && term==1 && reaped==1 && hard==(scenario==STOP_STUCK));
        module->shutdown(self);
        module->select(self,0);
        assert(!thread_main);
    }
    return 0;
}
