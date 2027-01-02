/* Run the staged isolated app with the SDK headers and a real Mac LVGL
 * library. Compare the final picture after each theme switch. */
#include "render.h"
#include <cicfw/app.h>
#include <assert.h>
#include <string.h>
#include <stdio.h>
#include <stdlib.h>
#include "bus.h"
static int closed, stall;
extern int fail_font_once;
extern int port_worker(void);
extern int port_ready(void);
extern int port_restart(void);
extern int port_menu(void),port_save_error(void);
extern int port_diagnostics(void);
extern void port_transport(const char *);
extern const char *port_heading(void);
extern const char *port_connection(void),*port_channel(unsigned i);
extern unsigned port_view(void),port_stored(void),port_edit(void);
extern int subscribed,peak_resets,options_bytes,fail_write,options_writes;
extern unsigned char saved_options[];
static uint32_t expected[WIDTH*HEIGHT];
static unsigned checked, local, prepared;
void cfw_exit(void){closed++;}
static uint32_t screen[WIDTH*HEIGHT];
static unsigned flushed;
static void flush(lv_disp_drv_t *d,const lv_area_t *a,lv_color_t *p){
    /* In direct mode the flush argument is the entire framebuffer.
       Measure the active LVGL clip once per invalidated region. */
    const lv_area_t *clip=d->draw_ctx->clip_area;
    flushed+=(clip->x2-clip->x1+1)*(clip->y2-clip->y1+1);
    lv_disp_flush_ready(d);
}
static const CfwApp *api;
extern int port_layout(void);
static void step(int n){
    for(int i=0;i<n&&!closed;i++){
        if(job && !stall)finish();
        now+=20;
        api->data(231,(const unsigned char *)"\0\4\0\0\0\x7c",6);
        api->data(236,(const unsigned char *)"\0\4\x01\x9a",4);
        int have=port_ready() && !port_restart();
        if(have)memcpy(expected,pixels(),sizeof expected);
        int layout=port_layout();
        unsigned view=port_view();
        api->tick(20);
        lv_tick_inc(20);lv_timer_handler();
        if(!closed && have && layout==port_layout() && view==port_view()){
            assert(!memcmp(screen,expected,sizeof screen));
            ++checked;
        }
        if(port_worker())++prepared;
        if(port_ready())++local;
    }
}

/* Count the initial near-black samples using the final LVGL image, not
   a scheduled job. M Track starts on a tinted background. */
static int lit(void){
    for(unsigned i=0;i<WIDTH*HEIGHT;i++){
        uint32_t c=screen[i];
        if(((c>>16)&255)>12 || ((c>>8)&255)>12 || (c&255)>12)return 1;
    }
    return 0;
}

static void send(unsigned key,unsigned steps){
    CicFwKeyEventV1 k={sizeof k,key,steps,1};
    assert(api->key(&k)==1);
    k.pressed=0;assert(!api->key(&k));
}
/* An invalid gear must not be confused with neutral. Compare retained
   images against a fresh render across signal loss and recovery. */
static void readouts(void){
    const int faces[]={0,1,6};
    const int revs[]={-1,0,90,810,6270,12000};
    for(unsigned i=0;i<sizeof faces/sizeof faces[0];++i){
        for(unsigned j=0;j<sizeof revs/sizeof revs[0];++j){
            Snapshot s={0};
            if(revs[j]>=0)publish(&s,RPM,revs[j],0);
            assert(begin_display(faces[i],"live"));
            assert(frame_snapshot(&s,0,1,0,1,1));
            memcpy(expected,pixels(),sizeof expected);
            end_display();
            assert(begin_display(faces[i],"live"));
            publish(&s,GEAR,0,0);
            assert(frame_snapshot(&s,0,1,0,1,1));
            assert(memcmp(expected,pixels(),sizeof expected));
            memcpy(screen,pixels(),sizeof screen);
            for(int trial=0;trial<2;++trial){
                s.item[GEAR].valid=0;
                assert(frame_snapshot(&s,0,1,0,0,1));
                assert(!memcmp(expected,pixels(),sizeof expected));
                s.item[GEAR].valid=1;
                assert(frame_snapshot(&s,0,1,0,0,1));
                assert(!memcmp(screen,pixels(),sizeof screen));
            }
            end_display();
        }
    }
    memset(screen,0,sizeof screen);
    puts("Verified missing RPM, 1-5 digits, gear loss and recovery on three faces.");
}
extern const char *port_label(void);
extern int port_hot_lamp(void);
extern void port_blank_label(void);
static int read_samples(void *context,uint32_t timestamp,Snapshot *out){
    *out=*(Snapshot *)context;
    return 1;
}
static void check_label(Snapshot *raw,uint32_t ms,double intro,int reset,const char *label){
    Snapshot s;
    assert(poll_snapshot((Provider){raw,read_samples},ms,&s));
    assert(frame_snapshot(&s,.02,intro,0,reset,1));
    assert(!strcmp(port_label(),label));
}
/* A missing oil reading cannot establish readiness. Check the labels both
   during the readout hold and after the last engine sample expires. */
