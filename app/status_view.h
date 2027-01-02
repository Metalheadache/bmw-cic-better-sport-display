/* The Settings panel owns this page. Cache only the visible fields, so reading
   a healthy connection at idle costs no recurring framebuffer transfers. */
#ifndef SPORT_STATUS_VIEW_H
#define SPORT_STATUS_VIEW_H
#include "live/status.h"
#include <stdio.h>
#include <string.h>

#define SPORT_DISPLAY_VERSION "0.3.2"
enum { DIAG_OK=0x74dcc2, DIAG_SPLIT=550, DIAG_LEFT=44, DIAG_RIGHT=594 };
enum { LINK_ROW, NET_ROW, PROBE_ROW, MATCH_ROW, PROFILE_ROW, ECU_ROW, DETAIL_ROWS };
static const Signal diag_signals[]={RPM,OIL,CLT,VOLT,FUEL,SPEED,RANGE};
enum { DIAG_CHANNELS=sizeof diag_signals/sizeof *diag_signals };

typedef struct {
    char value[36];
    unsigned color;
} StatusField;
typedef struct {
    StatusField detail[DETAIL_ROWS], channel[DIAG_CHANNELS];
    char heading[56];
    const char *speed_event, *range_event;
    unsigned held, historical;
} StatusPage;
static StatusPage page;

