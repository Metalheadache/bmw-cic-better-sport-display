/* Host only. Count allocations that belong to the renderer across a
   partial load or failed nested draw, including any retained parent. */
#include "render.h"
#include <assert.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

extern int fail_font_once;
uint32_t cfw_time_ms(void){return 0;}
extern int turbo_directory(size_t count,size_t bytes);
extern int turbo_populated(void);
static int outstanding, fail_at, refuse_cache, refused;
void *monitor_malloc(size_t bytes){
    if(fail_at>0 && --fail_at==0)return NULL;
    void *p=malloc(bytes);
    if(p)++outstanding;
    return p;
}
void *monitor_calloc(size_t count,size_t bytes){
    if(refuse_cache && turbo_directory(count,bytes)){++refused;return NULL;}
    void *p=calloc(count,bytes);
    if(p)++outstanding;
    return p;
}
void *monitor_realloc(void *old,size_t bytes){
    int fresh=old==NULL;
    assert(bytes);
    void *p=realloc(old,bytes);
    if(fresh && p)++outstanding;
    return p;
}
void monitor_free(void *p){
    if(p)--outstanding;
    free(p);
}
/* A low-memory drive must look exactly like a normal one. Exercise both
   signs of boost, rolling digits, missing readings and shift lighting. */
static void compare_turbo(int k,unsigned units){
    enum { FRAMES=24 };
    static uint32_t expected[FRAMES][WIDTH*HEIGHT];
    display_options(VIEW_TURBO|units);
    refused=0;
    for(int pass=0;pass<2;pass++){
        refuse_cache=!pass;
        assert(begin_display(k,"live"));
        Snapshot s={0};
        s.item[CLT]=(Sample){89,0,1};
        s.item[OIL]=(Sample){100,0,1};
        for(int j=0;j<FRAMES;j++){
            s.item[RPM]=(Sample){j==15?8210:2600+j*155,0,1};
            s.item[BOOST]=(Sample){j<7?-.32:j<16?1.28:-.91,0,j!=19};
            s.item[PEAK_BOOST]=(Sample){j<7?0:1.28,0,1};
            s.item[IAT]=(Sample){26+j/6,0,1};
            assert(frame_snapshot(&s,j?.033:0,1,0,!j,1));
            if(!pass)memcpy(expected[j],pixels(),sizeof expected[j]);
            else assert(!memcmp(expected[j],pixels(),sizeof expected[j]));
        }
        assert(turbo_populated()==pass);
        end_display();
        assert(!outstanding && !turbo_populated());
    }
    assert(refused);
}
int main(void){
    /* Surface, canvas, path, state. No cleanup by the caller after a
       failed open. A subsequent clean open must still succeed. */
    for(int i=1;i<=4;i++){
        fail_at=i;
        assert(!begin_display(0,"live") && !fail_at && !outstanding);
    }
    Snapshot s={0};
    const int faces[]={0,1,2,3,5,6};
    int errors=0;
    for(unsigned i=0;i<6;i++){
        for(int fault=1;fault>=0;fault--){
            assert(begin_display(faces[i],"live"));
            fail_font_once=fault;
            int ok=1;
            for(int t=0;t<110 && ok;t++)
                ok=frame_snapshot(&s,t?.02:0,t<95?t/95.:1,0,!t,1);
            /* Some faces use bitmap digits without opening a font. */
            if(!ok){assert(fault && !fail_font_once);++errors;}
            end_display();
            assert(!outstanding);
            fail_font_once=0;
        }
    }
    assert(errors>=3);
    compare_turbo(3,0);compare_turbo(3,UNIT_US);
    compare_turbo(6,0);compare_turbo(6,UNIT_US);
    puts("Stuttgart and M Track Turbo matched all 96 frames without the new caches.");
    printf("No outstanding renderer allocations after four interrupted opens, %d font failures and clean reloads.\n",errors);
}