static void status_regression(void){
    const int faces[]={1,6};
    for(unsigned f=0;f<sizeof faces/sizeof faces[0];f++){
        int face=faces[f];
        const char *hot=face==1?"OVERHEAT":"HOT";
        Snapshot raw={0};
        assert(begin_display(face,"live"));
        publish(&raw,FUEL,50,0);
        publish(&raw,SPEED,60,0);
        check_label(&raw,0,.54,1,face==1?"SELF TEST":"NO DATA");
        check_label(&raw,20,.55,0,"NO DATA");
        publish(&raw,RPM,0,40);
        check_label(&raw,40,1,0,"OIL --");
        /* Blanking just this label must clear visible ink inside its slot. */
        memcpy(expected,pixels(),sizeof expected);
        port_blank_label();
        const uint32_t *p=pixels();
        int top=face==1?120:340,ink=0;
        for(int i=0;i<WIDTH*HEIGHT;i++)if(expected[i]!=p[i]){
            assert(i%WIDTH>=550 && i%WIDTH<730 && i/WIDTH>=top && i/WIDTH<top+55);
            ++ink;
        }
        assert(ink>100);
        check_label(&raw,541,1,0,"NO DATA");
        publish(&raw,CLT,90,561);
        check_label(&raw,561,1,1,"OIL --");
        publish(&raw,CLT,112,581);
        check_label(&raw,581,1,0,hot);
        publish(&raw,OIL,80,601);
        check_label(&raw,601,1,0,hot);
        check_label(&raw,3602,1,0,"NO DATA");
        publish(&raw,OIL,90,3622);
        check_label(&raw,3622,1,0,"READY");
        publish(&raw,RPM,2500,6600);
        check_label(&raw,6623,1,0,"OIL --");
        check_label(&raw,7101,1,0,"NO DATA");
        for(int mask=0;mask<8;mask++){
            Snapshot s={0};
            if(mask&1)publish(&s,OIL,89,0);
            if(mask&2)publish(&s,CLT,90,0);
            if(mask&4)publish(&s,RPM,3500,0);
            check_label(&s,0,1,1,mask&1?"READY":mask?"OIL --":"NO DATA");
        }
        const int temps[]={49,50,74,75,124,125};
        const char *labels[]={"COLD","WARM UP","WARM UP","READY","READY",hot};
        for(unsigned i=0;i<sizeof temps/sizeof temps[0];i++){
            Snapshot s={0};
            publish(&s,OIL,temps[i],0);
            check_label(&s,0,1,1,labels[i]);
        }
        end_display();
    }
    Snapshot s={0};
    publish(&s,CLT,112,0);
    assert(begin_display(2,"live"));
    assert(frame_snapshot(&s,.02,1,0,1,1) && port_hot_lamp());
    end_display();
    puts("Verified Race and M Track status, signal expiry, recovery and Segment's hot lamp.");
}
/* Repaint the same scene with the path renderer after each fast frame.
   Include polarity changes, overlapping gear glyphs and fractional edges. */