static unsigned status_color(const char *s){
    if(!strcmp(s,"LIVE") || !strcmp(s,"OPEN") || !strcmp(s,"EXACT") ||
       !strcmp(s,"COMPATIBLE") || !strcmp(s,"ON"))return DIAG_OK;
    if(!strcmp(s,"--") || !strcmp(s,"WAITING") || !strcmp(s,"SEARCHING") ||
       !strcmp(s,"CHECKING") || !strcmp(s,"UNKNOWN"))return PREF_MID;
    return PREF_HIGHLIGHT;
}
static void status_field(StatusField *f,const char *value,unsigned code){
    f->color=status_color(value);
    if(code)snprintf(f->value,sizeof f->value,"%s  %02X",value,code);
    else snprintf(f->value,sizeof f->value,"%s",value);
}
static void diagnostic_reading(StatusField *f,const LiveStatus *s,Signal id){
    const StatusFailure *error=s->failure+id;
    const char *value=s->reading[id];
    /* Fresh samples and connection loss always take precedence. A timeout
       does not tell us which step of the requested job failed. */
    if(!error->reason || strcmp(error->reason,value)){
        status_field(f,value,0);
        return;
    }
    f->color=PREF_HIGHLIGHT;
    if(error->service)
        snprintf(f->value,sizeof f->value,"%s %02X / %02X",
                 error->service==0x2c ? "SETUP":"READ",error->service,error->nrc);
    else if(!strcmp(value,"INVALID") && error->size<=512)
        snprintf(f->value,sizeof f->value,"INVALID %u B",error->size);
    else status_field(f,value,error->nrc);
}
static void diagnostic_fields(StatusPage *next,const LiveStatus *s){
    snprintf(next->heading,sizeof next->heading,"SPORT DISPLAY   /   " SPORT_DISPLAY_VERSION "   /   %s",
             s->transport ? s->transport : "--");
    status_field(next->detail+LINK_ROW,s->connection,s->reason);
    status_field(next->detail+NET_ROW,s->network,0);
    status_field(next->detail+MATCH_ROW,s->match,s->nrc);
    StatusField *p=next->detail+PROBE_ROW;
    if(s->tester){
        snprintf(p->value,sizeof p->value,"%02X  /  %02X",s->tester,s->responder);
        p->color=PREF_PRIMARY;
    }else status_field(p,"--",0);
    next->historical=!s->identified && s->confirmed.target;
    StatusIdentity id=next->historical ? s->confirmed :
        (StatusIdentity){s->match,s->protocol,s->profile,s->target,s->revision,s->variant};
    p=next->detail+PROFILE_ROW;
    snprintf(p->value,sizeof p->value,"%s",id.profile);
    p->color=strcmp(id.profile,"--") ? PREF_PRIMARY:PREF_MID;
    p=next->detail+ECU_ROW;
    if(id.target){
        p->color=PREF_PRIMARY;
        if(!s->identified && !next->historical)
            snprintf(p->value,sizeof p->value,"%s  %02X",id.protocol,id.target);
        else if(!strcmp(id.protocol,"KWP"))
            snprintf(p->value,sizeof p->value,"KWP %02X    %04X / %04X",id.target,id.revision,id.variant);
        else
            snprintf(p->value,sizeof p->value,"UDS %02X    %06X",id.target,id.revision);
    }else status_field(p,"--",0);
    for(unsigned i=0;i<DIAG_CHANNELS;i++)
        diagnostic_reading(next->channel+i,s,diag_signals[i]);
    next->speed_event=s->speed_event;
    next->range_event=s->range_event;
}
static int diagnostic_left_y(int i){return 151+42*i+(i>=MATCH_ROW ? 15:0);}
static int diagnostic_right_y(int i){return 87+47*i+(i>=5 ? 67:0);}
static void update_diagnostics(int entering){
    static uint32_t checked;
    uint32_t now=cfw_time_ms();
    if(!entering && !prefs.dirty && (prefs.held || now-checked<500u))return;
    StatusPage next={0};
    if(!entering && prefs.held)next=page;
    else{
        LiveStatus current;
        live_status(&current);
        diagnostic_fields(&next,&current);
        checked=now;
    }
    next.held=prefs.held;
    if(entering)lv_obj_invalidate(prefs.panel);
    else{
        if(strcmp(page.heading,next.heading))
            redraw_menu(DIAG_LEFT,24,380,42);
        for(int i=0;i<DETAIL_ROWS;i++)
            if(memcmp(page.detail+i,next.detail+i,sizeof(StatusField)))
                redraw_menu(218,diagnostic_left_y(i)-16,302,32);
        if(page.historical!=next.historical)
            redraw_menu(DIAG_LEFT,diagnostic_left_y(PROFILE_ROW)-16,174,74);
        for(int i=0;i<DIAG_CHANNELS;i++)
            if(memcmp(page.channel+i,next.channel+i,sizeof(StatusField)))
                redraw_menu(991,diagnostic_right_y(i)-17,253,34);
        if(strcmp(page.speed_event,next.speed_event))redraw_menu(810,diagnostic_right_y(5)-16,180,32);
        if(strcmp(page.range_event,next.range_event))redraw_menu(810,diagnostic_right_y(6)-16,180,32);
        if(page.held!=next.held){
            redraw_menu(424,24,92,42);
            redraw_menu(230,408,295,54);
        }
    }
    page=next;
}
static void draw_diagnostics(lv_draw_ctx_t *ctx){
    static const char *const details[]={"Connection","Network","Last probe","Engine match","Profile","ECU ID"};
    static const char *const labels[]={"Engine speed","Oil temperature","Coolant temperature",
                                       "Battery voltage","Fuel level","Speed","Range"};
    const lv_font_t *body=&lv_font_montserrat_20,*small=&lv_font_montserrat_14;
    pref_rectangle(ctx,DIAG_SPLIT,32,1,416,0,PREF_LINE);
    if(ctx->clip_area->x1<DIAG_SPLIT){
        pref_caption(ctx,DIAG_LEFT,43,380,page.heading,small,2,LV_TEXT_ALIGN_LEFT,PREF_SECONDARY);
        if(page.held)pref_caption(ctx,424,43,84,"HELD",small,2,LV_TEXT_ALIGN_RIGHT,PREF_HIGHLIGHT);
        pref_caption(ctx,DIAG_LEFT-2,91,460,"Diagnostics",&lv_font_montserrat_48,-1,LV_TEXT_ALIGN_LEFT,PREF_PRIMARY);
        pref_rectangle(ctx,DIAG_LEFT,263,464,1,0,PREF_LINE);
        for(int i=0;i<DETAIL_ROWS;i++){
            const StatusField *f=page.detail+i;
            int y=diagnostic_left_y(i);
            const char *label=page.historical && i==PROFILE_ROW ? "Last profile" :
                page.historical && i==ECU_ROW ? "Last ECU ID" : details[i];
            pref_caption(ctx,DIAG_LEFT,y,173,label,body,0,LV_TEXT_ALIGN_LEFT,PREF_SECONDARY);
            pref_caption(ctx,218,y,290,f->value,body,0,LV_TEXT_ALIGN_RIGHT,f->color);
        }
        pref_rectangle(ctx,DIAG_LEFT,401,464,1,0,PREF_LINE);
        pref_rectangle(ctx,DIAG_LEFT,421,68,28,5,0x454c56);
        pref_rectangle(ctx,DIAG_LEFT+1,422,66,26,4,PREF_BG);
        pref_caption(ctx,DIAG_LEFT,435,68,"BACK",small,1,LV_TEXT_ALIGN_CENTER,PREF_SECONDARY);
        pref_caption(ctx,124,435,104,"Settings",body,0,LV_TEXT_ALIGN_LEFT,PREF_SECONDARY);
        pref_caption(ctx,230,435,278,page.held ? "Press to resume":"Press to hold",body,0,LV_TEXT_ALIGN_RIGHT,
                     page.held ? PREF_HIGHLIGHT:PREF_PRIMARY);
    }
    if(ctx->clip_area->x2<DIAG_RIGHT)return;
    pref_caption(ctx,DIAG_RIGHT,43,548,"ENGINE & INSTRUMENTS",small,2,LV_TEXT_ALIGN_LEFT,PREF_SECONDARY);
    pref_rectangle(ctx,DIAG_RIGHT,309,642,1,0,PREF_LINE);
    pref_caption(ctx,DIAG_RIGHT,343,548,"SPEED & RANGE",small,2,LV_TEXT_ALIGN_LEFT,PREF_SECONDARY);
    for(int i=0;i<DIAG_CHANNELS;i++){
        int y=diagnostic_right_y(i);
        const StatusField *f=page.channel+i;
        pref_caption(ctx,DIAG_RIGHT,y,393,labels[i],&lv_font_montserrat_28,0,LV_TEXT_ALIGN_LEFT,PREF_PRIMARY);
        if(i>=5)pref_caption(ctx,810,y,180,i==5?page.speed_event:page.range_event,small,1,LV_TEXT_ALIGN_RIGHT,PREF_MID);
        pref_caption(ctx,991,y,218,f->value,body,0,LV_TEXT_ALIGN_RIGHT,f->color);
        pref_rectangle(ctx,1225,y-5,11,11,6,f->color);
    }
}
#endif
