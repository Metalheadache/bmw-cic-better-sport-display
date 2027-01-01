#define HYBRID_SOAK 1
static unsigned expected;
#define main channel_fixture_main
#include "channel_dispatch.c"
#undef main


void advance_channel(unsigned now, int drop, unsigned rpm)
{
    /* A registration takes 1200 virtual ms. Do not rewind time on the
     * next tick. New calls queue behind the registration as in the worker. */
    if (!io.opens || (int)(now-io.now)>0) io.now=now;
    if (io.status < 0) {
        /* The mock generated the response just as its handle broke. Discard
         * it only after the service has closed both ends of that session. */
        assert(!io.rx && !io.tx && io.bytes == 19);
        io.bytes = 0;
    }
    assert(!io.bytes && !io.timeout);
    io.status=drop ? -1 : 0;
    expected=rpm;
}
void channel_done(unsigned recoveries)
{
    assert(io.closed==io.acquired && io.opens==io.acquired);
    assert(registrations==recoveries+1 && !native.owner && !io.timeout);
}