extern void port_repaint(void);
static void cache_regression(void){
    for(int face=1;face<=2;face++){
        assert(begin_display(face,"live"));
        for(int i=0;i<400;i++){
            Snapshot s={0};
            double intro=i<95?i/95.:1.,outro=i<=320?0:(i-320)/79.;
            int rpm=(i*97)%10001;
            if(i>=200&&i<265)rpm=(i%11<6)?8420:6680;
            if(i!=268)publish(&s,RPM,rpm,0);
            if(i>=104&&i<210)publish(&s,GEAR,(i/14)%7+1,0);
            publish(&s,SPEED,i%257,0);
            publish(&s,OIL,i<170?92:145,0);
            publish(&s,CLT,i<220?68:117,0);
            assert(frame_snapshot(&s,i?.02:0,intro,outro,i==0,1));
            memcpy(expected,pixels(),sizeof expected);
            port_repaint();
            if(memcmp(expected,pixels(),sizeof expected)){
                fprintf(stderr,"Cache mismatch on face %d, frame %d\n",face,i);
                abort();
            }
        }
        end_display();
    }
    puts("800 Race and Segment frames matched the full path renderer.");
}
/* Compare the menu after a partial update with a fresh paint, including
   both ends of the dial and multi-step detents. */
static void verify_menu_paint(void){
    assert(port_menu());
    lv_refr_now(NULL);
    memcpy(expected,screen,sizeof screen);
    lv_obj_invalidate(lv_scr_act());
    lv_refr_now(NULL);
    if(memcmp(screen,expected,sizeof screen)){
        for(int i=0;i<WIDTH*HEIGHT;i++){
            if(screen[i]==expected[i])continue;
            fprintf(stderr,"Settings redraw differs at (%d,%d), %08x vs %08x\n",
                    i%WIDTH,i/WIDTH,expected[i],screen[i]);
            abort();
        }
    }
}
static void check_transport(const char *name){
    const char *header=port_heading();
    size_t n=strlen(header),len=strlen(name);
    assert(n>len && !strcmp(header+n-len,name));
    assert(lv_txt_get_width(header,n,&lv_font_montserrat_14,2,LV_TEXT_FLAG_NONE)<=380);
}
static void diagnostic_regression(void){
    unsigned writes=options_writes;
    int face=port_layout();
    /* Before any engine ID, an open failure must still allow the two
       independent CIC events to appear. Use the standard menu path. */
    api->visible(0);finish();
    car=0;
    route_error=CFW_CAR_OPEN+1;
    route_note="; FA open=-1 net=-1";
    port_transport("MOIP");
    api->visible(1);step(105);
    send(CICFW_KEY_UP,1);step(3);
    send(CICFW_KEY_CW,3);send(CICFW_KEY_PUSH,1);step(1);
    assert(port_edit()==UNIT_F);
    static uint32_t menu[WIDTH*HEIGHT];
    memcpy(menu,screen,sizeof screen);
    send(CICFW_KEY_RIGHT,1);step(1);
    assert(port_diagnostics()==1 && !strcmp(port_connection(),"OPEN FAILED  81"));
    check_transport("MOIP");
    for(unsigned i=0;i<7;i++)assert(!strcmp(port_channel(i),i<5?"OFFLINE":"LIVE"));
    verify_menu_paint();
    /* Hold exactly what was on screen. Background polling can recover
       while the owner takes a photo. Navigation cannot edit preferences. */
    send(CICFW_KEY_PUSH,1);step(1);verify_menu_paint();
    assert(port_diagnostics()==2);
    unsigned queries=calls;
    port_transport("MTP03");
    route_error=0;
    route_note="; FA reply=12";
    send(CICFW_KEY_CW,4);send(CICFW_KEY_UP,1);send(CICFW_KEY_DOWN,1);
    flushed=0;
    step(280);
    assert(calls>queries && !flushed && !memcmp(expected,screen,sizeof screen));
    assert(port_edit()==UNIT_F && !strcmp(port_channel(0),"OFFLINE"));
    check_transport("MOIP");
    send(CICFW_KEY_PUSH,1);step(1);
    assert(port_diagnostics()==1 && !strcmp(port_connection(),"OPEN"));
    check_transport("MTP03");
    assert(!strcmp(port_channel(0),"LIVE") && flushed<WIDTH*HEIGHT/2);
    verify_menu_paint();
    flushed=0;step(55);assert(!flushed);
    /* Transport alone can change. Refresh the heading only, and make sure
       shorter labels erase the previous ink without clipping the hold tag. */
    const char *routes[]={"MTP03 TRY",NULL,"MOIP"};
    for(unsigned i=0;i<3;++i){
        flushed=0;port_transport(routes[i]);step(26);
        check_transport(routes[i]?routes[i]:"--");
        /* LVGL expands each side of the invalidation area by 5 px. */
        assert(flushed && flushed<=390*52);
        verify_menu_paint();
    }
    /* Expired engine samples change only the affected cells. */
    flushed=0;stall=1;step(55);stall=0;
    assert(!strcmp(port_channel(0),"STALE") && flushed && flushed<WIDTH*HEIGHT/4);
    verify_menu_paint();
    step(55);assert(!strcmp(port_channel(0),"LIVE"));
    verify_menu_paint();
    send(CICFW_KEY_BACK,1);step(1);
    assert(port_menu() && !port_diagnostics() && !memcmp(screen,menu,sizeof menu));
    send(CICFW_KEY_RIGHT,1);step(1);send(CICFW_KEY_LEFT,1);step(1);
    assert(!port_diagnostics() && !memcmp(screen,menu,sizeof menu));
    send(CICFW_KEY_RIGHT,1);step(1);send(CICFW_KEY_PUSH,1);step(1);
    api->visible(0);finish();api->visible(1);step(110);
    assert(!port_diagnostics() && !port_menu() && !port_stored() && options_writes==writes);
    assert(!closed && port_layout()==face && !port_view());
    puts("Diagnostics passed live recovery, hold, differential paint, stale data, BACK and camera takeover.");
}
static void settings_regression(void){
    enum { ALL_VIEWS=64 };
    assert(!port_view() && !subscribed && !port_stored() && !options_writes);
    /* Opening the panel waits for the preceding worker draw. Closing
       restores every pixel, including gauges that would otherwise hold. */
    for(int i=0;i<30 && !port_worker();++i)step(1);
    assert(port_worker());
    send(CICFW_KEY_UP,1);
    stall=1;step(3);assert(!port_menu());
    stall=0;step(3);
    assert(port_menu() && !port_worker() && memcmp(screen,pixels(),sizeof screen));
    assert((screen[0]&0xffffff)==0x080a0d && (screen[WIDTH-1]&0xffffff)==0x080a0d);
    assert((screen[48*WIDTH+459]&0xffffff)==0xff9248);
    if(getenv("SETTINGS_SCREEN")){
        FILE *f=fopen(getenv("SETTINGS_SCREEN"),"wb");
        assert(f && fwrite(screen,1,sizeof screen,f)==sizeof screen);
        fclose(f);
    }
    unsigned max_pixels=0;
    for(unsigned i=1;i<=8;i++){
        flushed=0;
        send(CICFW_KEY_CW,1);step(1);
        lv_refr_now(NULL);
        assert(flushed && flushed<WIDTH*HEIGHT/2);
        if(flushed>max_pixels)max_pixels=flushed;
        verify_menu_paint();
    }
    for(unsigned i=0;i<8;i++){
        send(CICFW_KEY_CCW,3);step(1);
        verify_menu_paint();
    }
    puts("All eight menu positions passed incremental redraw checks.");
    printf("Maximum single-detent redraw %u pixels.\n",max_pixels);
    send(CICFW_KEY_PUSH,1);step(1);
    assert(port_edit()==UNIT_US);
    verify_menu_paint();
    memcpy(expected,pixels(),sizeof expected);
    send(CICFW_KEY_BACK,1);step(1);
    assert(!port_menu() && !options_writes && !memcmp(screen,expected,sizeof expected));
    step(3);
    /* Every field has a separate toggle. Rotate back from the preset
       to apply. A cancelled or failed write must leave the old file. */
    send(CICFW_KEY_UP,1);step(2);
    unsigned flags=0;
    static const unsigned bits[]={UNIT_MPH,UNIT_MILES,UNIT_F,UNIT_GAL,UNIT_PSI,ALL_VIEWS};
    for(unsigned i=0;i<6;i++){
        send(CICFW_KEY_CW,1);send(CICFW_KEY_PUSH,1);step(1);
        flags|=bits[i];
        assert(port_edit()==flags);
        verify_menu_paint();
    }
    send(CICFW_KEY_CW,1);
    reject_job=1;send(CICFW_KEY_PUSH,1);step(1);reject_job=0;
    assert(port_menu() && port_save_error() && !options_writes && !subscribed);
    verify_menu_paint();
    fail_write=1;send(CICFW_KEY_PUSH,1);step(2);fail_write=0;
    assert(port_menu() && port_save_error() && !options_writes && !subscribed);
    verify_menu_paint();
    send(CICFW_KEY_PUSH,1);step(1);
    assert(!port_menu() && !port_view() && port_stored()==flags && options_writes==1 && subscribed);
    step(79);assert(!port_view());
    step(1);assert(port_view()==UNIT_US);
    step(115);assert(!closed && lit());
    saved_options[3]^=UNIT_F;
    assert(!port_stored());
    saved_options[3]^=UNIT_F;
    options_bytes--;assert(!port_stored());options_bytes++;assert(port_stored()==flags);
    send(CICFW_KEY_UP,1);step(2);
    send(CICFW_KEY_PUSH,1);assert(port_edit()==ALL_VIEWS);
    send(CICFW_KEY_CCW,2);send(CICFW_KEY_PUSH,1);
    assert(!port_edit());
    send(CICFW_KEY_CW,1);send(CICFW_KEY_PUSH,1);step(190);
    assert(!closed && !port_view() && !port_stored() && !subscribed && options_writes==2);
    /* A save is atomic. A camera takeover during an in-progress unit
       transition or a pending write must preserve the applied choice. */
    send(CICFW_KEY_UP,1);step(2);
    send(CICFW_KEY_CW,3);send(CICFW_KEY_PUSH,1);
    send(CICFW_KEY_CW,4);send(CICFW_KEY_PUSH,1);step(12);
    assert(port_stored()==UNIT_F && !port_view());
    api->visible(0);finish();api->visible(1);step(110);
    assert(port_view()==UNIT_F && !subscribed);
    send(CICFW_KEY_UP,1);step(2);
    send(CICFW_KEY_CW,3);send(CICFW_KEY_PUSH,1);
    send(CICFW_KEY_CW,4);send(CICFW_KEY_PUSH,1);
    assert(port_stored()==UNIT_F);
    api->visible(0);finish();api->visible(1);step(110);
    assert(!port_view() && !port_stored() && options_writes==4);
    /* An unfinished edit cannot leak through camera takeover or BACK. */
    send(CICFW_KEY_UP,1);step(2);send(CICFW_KEY_PUSH,1);
    api->visible(0);finish();api->visible(1);step(110);
    assert(!port_menu() && !port_view() && !port_stored());
    /* Push switches the current face. All six rotary positions remain
       in Turbo until the owner pushes again. */
    int initial=port_layout();
    send(CICFW_KEY_PUSH,1);step(79);
    assert(!port_view() && !subscribed);
    step(1);assert(port_view()==VIEW_TURBO && subscribed && port_layout()==initial);
    step(110);send(CICFW_KEY_DOWN,1);assert(peak_resets==1 && !closed);
    unsigned layouts=0;
    for(int i=0;i<6;i++){
        send(CICFW_KEY_CW,1);step(190);
        assert(port_view()==VIEW_TURBO && subscribed && lit() && !closed);
        layouts|=1u<<port_layout();
    }
    assert(layouts==0x6f && port_layout()==initial);
    send(CICFW_KEY_PUSH,1);step(190);
    assert(!port_view() && !subscribed && port_layout()==initial && !closed);
    puts("Verified all six Turbo positions, peak controls, settings ownership, persistence and write failures.");
}
int main(void){
    status_regression();
    cache_regression();
    readouts();
    static lv_disp_draw_buf_t b;static lv_disp_drv_t d;
    lv_init();lv_disp_draw_buf_init(&b,screen,NULL,WIDTH*HEIGHT);lv_disp_drv_init(&d);
    d.hor_res=WIDTH;d.ver_res=HEIGHT;d.draw_buf=&b;d.direct_mode=1;d.flush_cb=flush;
    assert(lv_disp_drv_register(&d));api=cfw_app_query();
    assert(api && api->start && !api->start() && !api->open(NULL,WIDTH,HEIGHT));
    api->visible(1);step(180);
    const int ids[]={0,1,2,3,5,6};
    int dark[6]={0};
    for(int i=0;i<18;i++){
        assert(port_layout()==ids[i%6] && !closed);
        assert(checked>0 && prepared>0);
        if(i<6 && getenv("SCREENS")){
            char file[512];
            snprintf(file,sizeof file,"%s/%d.bgra",getenv("SCREENS"),i);
            FILE *f=fopen(file,"wb");
            assert(f && fwrite(screen,1,sizeof screen,f)==sizeof screen);
            fclose(f);
        }
        send(CICFW_KEY_CW,1);
        if(i%3==0){send(CICFW_KEY_CCW,2);send(CICFW_KEY_CW,2);}
        step(79);
        assert(port_layout()==ids[i%6]);
        step(1);
        assert(!closed && port_layout()==ids[(i+1)%6] && (port_worker() || port_ready()));
        /* Repeat every switch with the worker held at the exact handoff.
           A normal fade starts showing pixels on the first or second tick. */
        stall=i>=6 && i<12;
        int blank=0;
        unsigned inline_before=local;
        for(int j=0;j<25;j++){
            if(!lit())++blank;
            step(1);
        }
        if(stall)assert(local>=inline_before+24);
        assert(blank<=2);
        if(i<6)dark[i]=blank;
        else assert(blank==dark[i%6]);
        stall=0;step(105);
    }
    puts("All six transitions matched normal blackout lengths with a 500 ms worker stall.");
    /* If the worker has already claimed the switch, the app must wait
       for its completion. Delay only the completion, not the draw. */
    send(CICFW_KEY_CW,1);step(80);
    assert(job && port_worker() && port_layout()==1);
    pending=1;job(arg);pending=0;
    stall=1;step(3);
    assert(port_worker() && !port_ready());
    deliver_one();stall=0;step(130);
    assert(!closed && lit());
    /* Reject the switch job itself. The synchronous path still works. */
    send(CICFW_KEY_CCW,1);step(79);
    reject_job=1;step(5);reject_job=0;
    assert(port_layout()==0 && !port_worker() && lit());
    step(130);
    /* Fail the first font open on a new face. The prior face must return
       without resetting the connection or blocking the next switch. */
    unsigned routes=route_calls;
    send(CICFW_KEY_CW,1);step(79);
    fail_font_once=1;step(155);
    assert(!fail_font_once && !closed && port_layout()==0 && lit() && route_calls==routes);
    puts("Recovered from a missing theme font without restarting diagnostics.");
    send(CICFW_KEY_CCW,1);step(220);assert(port_layout()==6);
    api->visible(0);finish();api->visible(1);step(180);
    /* Hold a query in the queue after its preceding draw completes.
       During the stall every frame must still be rendered and committed. */
    for(int i=0;i<12 && !queued;++i)step(1);
    assert(job && queued && port_worker());
    finish_one();
    assert(port_ready() && job && !queued);
    stall=1;
    unsigned old=local;
    step(200);
    assert(job && !closed && local==old+200);
    assert(!memcmp(screen,pixels(),sizeof screen));
    /* A completion for the old view cannot leak into its replacement. */
    api->visible(0);api->visible(1);
    car=3;stall=0;step(150);assert(!closed);
    /* An outstanding drawing job may span multiple frame opportunities. */
    assert(port_worker());
    stall=1;
    memcpy(expected,screen,sizeof screen);
    step(3);
    assert(!memcmp(screen,expected,sizeof screen));
    api->visible(0);api->visible(1);
    stall=0;step(180);
    reject_job=1;
    old=local;
    step(10);
    assert(local==old+10 && !closed);
    reject_job=0;
    settings_regression();
    diagnostic_regression();
    send(CICFW_KEY_BACK,1);step(100);assert(closed==1);
    assert(checked>4000);
    printf("Verified %u presentations, %u worker ticks and %u inline ticks\n",checked,prepared,local);
    api->stop();finish();puts("Passed 21 successful switches, rotary inputs, hide/show, BACK and shutdown.");
}
