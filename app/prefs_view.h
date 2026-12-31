/* Render directly into LVGL's active clip. No separate menu framebuffer. */
enum { DIAL_X=215, DIAL_Y=211, DIAL_RADIUS=161, DIAL_WIDTH=5 };
enum { PREF_BG=0x080a0d, PREF_PRIMARY=0xf5f6f8, PREF_SECONDARY=0xc7cdd6, PREF_LINE=0x282d34,
       PREF_HIGHLIGHT=0xff9248, PREF_FOCUS=0x20262d, PREF_MID=0x89939f };
static void pref_rectangle(lv_draw_ctx_t *ctx,int x,int y,int w,int h,int radius,unsigned color){
    lv_area_t a={x,y,x+w-1,y+h-1};
    lv_draw_rect_dsc_t d;
    lv_draw_rect_dsc_init(&d);
    d.radius=radius;
    d.bg_color=lv_color_hex(color);
    d.bg_opa=LV_OPA_COVER;
    lv_draw_rect(ctx,&d,&a);
}
static void pref_line(lv_draw_ctx_t *ctx,int x,int y,int u,int v,int width,unsigned color){
    lv_point_t a={x,y},b={u,v};
    lv_draw_line_dsc_t d;
    lv_draw_line_dsc_init(&d);
    d.width=width;d.color=lv_color_hex(color);
    lv_draw_line(ctx,&d,&a,&b);
}
static void pref_ring(lv_draw_ctx_t *ctx,int x,int y,int r,int a,int b,int width,unsigned color){
    lv_draw_arc_dsc_t d;lv_point_t c={x,y};
    lv_draw_arc_dsc_init(&d);d.width=width;
    d.color=lv_color_hex(color);
    lv_draw_arc(ctx,&d,&c,r,a,b);
}
static void pref_caption(lv_draw_ctx_t *ctx,int x,int mid,int w,const char *text,const lv_font_t *face,
                    int spacing,lv_text_align_t align,unsigned color){
    int y=mid-face->line_height/2;
    lv_area_t a={x,y,x+w-1,y+face->line_height-1};
    if(a.x2<ctx->clip_area->x1 || a.x1>ctx->clip_area->x2 ||
       a.y2<ctx->clip_area->y1 || a.y1>ctx->clip_area->y2)return;
    lv_draw_label_dsc_t d;
    lv_draw_label_dsc_init(&d);
    d.font=face;d.color=lv_color_hex(color);
    d.align=align;d.letter_space=spacing;
    lv_draw_label(ctx,&d,&a,text,NULL);
}
static int pref_radius_at(int angle,int r){
    return (lv_trigo_sin(angle)*r+16384)>>15;
}
static void pref_dial(lv_draw_ctx_t *ctx){
    enum { X=DIAL_X, Y=DIAL_Y };
    static const char *const indices[]={"01","02","03","04","05","06","07","08"};
    for(int i=0;i<PREF_COUNT;i++){
        int a=135+34*i;
        pref_ring(ctx,X,Y,DIAL_RADIUS,a,a+32,DIAL_WIDTH,(unsigned)i==prefs.row ? PREF_HIGHLIGHT : 0x343c45);
    }
    for(int i=0;i<=56;i++){
        int a=135+(i*270+28)/56;
        int inside=i%7 ? 144 : 133;
        pref_line(ctx,X+pref_radius_at(a+90,inside),Y+pref_radius_at(a,inside),
             X+pref_radius_at(a+90,150),Y+pref_radius_at(a,150),i%7 ? 1:2,
             i%7 ? 0x525c68:0x98a1ae);
    }
    pref_caption(ctx,0,Y-42,X*2,"SPORT DISPLAY",&lv_font_montserrat_14,3,LV_TEXT_ALIGN_CENTER,PREF_SECONDARY);
    pref_caption(ctx,0,Y+4,X*2,"Settings",&lv_font_montserrat_48,-1,LV_TEXT_ALIGN_CENTER,PREF_PRIMARY);
    pref_caption(ctx,X-62,Y+62,45,indices[prefs.row],&lv_font_montserrat_20,0,LV_TEXT_ALIGN_RIGHT,PREF_HIGHLIGHT);
    pref_caption(ctx,X-10,Y+62,20,"/",&lv_font_montserrat_20,0,LV_TEXT_ALIGN_CENTER,PREF_MID);
    pref_caption(ctx,X+16,Y+62,45,"08",&lv_font_montserrat_20,0,LV_TEXT_ALIGN_LEFT,PREF_SECONDARY);
}
static int pref_row_midpoint(unsigned i){
    return 48+i*51+(i>=SPEED?9:0)+(i>=CAPTURE?9:0)+(i>=APPLY?12:0);
}
static void redraw_menu(int x,int y,int w,int h);
#include "status_view.h"
static void draw_settings(lv_event_t *event){
    static const char *const names[PREF_COUNT]={
        "Unit preset","Speed","Distance","Temperature","Fuel volume",
        "Boost pressure","Peak recording","Apply settings"
    };
    unsigned v=prefs.edit;
    const char *values[APPLY]={
        (v&UNIT_US)==UNIT_US ? "US" : (v&UNIT_US) ? "Custom" : "Metric",
        v&UNIT_MPH ? "mph" : "km/h",v&UNIT_MILES ? "mi" : "km",
        v&UNIT_F ? "Fahrenheit" : "Celsius",v&UNIT_GAL ? "US gal" : "L",
        v&UNIT_PSI ? "psi" : "bar",v&CAPTURE_ALL ? "All views" : "Turbo only"
    };
    lv_draw_ctx_t *ctx=lv_event_get_draw_ctx(event);
    const lv_area_t *clip=ctx->clip_area;
    if(prefs.diagnostics){
        draw_diagnostics(ctx);
        return;
    }
    if(clip->x1<430 && clip->y1<330)pref_dial(ctx);
    if(clip->x1<308 && clip->y1<342 && clip->y2>=306){
        pref_caption(ctx,116,323,168,"Diagnostics",&lv_font_montserrat_20,0,LV_TEXT_ALIGN_CENTER,PREF_SECONDARY);
        pref_line(ctx,272,323,293,323,2,PREF_HIGHLIGHT);
        pref_line(ctx,286,316,293,323,2,PREF_HIGHLIGHT);
        pref_line(ctx,293,323,286,330,2,PREF_HIGHLIGHT);
    }
    const char *hints[PREF_COUNT]={
        (v&UNIT_US)==UNIT_US ? "Press for metric units":"Press for US units",
        v&UNIT_MPH ? "Press for km/h":"Press for mph",
        v&UNIT_MILES ? "Press for km":"Press for miles",
        v&UNIT_F ? "Press for Celsius":"Press for Fahrenheit",
        v&UNIT_GAL ? "Press for litres":"Press for US gallons",
        v&UNIT_PSI ? "Press for bar":"Press for psi",
        v&CAPTURE_ALL ? "Press to record in Turbo only":"Press to record in all views",
        v!=prefs.saved ? "Press to save and return" : "Press to return"
    };
    int failed=prefs.error && prefs.row==APPLY;
    const char *status=failed ? "Save failed. Press to retry." : prefs.saving ? "Saving..." : hints[prefs.row];
    pref_caption(ctx,0,384,430,status,&lv_font_montserrat_20,0,LV_TEXT_ALIGN_CENTER,failed ? PREF_HIGHLIGHT:PREF_PRIMARY);
    if(!prefs.saving && clip->x1<430 && clip->y2>=410){
        pref_ring(ctx,74,427,11,204,332,2,PREF_SECONDARY);
        pref_line(ctx,83,414,84,422,2,PREF_SECONDARY);
        pref_line(ctx,84,422,76,422,2,PREF_SECONDARY);
        pref_ring(ctx,74,427,11,24,152,2,PREF_SECONDARY);
        pref_line(ctx,64,432,72,432,2,PREF_SECONDARY);
        pref_line(ctx,64,432,65,440,2,PREF_SECONDARY);
        pref_caption(ctx,96,427,85,"Select",&lv_font_montserrat_20,0,LV_TEXT_ALIGN_LEFT,PREF_SECONDARY);
        pref_rectangle(ctx,193,416,1,23,0,PREF_LINE);
        pref_rectangle(ctx,216,413,68,28,5,0x454c56);
        pref_rectangle(ctx,217,414,66,26,4,PREF_BG);
        pref_caption(ctx,216,427,68,"BACK",&lv_font_montserrat_14,1,LV_TEXT_ALIGN_CENTER,PREF_SECONDARY);
        pref_caption(ctx,296,427,123,"Cancel",&lv_font_montserrat_20,0,LV_TEXT_ALIGN_LEFT,PREF_SECONDARY);
    }
    pref_rectangle(ctx,431,32,1,416,0,PREF_LINE);
    if(clip->x2<458)return;
    for(unsigned i=0;i<PREF_COUNT;i++){
        int y=pref_row_midpoint(i);
        if(clip->y1>y+24 || clip->y2<y-32)continue;
        int hit=i==prefs.row;
        if(i==APPLY || i==SPEED || i==CAPTURE)pref_rectangle(ctx,486,y-(i==APPLY?32:30),732,1,0,PREF_LINE);
        if(hit){
            pref_rectangle(ctx,458,y-24,790,48,7,PREF_FOCUS);
            pref_rectangle(ctx,458,y-16,4,32,2,PREF_HIGHLIGHT);
        }
        pref_caption(ctx,486,y,420,names[i],&lv_font_montserrat_28,0,LV_TEXT_ALIGN_LEFT,hit ? PREF_PRIMARY:PREF_SECONDARY);
        if(i==APPLY && prefs.edit!=prefs.saved && !prefs.saving)
           pref_caption(ctx,840,y,320,prefs.error ? "Retry":"Unsaved",&lv_font_montserrat_20,0,LV_TEXT_ALIGN_RIGHT,prefs.error ? PREF_HIGHLIGHT:PREF_SECONDARY);
        if(i<APPLY)pref_caption(ctx,911,y,307,values[i],&lv_font_montserrat_28,0,LV_TEXT_ALIGN_RIGHT,hit ? PREF_HIGHLIGHT:0xe6e9f0);
        else{
            pref_line(ctx,1194,y,1201,y+7,3,hit ? PREF_HIGHLIGHT:PREF_MID);
            pref_line(ctx,1200,y+7,1216,y-9,3,hit ? PREF_HIGHLIGHT:PREF_MID);
        }
    }
}
/* Track the last queued menu state. Multiple detents may arrive between
   draws. Invalidate the union of old and new selections before flushing. */
