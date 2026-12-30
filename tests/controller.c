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
static uint32_t expected[WIDTH*HEIGHT];
static unsigned checked, local, prepared;
void cfw_exit(void){closed++;}
static uint32_t screen[WIDTH*HEIGHT];
static void flush(lv_disp_drv_t *d,const lv_area_t *a,lv_color_t *p){lv_disp_flush_ready(d);}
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
        api->tick(20);
        lv_tick_inc(20);lv_timer_handler();
        if(!closed && have && layout==port_layout()){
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
int main(void){
    status_regression();
    cache_regression();
    readouts();
    static lv_disp_draw_buf_t b;static lv_disp_drv_t d;
    lv_init();lv_disp_draw_buf_init(&b,screen,NULL,WIDTH*HEIGHT);lv_disp_drv_init(&d);
    d.hor_res=WIDTH;d.ver_res=HEIGHT;d.draw_buf=&b;d.direct_mode=1;d.flush_cb=flush;
    assert(lv_disp_drv_register(&d));api=cfw_app_query();assert(api&&!api->open(NULL,WIDTH,HEIGHT));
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
    send(CICFW_KEY_BACK,1);step(100);assert(closed==1);
    assert(checked>4000);
    printf("Verified %u presentations, %u worker ticks and %u inline ticks\n",checked,prepared,local);
    api->stop();finish();puts("Passed 21 successful switches, rotary inputs, hide/show, BACK and shutdown.");
}
