/* Exercise the production draw handoff with a real worker thread.
   A small numbered draw stands in for the renderer to vary scheduling
   over many iterations. The LVGL checks in controller.c cover pixels. */
#include <assert.h>
#include <pthread.h>
#include <sched.h>
#include <stdio.h>
#include <stdatomic.h>
#include <stdint.h>
#include "present.h"
#include "host_jobs.h"

enum { FRAMES = 150000 };
static pthread_t app_thread;
static atomic_int draws, inside, last, worker;
uint32_t cfw_time_ms(void){return 0;}

int frame_snapshot(const Snapshot *s, double dt, double in, double out, int reset, int paint){
    assert(!atomic_exchange(&inside,1));
    int id=(int)dt;
    assert(id==atomic_fetch_add(&draws,1)+1);
    assert(s->item[RPM].timestamp==(unsigned)id);
    if(!pthread_equal(pthread_self(),app_thread))atomic_fetch_add(&worker,1);
    if(id%9==0)sched_yield();
    assert(s->item[RPM].timestamp==(unsigned)id);
    atomic_store(&last,id);
    atomic_store(&inside,0);
    return 1;
}
static uint32_t white=0xffffffffu;
const uint32_t *pixels(void){return &white;}
const unsigned *display_damage_mask(void){return NULL;}
int display_damage_retained(Damage *o,const uint32_t *p,const uint32_t *q,const unsigned *m){
    return atomic_load(&last);
}

int main(void){
    Display q={0};
    Snapshot s={0};
    int inline_frames=0;
    app_thread=pthread_self();
    for(int i=1;i<=FRAMES;++i){
        s.item[RPM].timestamp=i;
        assert(!q.busy && !q.ready);
        /* Interleave switch draws with ordinary jobs and a busy worker. */
        schedule_frame(&q,&s,i,1,0,0,i%17!=0,i%100<91);
        if(!q.busy)inline_frames++;
        if(i%4>1)sched_yield();
        if(q.busy)recover_queued_draw(&q);
        if(i%10==0)sched_yield();
        while(q.busy){finish_jobs();sched_yield();}
        assert(q.ready && q.count==i && !q.failed && atomic_load(&last)==i);
        q.ready=0;
        /* A late callback may retire a slot but cannot replay a frame. */
        if(i%3!=0)finish_jobs();
        assert(!q.ready);
    }
    while(q.dispatch!=NO_DRAW_JOB){finish_jobs();sched_yield();}
    assert(!q.ready && !q.busy && atomic_load(&draws)==FRAMES);
    pthread_mutex_lock(&job_lock);
    assert(job_done==job_end && job_run==job_done);
    cancelled=1;
    pthread_cond_broadcast(&job_ready);
    pthread_mutex_unlock(&job_lock);
    pthread_join(job_thread,NULL);
    int threaded=atomic_load(&worker);
    assert(threaded>0 && inline_frames>0);
    printf("%d ordered draws, %d worker, %d takeovers, %d inline, %u jobs retired.\n",
           FRAMES,threaded,FRAMES-threaded-inline_frames,inline_frames,job_done);
}
