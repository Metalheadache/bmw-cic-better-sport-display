#include "motion_map.inc"
static int ribbon_phase;
static void record_ribbon(void){
    unsigned pos=(unsigned)(ribbon_phase+340)*330;
    for(int y=74;y<404;y++,pos++){
        int x=plate_start(y)+ribbon_starts[pos];
        unsigned index=ribbon_offsets[ribbon_indices[pos]];
        Run *r=append_run(x,y,ribbon_ops[index]>>8);
        r->image=11;r->value=index;
    }
}
/* Runs are clipped to the current tile range. They are ordered, disjoint,
   and every covered pixel uses the frozen rasterizer's alpha. */
static void ribbon_blit(unsigned *dst,const Run *r,int x,int n){
    unsigned y=r->y-74;
    PlateBank *bank=plate_cache->bank+(cached_glow==.45f);
    const unsigned short *code=ribbon_ops+r->value;
    unsigned count=*code++&255;
    int origin=plate_start(r->y),end=x+n;
    for(unsigned h=0;h<count;h++){
        unsigned item=code[h],sym=item&511;
        int start=r->x+(item>>9);
        if(start>=end)break;
        int len=ribbon_widths[sym],stop=start+len;
        if(stop<=x)continue;
        if(start<x)start=x;
        if(stop>end)stop=end;
        unsigned *d=dst+(start-x);
        int a=start-origin;
        if(len>2){
            int band=ribbon_bands[sym];
            memcpy(d,bank->paint[y][band]+(a-36*band),4*(stop-start));
        }else{
            unsigned c=ribbon_colors[sym];
            for(int k=0;k<stop-start;k++){
                if(y<176)d[k]=on_pixel(plate_cache->shine[y][a+k],on_pixel(c,bank->under[y][a+k]));
                else d[k]=on_pixel(c,backdrop[WIDTH*r->y+start+k]);
            }
        }
    }
}
