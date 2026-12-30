#include "src/present.h"
#include "live/provider.h"
#include "prefs.h"
static Display work;
static lv_obj_t *canvas;
static uint32_t timeline,last;
static int active,first,started,selected,requested,closing,restart;
static const unsigned char themes[]={0,1,2,3,5,6};
static uint32_t fading;
static unsigned view,requested_view,previous_view;
static int changing(void){
    return requested!=selected || requested_view!=view;
}
static void subscribe(void){
    live_turbo((view&VIEW_TURBO) || (prefs.saved&CAPTURE_ALL));
}
/* Index of the last face while a replacement fades in. No second scene in RAM. */
static int previous_face=-1;
static int on_key(const CicFwKeyEventV1 *event){
    if(!event||!event->pressed||!active)return 0;
    if(prefs.open || prefs.panel){
        if(prefs.open && (prefs.panel || event->key==CICFW_KEY_BACK))preferences_key(event);
        return 1;
    }
    if(event->key==CICFW_KEY_BACK){
        if(closing){cfw_exit();return 1;}
        closing=1;fading=timeline;return 1;
    }
    if(closing)return 0;
    if(event->key==CICFW_KEY_UP){
        if(!changing() && !prefs.saving)start_preferences();
        return 1;
    }
    if(event->key==CICFW_KEY_DOWN && (view&VIEW_TURBO)){
        live_reset_peak();
        return 1;
    }
    if(event->key==CICFW_KEY_PUSH){
        if(!changing())fading=timeline;
        requested_view^=VIEW_TURBO;
        return 1;
    }
    if(event->key!=CICFW_KEY_CW&&event->key!=CICFW_KEY_CCW)return 0;
    unsigned steps=event->steps?event->steps%6u:1u;
    if(!changing())fading=timeline;
    requested=(requested+(event->key==CICFW_KEY_CW?steps:6u-steps))%6u;
    return 1;
}
static int open_display(CicFwUi *ui,int width,int height){
    lv_disp_t *d=lv_disp_get_default();
    if(ui || !d || !d->refr_timer || width!=WIDTH || height!=HEIGHT || sizeof(lv_color_t)!=4)return -1;
    prefs.saved=read_preferences();
    view=requested_view=prefs.saved&UNIT_US;
    display_options(view);
    int k=themes[0];
    if(!begin_display(k,"live"))return -1;
    selected=0;
    requested=selected;closing=restart=0;started=1;
    lv_timer_set_period(d->refr_timer,20);
    canvas=connect_display(&work);
    if(!canvas){end_display();started=0;return -1;}
    return 0;
}
static void on_visibility(int on){
    if((!on&&active) || prefs.panel)restart=1;
    dismiss_preferences();
    active=on;
    live_visible(on);
    if(on){
        closing=0;requested=selected;previous_face=-1;
        /* A camera takeover can interrupt the unit-change fade after
           the settings file was saved. Restore the saved units on return. */
        requested_view=(view&VIEW_TURBO)|(prefs.saved&UNIT_US);
        if(requested_view!=view)restart=1;
        subscribe();
        first=1;timeline=last=0;
    }
}
/* Only called with the renderer idle. Drop the previous frame before
   releasing its pixels. A failed replacement gets one attempt to restore
   the old face, without resetting the live vehicle session. */
static int load_face(int index,unsigned flags){
    work.ready=0;
    if(started)end_display();
    display_options(flags);
    started=begin_display(themes[index],"live");
    if(!started)return 0;
    selected=requested=index;
    view=requested_view=flags;
    subscribe();
    timeline=last=0;first=1;
    return 1;
}
static int restore_face(void){
    int old=previous_face;
    previous_face=-1;
    if(closing || old<0)return 0;
    cfw_log("Sport Display: theme load failed, restoring face %d",old);
    return load_face(old,previous_view);
}
static void on_tick(uint32_t elapsed){
    if(!active)return;
    /* Freeze the gauge clock while the settings screen owns the direct
       display. No worker can be drawing while that LVGL child exists. */
    if(prefs.panel && prefs.open){
        paint_preferences(canvas);
        if(!prefs.saving)live_poll();
        return;
    }
    if(prefs.panel){
        dismiss_preferences();
        memcpy(work.front,pixels(),WIDTH*HEIGHT*sizeof *work.front);
        lv_obj_invalidate(canvas);
    }else if(!first)timeline+=elapsed;
    if(prefs.applied){
        prefs.applied=0;
        if(!changing())fading=timeline;
        requested_view=(requested_view&VIEW_TURBO)|(prefs.saved&UNIT_US);
        subscribe();
    }
    /* Even on a missed render, keep the original fade clock running. */
    if(work.busy)recover_queued_draw(&work);
    if(work.busy)return;
    if(restart || ((closing || changing())&&timeline-fading>=1600u)){
        if(closing){cfw_exit();return;}
        previous_face=changing() ? selected : -1;
        previous_view=view;
        restart=0;
        if(!load_face(requested,requested_view) && !restore_face()){cfw_exit();return;}
    }else if(!first && work.ready && work.failed){
        if(!restore_face()){cfw_exit();return;}
    }
    if(first){
        work.ready=0;
        for(unsigned j=0;j<WIDTH*HEIGHT;j++)work.front[j]=0xff000000u;
        lv_obj_invalidate(canvas);
    }
    if(!present(&work,canvas)){cfw_exit();return;}
    if(!first && prefs.open){
        paint_preferences(canvas);
        live_poll();
        return;
    }
    double in=timeline<1900u ? timeline/1900. : 1.;
    double out=(closing||changing()) ? (timeline-fading)/1600. : 0.;
    Snapshot s;
    live_snapshot(&s);
    uint32_t delta=timeline-last;
    if(delta>10000){cfw_exit();return;}
    if(timeline>=1900u)previous_face=-1;
    schedule_frame(&work,&s,delta/1000.,in,out,first,!live_pending(),previous_face>=0);
    /* The CFW queue is serial. Queue a due read after drawing, allowing
       the image to be presented before the diagnostic completes. */
    live_poll();
    first=0;last=timeline;
}
static void on_stop(void){
    dismiss_preferences();
    live_visible(0);
    /* At shutdown CFW exits the process even if a job is still running. */
    if(started && !work.busy)end_display();
    started=active=0;
}
static const CfwApp app={.abi=CFW_APP_ABI,.struct_size=sizeof app,.flags=CFW_APP_OWN_UI,
 .data_mask=CICFW_DATA_SPEED|CICFW_DATA_TANKRANGE,.data=live_data,
 .contract=CICFW_UI_CONTRACT,.open=open_display,.visible=on_visibility,.tick=on_tick,.key=on_key,.stop=on_stop};
const CfwApp *cfw_app_query(void){return &app;}
