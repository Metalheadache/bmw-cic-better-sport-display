/* Host only. Count allocations that belong to the renderer across a
   partial load or failed nested draw, including any retained parent. */
#include "render.h"
#include <assert.h>
#include <stdio.h>
#include <stdlib.h>

extern int fail_font_once;
static int outstanding, fail_at;
void *monitor_malloc(size_t bytes){
    if(fail_at>0 && --fail_at==0)return NULL;
    void *p=malloc(bytes);
    if(p)++outstanding;
    return p;
}
void *monitor_calloc(size_t count,size_t bytes){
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
    printf("No outstanding renderer allocations after four interrupted opens, %d font failures and clean reloads.\n",errors);
}
