/* This screen is a normal opaque LVGL child. It only exists while the
   gauge renderer is idle and the app thread owns the direct framebuffer. */
#ifndef SPORT_PREFS_H
#define SPORT_PREFS_H
#include <cicfw/app.h>
#include "src/render.h"

enum { CAPTURE_ALL=64, PREF_MASK=CAPTURE_ALL|UNIT_US };
enum { PRESET, SPEED_UNIT, RANGE_UNIT, TEMP_UNIT, FUEL_UNIT, BOOST_UNIT, CAPTURE, APPLY, PREF_COUNT };
static const char pref_file[]="display.bin";
static struct {
    unsigned saved, edit, row;
    int open, saving, error, dirty, applied;
    int diagnostics, held;
    lv_obj_t *panel;
} prefs;
typedef struct { unsigned flags; int failed; } SavePrefs;
static SavePrefs save;

static unsigned read_preferences(void){
    unsigned char b[5];
    if(cfw_file_size(CFW_DATA,pref_file)!=sizeof b ||
       cfw_file_read(CFW_DATA,pref_file,0,b,sizeof b)!=sizeof b ||
       b[0]!='S' || b[1]!='D' || b[2]!=1 || (b[3]&~PREF_MASK) ||
       (b[3]^b[4])!=255)return 0;
    return b[3];
}
/* CFW writes a temporary file, syncs it, then renames it. Keep that work
   on its serial job queue. Only the completion touches the menu state. */
static void store_preferences(void *arg){
    SavePrefs *s=arg;
    unsigned char b[]={'S','D',1,(unsigned char)s->flags,(unsigned char)~s->flags};
    s->failed=cfw_job_cancelled() || cfw_file_write(CFW_DATA,pref_file,b,sizeof b);
}
static void stored_preferences(void *arg){
    SavePrefs *s=arg;
    prefs.saving=0;
    prefs.error=s->failed;
    prefs.dirty=1;
    if(!s->failed){
        prefs.saved=s->flags;
        prefs.applied=1;
        prefs.open=0;
    }
}
static void start_preferences(void){
    prefs.open=prefs.dirty=1;
    prefs.diagnostics=prefs.held=0;
    prefs.error=0;
    prefs.row=PRESET;
    prefs.edit=prefs.saved;
}
static void preferences_key(const CicFwKeyEventV1 *e){
    if(prefs.saving)return;
    /* Keep all eight rows, the selection and pending edits. Holding the
       screen still for a photo never pauses the diagnostic worker. */
    if(prefs.diagnostics){
        if(e->key==CICFW_KEY_LEFT || e->key==CICFW_KEY_BACK)
            prefs.diagnostics=prefs.held=0;
        else if(e->key==CICFW_KEY_PUSH)prefs.held=!prefs.held;
        else return;
        prefs.dirty=1;
        return;
    }
    unsigned n=e->steps ? e->steps%PREF_COUNT : 1u;
    static const unsigned toggles[]={0,UNIT_MPH,UNIT_MILES,UNIT_F,UNIT_GAL,UNIT_PSI,CAPTURE_ALL};
    switch(e->key){
    case CICFW_KEY_RIGHT:
        prefs.diagnostics=1;
        break;
    case CICFW_KEY_BACK:
        prefs.open=0;
        return;
    case CICFW_KEY_CW: case CICFW_KEY_DOWN:
        prefs.row=(prefs.row+n)%PREF_COUNT;
        break;
    case CICFW_KEY_CCW: case CICFW_KEY_UP:
        prefs.row=(prefs.row+PREF_COUNT-n)%PREF_COUNT;
        break;
    case CICFW_KEY_PUSH:
        prefs.error=0;
        if(prefs.row==PRESET){
            unsigned units=(prefs.edit&UNIT_US)==UNIT_US ? 0 : UNIT_US;
            prefs.edit=(prefs.edit&CAPTURE_ALL)|units;
        }else if(prefs.row!=APPLY){
            prefs.edit^=toggles[prefs.row];
        }else if(prefs.edit==prefs.saved){
            prefs.applied=1;
            prefs.open=0;
        }else{
            save.flags=prefs.edit;
            prefs.saving=1;
            if(cfw_job(store_preferences,stored_preferences,&save)){
                prefs.saving=0;
                prefs.error=1;
            }
        }
        break;
    default:return;
    }
    prefs.dirty=1;
}
#include "prefs_view.h"
static void dismiss_preferences(void){
    prefs.open=0;
    prefs.diagnostics=prefs.held=0;
    if(prefs.panel){
        lv_obj_del(prefs.panel);
        prefs.panel=NULL;
    }
}
#endif
