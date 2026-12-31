/* Single frame in flight. The app owns front and is its only writer.
 * During preparation the renderer reads the committed frame for comparisons.
 * CFW returns ownership of the renderer via a job completion on the app thread.
 * No LVGL operations happen on the worker. */
#ifndef SPORT_PRESENT_H
#define SPORT_PRESENT_H
#include <cicfw/app.h>
#include <string.h>
#include "render.h"
#include "damage.h"
typedef struct {
    uint32_t *front;
    Damage changes[DAMAGE_MAX];
    Snapshot input;
    double dt, in, out;
    int count, first, busy, ready, failed;
    /* Optional launch timing follows the snapshot's ownership. The app
       reads it only after completion, never from a running worker. */
    int trace;
    uint32_t queued_at,draw_at,done_at;
    /* Only the app thread touches dispatch. The short lock protects
       unclaimed while the queued callback and the app race to claim it. */
    enum { NO_DRAW_JOB, DRAW_QUEUED, DRAW_TAKEN } dispatch;
    int unclaimed;
} Display;
/* The isolated app owns one opaque LVGL screen in stock direct mode.
 * Keep LVGL's normal redraw list, flush and CFW presentation. The app
 * thread updates the permanent draw buffer before invalidation. Prevent
 * the empty root widget from erasing that same buffer during refresh. */
static void preserve_display(lv_event_t *event){
    lv_event_stop_processing(event);
}
static lv_obj_t *connect_display(Display *q){
    lv_disp_t *d=lv_disp_get_default();
    lv_disp_drv_t *v=d?d->driver:NULL;
    lv_disp_draw_buf_t *b=v?v->draw_buf:NULL;
    if(!b || !v->direct_mode || v->full_refresh || v->screen_transp ||
       b->buf2 || !b->buf1 || b->buf_act!=b->buf1 || b->size!=WIDTH*HEIGHT ||
       v->hor_res!=WIDTH || v->ver_res!=HEIGHT || sizeof(lv_color_t)!=4)return NULL;
    lv_obj_t *screen=lv_scr_act();
    if(!screen || lv_obj_get_child_cnt(screen))return NULL;
    if(!lv_obj_add_event_cb(screen,preserve_display,
        (lv_event_code_t)(LV_EVENT_PREPROCESS|LV_EVENT_DRAW_MAIN),NULL))return NULL;
    if(!lv_obj_add_event_cb(screen,preserve_display,
        (lv_event_code_t)(LV_EVENT_PREPROCESS|LV_EVENT_COVER_CHECK),NULL))return NULL;
    lv_obj_remove_style_all(screen);
    q->front=b->buf1;
    return screen;
}
static void prepare(void *arg){
    Display *q=arg;
    if(q->trace)q->draw_at=cfw_time_ms();
    q->failed=!frame_snapshot(&q->input,q->dt,q->in,q->out,q->first,1);
    if(!q->failed){
        q->count=q->first ? display_initial_damage(q->changes,pixels()) :
            display_damage_retained(q->changes,pixels(),q->front,display_damage_mask());
    }
    if(q->trace)q->done_at=cfw_time_ms();
}
static void prepared(void *arg){
    Display *q=arg;
    q->busy=0;
    q->ready=1;
}
/* Keep the normal worker schedule on launch, resume and switches. If it hasn't started
   by the next tick, the app may draw that same snapshot. A worker that
   already owns the renderer is never interrupted. No drawing under lock. */
static int claim_draw(Display *q){
    cfw_lock();
    int won=q->unclaimed;
    q->unclaimed=0;
    cfw_unlock();
    return won;
}
static void queued_draw(void *arg){
    if(claim_draw(arg))prepare(arg);
}
static void queued_draw_done(void *arg){
    Display *q=arg;
    if(q->dispatch==DRAW_QUEUED)prepared(q);
    q->dispatch=NO_DRAW_JOB;
}
static void recover_queued_draw(Display *q){
    if(q->dispatch!=DRAW_QUEUED || !claim_draw(q))return;
    q->dispatch=DRAW_TAKEN;
    prepare(q);
    prepared(q);
}
static void schedule_frame(Display *q,const Snapshot *s,double dt,double in,double out,
                           int first,int worker_available,int recoverable){
    q->input=*s;
    q->dt=dt;q->in=in;q->out=out;q->first=first;
    q->busy=1;
    /* After a takeover the old callback must retire before this slot
       can be reused. Until then the app can continue rendering inline. */
    if(worker_available && q->dispatch==NO_DRAW_JOB){
        if(recoverable){
            q->dispatch=DRAW_QUEUED;
            q->unclaimed=1;
            if(!cfw_job(queued_draw,queued_draw_done,q))return;
            q->dispatch=NO_DRAW_JOB;
        }else if(!cfw_job(prepare,prepared,q))return;
    }
    /* Never queue a frame behind a blocking diagnostic query. If the queue
       is full, or a read is pending, the app itself prepares this frame. */
    prepare(q);
    prepared(q);
}
static int present(Display *q,lv_obj_t *image){
    if(!q->ready)return 1;
    q->ready=0;
    if(q->failed)return 0;
    const uint32_t *data=pixels();
    int count=q->count;
    for(int j=0;j<count;j++){
        Damage r=q->changes[j];
        for(int y=r.y;y<r.bottom;y++){
            int x=WIDTH*y+r.x;
            memcpy(q->front+x,data+x,(r.right-r.x)*sizeof *data);
        }
        lv_area_t box={r.x,r.y,r.right-1,r.bottom-1};
        lv_obj_invalidate_area(image,&box);
    }
    return 1;
}
#endif
