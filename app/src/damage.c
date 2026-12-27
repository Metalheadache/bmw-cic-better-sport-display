#ifdef __sh__
#pragma GCC optimize ("O3","no-math-errno")
#endif
#include "freestanding.h"
#include "damage.h"
#include <string.h>
#include "sh4.h"
static __attribute__((always_inline)) inline int different64(const unsigned *a,const unsigned *b){
#ifdef DISPLAY_NATIVE_SPANS
    return !relay_equal64(a,b);
#else
    /* Equality only. A single different word ends the tile. */
    for(int i=0;i<64;i+=8)
        if((a[i]^b[i])|(a[i+1]^b[i+1])|(a[i+2]^b[i+2])|(a[i+3]^b[i+3])|
           (a[i+4]^b[i+4])|(a[i+5]^b[i+5])|(a[i+6]^b[i+6])|(a[i+7]^b[i+7]))return 1;
    return 0;
#endif
}
#include "tuning.h"
/* Entries are exclusive. Finer horizontal splits reduce LVGL work on
 * separated needles. Merge vertically when the amount of extra copying is
 * small. The region list never exceeds the host invalidation budget. */
static int split_damage(Damage *out,const uint32_t *next,const uint32_t *old,
                        const unsigned *bands,DrawPlan plan) {
    int count=0, prior=0, rows=plan.rows;
    for(int top=0;top<480;top+=rows){
        const int bottom=top+rows<480?top+rows:480;
        int begin[20];
        unsigned mask=0;
        int first=bottom,last=top;
        for(int y=top;y<bottom;y++){
            unsigned unseen=(bands?bands[y>>4]:0xfffffu)&~mask;
            const uint32_t *a=next+y*1280,*b=old+y*1280;
            while(unseen){
                int x=__builtin_ctz(unseen);
                if(different64(a+x*64,b+x*64)){
                    if(plan.refine>=4)begin[x]=y;
                    mask|=1u<<x;
                    if(y<first)first=y;
                    last=y+1;
                }
                unseen&=unseen-1;
            }
            if(mask==0xfffffu)break;
        }
        if(!mask)continue;
        if(plan.refine<4)for(int y=bottom-1;y>=last;y--){
            unsigned seen=mask&(bands?bands[y>>4]:0xfffffu);
            while(seen){
                int x=y*1280+__builtin_ctz(seen)*64;
                if(different64(next+x,old+x)){last=y+1;break;}
                seen&=seen-1;
            }
        }
        unsigned chunks[5]={mask};
        int n=1;
        /* Use the largest horizontal gaps first. Do not reserve regions
           for bands that may stay clean. Capacity fallback is lossless. */
        while(n<(int)plan.parts){
            int gap=0,best=-1,cut=0;
            for(int j=0;j<n;j++){
                unsigned bits=chunks[j];
                int prev=__builtin_ctz(bits);
                for(bits&=bits-1;bits;bits&=bits-1){
                    int at=__builtin_ctz(bits);
                    if(at-prev-1>gap){gap=at-prev-1;best=j;cut=at;}
                    prev=at;
                }
            }
            if(best<0)break;
            chunks[n++]=chunks[best]&(~0u<<cut);
            chunks[best]&=(1u<<cut)-1;
        }
        const int boundary=count;
        for(int j=0;j<n;j++){
            int x1=__builtin_ctz(chunks[j])*64,x2=(32-__builtin_clz(chunks[j]))*64;
            int y1=first,y2=last;
            if(plan.refine>=4){
                y1=bottom;y2=top;
                for(unsigned v=chunks[j];v;v&=v-1){
                    int y=begin[__builtin_ctz(v)];
                    if(y<y1)y1=y;
                    if(y+1>y2)y2=y+1;
                }
                for(int y=bottom-1;y>=y2;y--){
                    unsigned seen=chunks[j]&(bands?bands[y>>4]:0xfffffu);
                    while(seen){
                        int x=y*1280+__builtin_ctz(seen)*64;
                        if(different64(next+x,old+x)){y2=y+1;break;}
                        seen&=seen-1;
                    }
                }
            }
            if(plan.refine==1){
                int a=x1+64,b=x2-64;
                for(int y=y1;y<y2 && (a>x1||b<x2);y++){
                    int off=y*1280;
                    const uint32_t *p=next+off,*q=old+off;
                    int x=x1;
                    while(x<a&&p[x]==q[x])x++;
                    if(x<a)a=x;
                    x=x2;
                    while(x>b&&p[x-1]==q[x-1])x--;
                    if(x>b)b=x;
                }
                x1=a;x2=b;
            }
            if(plan.merge){
                int i=prior;
                for(;i<boundary;i++){
                    Damage *r=out+i;
                    if(r->bottom>y1)continue;
                    int left=x1<r->x?x1:r->x,right=x2>r->right?x2:r->right;
                    int extra=(right-left)*(y2-r->y)-(x2-x1)*(y2-y1)-(r->right-r->x)*(r->bottom-r->y);
                    if(extra<=(int)plan.merge){
                        r->x=left;r->right=right;r->bottom=y2;
                        break;
                    }
                }
                if(i<boundary)continue;
            }
            if(count==DAMAGE_MAX)return -1;
            out[count++]=(Damage){x1,y1,x2,y2};
        }
        prior=boundary;
    }
    return count;
}