static void redraw_menu(int x,int y,int w,int h){
    lv_area_t area={x,y,x+w-1,y+h-1};
    lv_obj_invalidate_area(prefs.panel,&area);
}
static void redraw_selection(unsigned i){
    lv_area_t area;
    unsigned a=135+34*i;
    lv_draw_arc_get_area(DIAL_X,DIAL_Y,DIAL_RADIUS,a%360,(a+32)%360,DIAL_WIDTH,0,&area);
    redraw_menu(area.x1-2,area.y1-2,area.x2-area.x1+5,area.y2-area.y1+5);
    redraw_menu(458,pref_row_midpoint(i)-24,790,48);
}
static void paint_preferences(lv_obj_t *screen){
    static unsigned last_row,last_edit;
    static int last_saving,last_error,last_page;
    if(prefs.diagnostics && prefs.panel){
        update_diagnostics(!last_page);
        last_page=1;
        prefs.dirty=0;
        return;
    }
    if(!prefs.dirty && prefs.panel)return;
    if(!prefs.panel){
        prefs.panel=lv_obj_create(screen);
        lv_obj_remove_style_all(prefs.panel);
        lv_obj_clear_flag(prefs.panel,LV_OBJ_FLAG_SCROLLABLE);
        lv_obj_set_size(prefs.panel,WIDTH,HEIGHT);
        lv_obj_set_style_bg_color(prefs.panel,lv_color_hex(PREF_BG),0);
        lv_obj_set_style_bg_opa(prefs.panel,LV_OPA_COVER,0);
        lv_obj_add_event_cb(prefs.panel,draw_settings,LV_EVENT_DRAW_MAIN,NULL);
    }else if(last_page){
        lv_obj_invalidate(prefs.panel);
    }else{
        if(last_row!=prefs.row){
            redraw_selection(last_row);
            redraw_selection(prefs.row);
            redraw_menu(150,254,55,38);
        }
        if(last_edit!=prefs.edit)redraw_menu(910,24,310,364);
        if(last_saving!=prefs.saving)redraw_menu(50,406,330,40);
        if(last_edit!=prefs.edit || last_saving!=prefs.saving || last_error!=prefs.error)
            redraw_menu(840,pref_row_midpoint(APPLY)-20,320,40);
        redraw_menu(0,364,430,40);
    }
    last_page=0;
    last_row=prefs.row;
    last_edit=prefs.edit;
    last_saving=prefs.saving;
    last_error=prefs.error;
    prefs.dirty=0;
}
