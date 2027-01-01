/* A QNX name handshake or deferred server unblock can outlast TimerTimeout.
 * The existing daemon accept loop watches only individual native IPC calls.
 * Never hold this mutex across an OS call into the channel. */
#include <pthread.h>
static pthread_mutex_t gate = PTHREAD_MUTEX_INITIALIZER;
static int waiting_for_channel;
static cicfw_u32 channel_limit;

static void hybrid_begin(cicfw_u32 until)
{
    pthread_mutex_lock(&gate);
    channel_limit = until + 3000u;
    waiting_for_channel = 1;
    pthread_mutex_unlock(&gate);
}

static int hybrid_end(int result)
{
    pthread_mutex_lock(&gate);
    waiting_for_channel = 0;
    pthread_mutex_unlock(&gate);
    return result;
}

int hybrid_stalled(void)
{
    int expired;
    pthread_mutex_lock(&gate);
    expired = waiting_for_channel && left_ms(channel_limit) <= 0;
    pthread_mutex_unlock(&gate);
    return expired;
}

static int native_write(Byte *data, unsigned n, cicfw_u32 deadline)
{
    hybrid_begin(deadline);
    return hybrid_end(channel_send(data,n,deadline));
}

static void native_close(void)
{
    hybrid_begin(cicfw_clock_ms()+1000u);
    channel_close();
    (void)hybrid_end(0);
    native.owner = 0;
}
