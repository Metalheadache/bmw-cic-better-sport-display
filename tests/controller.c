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
    cache_regression();
    readouts();
    static lv_disp_draw_buf_t b;static lv_disp_drv_t d;
    lv_init();lv_disp_draw_buf_init(&b,screen,NULL,WIDTH*HEIGHT);lv_disp_drv_init(&d);
    d.hor_res=WIDTH;d.ver_res=HEIGHT;d.draw_buf=&b;d.direct_mode=1;d.flush_cb=flush;
    assert(lv_disp_drv_register(&d));api=cfw_app_query();assert(api&&!api->open(NULL,WIDTH,HEIGHT));
    api->visible(1);step(180);
    const int ids[]={0,1,2,3,5,6};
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
        step(210);
    }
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
    api->stop();finish();puts("Passed 19 switches, rotary inputs, hide/show, BACK and shutdown.");
}
