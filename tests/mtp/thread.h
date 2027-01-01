/* Host-only subprocess cases. Run the production watchdog on a real thread
   while the main thread blocks at a mocked OS call. The clock is virtual
   and belongs exclusively to the worker once pthread_create succeeds. */
#include <pthread.h>
#include <unistd.h>

enum { SERIAL, BLOCK_LOG, BLOCK_OPEN, BLOCK_USB, CLOCK_FAULT, SLEEP_FAULT, LATE_START };
static int mode;
static pthread_t owner;
static pthread_mutex_t gate=PTHREAD_MUTEX_INITIALIZER;
static pthread_cond_t release=PTHREAD_COND_INITIALIZER;
static int blocked;
static unsigned elapsed;
static int worker(void) {
    return mode && !pthread_equal(owner,pthread_self());
}
static void *guard_main(void *arg) {
    assert(!arg);
    assert(!pthread_mutex_lock(&gate));
    while (!blocked) assert(!pthread_cond_wait(&release,&gate));
    assert(!pthread_mutex_unlock(&gate));
    m.guard(0);
    abort();
}
static void stall(void) {
    assert(!pthread_mutex_lock(&gate));
    blocked=1;
    assert(!pthread_cond_signal(&release));
    assert(!pthread_mutex_unlock(&gate));
    sleep(5); /* A missing watchdog must fail rather than hang the suite. */
    abort();
}
static void thread_finish(int status) {
    if (worker()) {
        assert(mode!=LATE_START && status==124 && blocked);
        assert(elapsed==((mode==CLOCK_FAULT || mode==SLEEP_FAULT) ? 0u : 30000u));
    } else {
        assert(mode==LATE_START && !status && !blocked);
        assert(m.saved && !m.rx && !m.tx && !m.file.open && strstr(m.usb,"result=RPM_OK"));
    }
    _exit(status);
}