int display_damage(Damage *out, const uint32_t *next, const uint32_t *old) {
    return display_damage_retained(out,next,old,NULL);
}
static int collect_regions(Damage *out,const uint32_t *next,const uint32_t *old,const unsigned *bands){
#ifndef STANDALONE_DAMAGE
    const DrawPlan plan=display_plan;
    if(plan.rows!=32||plan.parts!=2||plan.refine||plan.merge){
        int result=split_damage(out,next,old,bands,plan);
        if(result>=0)return result;
    }
#endif
    int count = 0;
    for (int top=0; top<480; top+=32) {
        unsigned mask=0;
        int first=top+32, last=top;
        /* Acquire the exact left/right bits and first row on the
           forward pass. The reverse search for the last changed row
           stops at its first difference. Never rescan covered interiors. */
        for(int y=top;y<top+32;y++){
            unsigned unseen=(bands?bands[y>>4]:0xfffffu)&~mask;
            const uint32_t *a=next+y*1280,*b=old+y*1280;
            while(unseen){
                int x=__builtin_ctz(unseen);
                if(different64(a+x*64,b+x*64)){
                    mask|=1u<<x;
                    if(y<first)first=y;
                    last=y+1;
                }
                unseen&=unseen-1;
            }
            if(mask==0xfffffu)break;
        }
        if(mask)for(int y=top+31;y>=last;y--){
            unsigned seen=mask&(bands?bands[y>>4]:0xfffffu);
            while(seen){
                int x=y*1280+__builtin_ctz(seen)*64;
                if(different64(next+x,old+x)){last=y+1;break;}
                seen&=seen-1;
            }
        }
        if (!mask) continue;
        int start=__builtin_ctz(mask), end=32-__builtin_clz(mask);
        int gap=0, cut=end;
        unsigned bits=mask;
        int prev=start;
        while (bits) {
            int tile=__builtin_ctz(bits);
            if (tile-prev-1>gap) { gap=tile-prev-1; cut=prev+1; }
            prev=tile;
            bits&=bits-1;
        }
        out[count++]=(Damage){64*start,first,64*cut,last};
        if (gap) out[count++]=(Damage){64*(cut+gap),first,64*end,last};
    }
    return count;
}

/* In stock direct mode CFW receives one outer rectangle. Trim its two
   edges once. The interior LVGL cuts still cover every changed pixel. */
int display_damage_retained(Damage *out,const uint32_t *next,const uint32_t *old,const unsigned *bands){
    int count=collect_regions(out,next,old,bands);
#ifndef STANDALONE_DAMAGE
    if(count && display_plan.refine>=2 && (display_plan.refine!=4 || count>=9)){
        int left=1280,right=0;
        for(int i=0;i<count;i++){
            if(out[i].x<left)left=out[i].x;
            if(out[i].right>right)right=out[i].right;
        }
        int a=left+64,b=right-64;
        for(int i=0;i<count;i++){
            Damage r=out[i];
            if(r.x!=left && r.right!=right)continue;
            for(int y=r.y;y<r.bottom;y++){
                int off=y*1280;
                const uint32_t *p=next+off,*q=old+off;
                if(r.x==left && a>left){
                    int x=left;
                    if(display_plan.refine==3)
                        while(x+4<=a && !((p[x]^q[x])|(p[x+1]^q[x+1])|(p[x+2]^q[x+2])|(p[x+3]^q[x+3])))x+=4;
                    while(x<a && p[x]==q[x])x++;
                    if(x<a)a=x;
                }
                if(r.right==right && b<right){
                    int x=right;
                    if(display_plan.refine==3)
                        while(x-4>=b && !((p[x-1]^q[x-1])|(p[x-2]^q[x-2])|(p[x-3]^q[x-3])|(p[x-4]^q[x-4])))x-=4;
                    while(x>b && p[x-1]==q[x-1])x--;
                    if(x>b)b=x;
                }
            }
        }
        for(int i=0;i<count;i++){
            if(out[i].x==left)out[i].x=a;
            if(out[i].right==right)out[i].right=b;
        }
    }
#endif
    return count;
}
