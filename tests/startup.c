/* Each scenario starts a fresh app and a real direct-mode LVGL screen.
   Hold delivery of work or completion separately. Time is simulated, including
   a 32-bit clock rollover. A lit buffer is not a physical scanout receipt. */
#include "render.h"
#include <cicfw/app.h>
#include <assert.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "bus.h"

static const CfwApp *api;
static uint32_t screen[WIDTH*HEIGHT], output[WIDTH*HEIGHT];
static unsigned exits, full, displays, first_light, tick, drop_until;
extern int port_worker(void);
extern unsigned font_reads;
void cfw_exit(void){++exits;}

static void flush(lv_disp_drv_t *d,const lv_area_t *a,lv_color_t *p){
    if(lv_disp_flush_is_last(d)){
        lv_disp_t *v=lv_disp_get_default();
        unsigned left=WIDTH,top=HEIGHT,right=0,bottom=0;
        for(unsigned i=0;i<v->inv_p;i++)if(!v->inv_area_joined[i]){
            const lv_area_t *r=v->inv_areas+i;
            if(r->x1<left)left=r->x1;
            if(r->x2+1>right)right=r->x2+1;
            if(r->y1<top)top=r->y1;
            if(r->y2+1>bottom)bottom=r->y2+1;
        }
        assert(left<right && right<=WIDTH && top<bottom && bottom<=HEIGHT);
        if(!left && !top && right==WIDTH && bottom==HEIGHT)full++;
        /* Model an early display handoff that accepts a transfer but
           never applies it. This fault is injected outside the app. */
        if(tick>drop_until){
            for(unsigned y=top;y<bottom;++y){
                unsigned k=y*WIDTH+left;
                memcpy(output+k,screen+k,4*(right-left));
            }
        }
        ++displays;
    }
    lv_disp_flush_ready(d);
}
static int offline(unsigned target,const CfwCarStep *step,unsigned n,CfwCarReply *r){
    r->nrc=CFW_CAR_OPEN+1;
    return -1;
}
static int lit(const uint32_t *buffer){
    for(unsigned i=0;i<WIDTH*HEIGHT;++i)
        if(buffer[i]&0xf0f0f0u)return 1;
    return 0;
}
static void advance(unsigned ms,int hold){
    if(job && !hold)finish();
    now+=ms;tick++;
    api->tick(ms);
    if(!exits){
        lv_tick_inc(ms);lv_timer_handler();
        if(!first_light && lit(screen))first_light=tick;
    }
}
static void steps(unsigned n,int hold){
    while(n-- && !exits)advance(20,hold);
}
int main(int argc,char **argv){
    assert(argc==2);
    const char *mode=argv[1];
#define CASE(s) (!strcmp(mode,s))
    int abandoned=CASE("owned-timeout");
    static lv_disp_draw_buf_t b;
    static lv_disp_drv_t d;
    now=0xffffff00u;
    api=cfw_app_query();
    route_error=CFW_CAR_OPEN+1;route_note="; FA open=-1 net=-1";fixture=offline;
    if(api->start)assert(!api->start());
    lv_init();lv_disp_draw_buf_init(&b,screen,NULL,WIDTH*HEIGHT);lv_disp_drv_init(&d);
    d.hor_res=WIDTH;d.ver_res=HEIGHT;d.draw_buf=&b;d.direct_mode=1;d.flush_cb=flush;
    assert(lv_disp_drv_register(&d));
    assert(!api->open(NULL,WIDTH,HEIGHT));
    if(CASE("hidden")){
        steps(450,0);assert(!job && !exits && !route_calls);tick=0;
    }
    if(CASE("early-loss"))drop_until=82;
    if(CASE("refused"))reject_job=1;
    api->visible(1);steps(1,0);
    if(CASE("queued") || CASE("resume")){
        if(CASE("resume")){
            api->visible(0);steps(440,1);assert(!exits);
            api->visible(1);first_light=tick=0;
        }
        assert(job && port_worker());
        steps(450,1);
    }else if(CASE("switch-timeout")){
        steps(150,0);
        assert(first_light && !exits);
        CicFwKeyEventV1 turn={sizeof turn,CICFW_KEY_CW,1,1};
        assert(api->key(&turn));
        steps(85,0);
        assert(job && port_worker());
        pending=1;job(arg);pending=0;
        unsigned held=tick;
        steps(450,1);
        assert(exits==1 && tick-held>=400 && tick-held<=410);
        printf("switch-timeout waited=%u ms before returning fullscreen\n",20*(tick-held));
        api->visible(0);api->stop();return 0;
    }else if(CASE("mid-fade")){
        steps(20,0);assert(job && port_worker());
        unsigned before=displays;
        steps(450,1);
        assert(displays>before+10);
    }else if(CASE("diagnosis")){
        assert(job && queued);finish_one();steps(450,1);
    }else if(CASE("owned-release") || abandoned || CASE("slow-tick")){
        /* The renderer owns this frame. Defer the completion callback. */
        assert(job && port_worker());pending=1;job(arg);pending=0;
        if(CASE("slow-tick"))advance(8200,1);
        else steps(abandoned?450:40,1);
        assert(port_worker() && !lit(screen));
        if(!abandoned)deliver_one();
    }else if(CASE("irregular")){
        advance(480,0);advance(1020,0);advance(645,0);
    }else assert(CASE("normal") || CASE("early-loss") || CASE("refused") || CASE("hidden"));
    if(!abandoned && tick<180)steps(180-tick,0);
    int match=!memcmp(screen,output,sizeof screen);
    printf("%s ticks=%u first_lit=%u output_lit=%d transfer_match=%d full=%u exits=%u font_reads=%u\n",
           mode,tick,first_light,lit(output),match,full,exits,font_reads);
    fflush(stdout);
    if(abandoned){
        assert(exits==1 && tick>=400 && tick<=410);
        api->visible(0);api->stop();return 0;
    }
    assert(!exits && lit(screen) && lit(output) && match && first_light);
    if(CASE("queued") || CASE("resume") || CASE("diagnosis"))assert(first_light<=4);
    /* Late callbacks must retire without replaying, corrupting or losing frames. */
    reject_job=0;
    unsigned transfers=full;
    steps(50,0);
    assert(!exits && lit(screen) && !memcmp(screen,output,sizeof screen));
    assert(full==transfers);
    api->visible(0);finish();api->stop();
    return 0;
}
