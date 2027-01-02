/* CFW 0.12.7 loads this small supervisor in HmiMain. The helper alone does
 * vehicle I/O. CFW keeps native code mapped until process exit and permits
 * the spawn_logged callback and its context through final child cleanup. */
#include <cicfw/module.h>
#include <stddef.h>

#ifdef LINK_HOST
#include <errno.h>
#include <pthread.h>
#include <signal.h>
#include <stdio.h>
#include <string.h>
#include <sys/wait.h>
#include <unistd.h>
#else
/* ABI of the released QNX SH-4 runtime. In particular WNOHANG is 0x40
 * (runtime.so 0xc75e), unlike the host. See tools/build_launcher.py. */
typedef unsigned pthread_t;
extern int pthread_create(pthread_t *, const void *, void *(*)(void *), void *);
extern int pthread_detach(pthread_t);
extern int waitpid(int, int *, int);
extern int kill(int, int);
extern int usleep(unsigned);
extern int getpid(void);
extern int *__get_errno_ptr(void);
extern int snprintf(char *, unsigned, const char *, ...);
extern int strcmp(const char *, const char *);
#define errno (*__get_errno_ptr())
enum { WNOHANG=64, EINTR=4, SIGTERM=15, SIGKILL=9 };
_Static_assert(sizeof(CicFwModuleV1)==28, "SH-4 module ABI");
_Static_assert(offsetof(CicFwHostV1,spawn_logged)==60, "CFW host ABI");
#endif

#define LINK_DIR "/mnt/hbdebug/cicfw/apps/sport-link/" LINK_VERSION
#define LINK_PATH LINK_DIR "/sport-link"
enum { STARTING, RUNNING, RETRYING, STOPPED };
/* HMI callbacks are serialized. Only the worker touches the child PID.
 * Publish completion only after all use of the host and child has ended.
 * An immediate re-open can fail while a removed version is winding down. */
static struct {
    int (*spawn)(void *, const char *, char *const []);
    void *ctx;
    unsigned busy, stop, status;
} link_state;

#define read_flag(k) __atomic_load_n(&link_state.k,__ATOMIC_ACQUIRE)
#define set_flag(k,v) __atomic_store_n(&link_state.k,(v),__ATOMIC_RELEASE)

/* A lost waitable child is no longer ours to signal. */
static int done(int pid)
{
    int status, rc;
    do rc = waitpid(pid, &status, WNOHANG); while (rc < 0 && errno == EINTR);
    return rc != 0;
}

static void supervise(int pid)
{
    while (!read_flag(stop)) {
        if (done(pid)) return;
        usleep(250000);
    }
    if (done(pid)) return;
    kill(pid, SIGTERM);
    for (unsigned i=0; i<50; i++) {
        usleep(20000);
        if (done(pid)) return;
    }
    kill(pid, SIGKILL);
    int status;
    while (waitpid(pid, &status, 0) < 0 && errno == EINTR) {}
}

static void *worker(void *unused)
{
    (void)unused;
    char path[] = LINK_PATH, parent[16];
    char *argv[] = {path,parent,NULL};
    int owner = getpid();
    if (owner > 1 && snprintf(parent,sizeof parent,"%d",owner)>0) {
        /* At most three automatic retries (2, 4 and 8 seconds). */
        for (unsigned i=0; i<4; i++) {
            if (i) {
                set_flag(status,RETRYING);
                for (unsigned n=0; n<(4u<<i) && !read_flag(stop); n++)
                    usleep(250000);
            }
            if (read_flag(stop)) break;
            int pid = link_state.spawn(link_state.ctx,path,argv);
            if (pid <= 1 || pid == owner) continue;
            set_flag(status,RUNNING);
            supervise(pid);
            if (read_flag(stop)) break;
        }
    }
    set_flag(status,STOPPED);
    set_flag(busy,0);
    return NULL;
}

static int start(void)
{
    pthread_t thread;
    set_flag(status,STARTING);
    set_flag(busy,1);
    if (pthread_create(&thread,NULL,worker,NULL)) {
        set_flag(status,STOPPED);
        set_flag(busy,0);
        return -1;
    }
    pthread_detach(thread);
    return 0;
}

static int init(const CicFwHostV1 *host, void **self)
{
    if (!host || !self || read_flag(busy) || host->abi_major!=CICFW_MODULE_ABI_MAJOR ||
        host->struct_size<offsetof(CicFwHostV1,spawn_logged)+sizeof host->spawn_logged ||
        !host->spawn_logged || !host->dir || strcmp(host->dir,LINK_DIR)) return -1;
    link_state.ctx=host->ctx;
    link_state.spawn=host->spawn_logged;
    set_flag(stop,0);
    if (start()) return -1;
    *self=&link_state;
    return 0;
}

static void shutdown_link(void *self)
{
    (void)self;
    set_flag(stop,1);
}

static int rows(void *self, char buf[][CICFW_ROW_MAX], int max)
{
    (void)self;
    if (!buf || max<1) return 0;
    static const char *const labels[] = {
        "Sport Link starting", "Sport Link running",
        "Sport Link retrying", "Sport Link stopped - press to retry"
    };
    snprintf(buf[0],CICFW_ROW_MAX,"%s",labels[read_flag(status)]);
    return 1;
}

static int select_row(void *self, int row)
{
    (void)self;
    if (row==0 && !read_flag(stop) && !read_flag(busy)) (void)start();
    return CICFW_SEL_STAY;
}

__attribute__((visibility("default")))
const CicFwModuleV1 *cicfw_module_query(void)
{
    static const CicFwModuleV1 module = {
        CICFW_MODULE_ABI_MAJOR, sizeof module, init, shutdown_link, rows, select_row, NULL
    };
    return &module;
}
