/* One simulated hour of the pinned service worker on the native route.
 * Real CFW run()/exchange(), mocked IPC. No TCP clients or wall-clock pacing. */
#define main stock_service_main
#include "src/diag/diagd.c"
#undef main
#include <assert.h>
#include <stdio.h>

extern void advance_channel(unsigned ms, int drop, unsigned rpm);
extern void channel_done(unsigned recoveries);

int main(void)
{
    static CicFwMoip m;
    static Job job;
    Answer a;
    unsigned tick, missing = 0, good = 0, wraps = 0;
    unsigned prev;
    m.sock = second.sock = -1;
    route.mode = NATIVE;
    job.client = 1;
    job.size = 6;
    job.key[0] = 0x12;
    job.key[1] = 1;
    job.key[2] = 3;
    job.key[3] = 0x22;
    job.key[4] = 0xf4;
    job.key[5] = 0x0c;
    job.timeout = 160;
    advance_channel(0xfffe0000u,0,700);
    prev = cicfw_clock_ms();
    for (tick=0; tick<72000u; ++tick) {
        unsigned rpm = 700u + (tick*7u)%7400u;
        int drop = tick%12000 == 6000;
        unsigned now = 0xfffe0000u + tick*50u;
        if (now < prev) wraps++;
        prev = now;
        advance_channel(now,drop,rpm);
        run(&m,&job,&a);
        if (drop) {
            assert(a.result==-1 && m.sock<0);
            ++missing;
        } else {
            assert(a.result==0 && a.size==5 && a.bytes[0]==0x62 &&
                   a.bytes[1]==0xf4 && a.bytes[2]==0x0c);
            assert((unsigned)(a.bytes[3]*256+a.bytes[4])==rpm*4u);
            assert(route.active && route.verified);
            ++good;
        }
        assert(!hybrid_stalled());
    }
    cicfw_moip_close(&m);
    channel_done(missing);
    assert(wraps==1 && missing==6 && good==71994);
    printf("72,000 native worker reads with one counter wrap, six forced channel losses, six recoveries and %u matched values.\n",good);
}
