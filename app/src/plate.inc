/* The three clipped stripes are disjoint. In drive mode their immediate
   underlay is constant in each glow state. Store original color and shine
   for partial coverage, and the exact two source-over results for interiors. */
#include "sheen.inc"
typedef struct {
    unsigned under[176][180],paint[330][3][108];
} PlateBank;
typedef struct {
    unsigned shine[176][180];
    PlateBank bank[2];
} Plate;
static Plate *plate_cache;
static const unsigned solid_ink[3]={0x330d2130,0x33071027,0x332d060a};
static inline int plate_start(int y){return 638-(y-60)*46/100;}
static inline unsigned on_pixel(unsigned src,unsigned dst){
    return src+scale_pixel(dst,255-(src>>24));
}
static void prepare_plate(unsigned *base,int red){
    Plate *plate=plate_cache;if(!plate)return;
    PlateBank *bank=plate->bank+red;
    for(int y=74;y<404;y++){
        int x=plate_start(y);
        unsigned *src=base+WIDTH*y+x;
        if(y<250)memcpy(bank->under[y-74],src,180*4);
        for(int j=0;j<3;j++){
            unsigned *d=bank->paint[y-74][j];
            for(int k=0;k<108;k++){
                unsigned raw=on_pixel(solid_ink[j],src[36*j+k]);
                d[k]=y<250?on_pixel(plate->shine[y-74][36*j+k],raw):raw;
            }
        }
    }
    for(unsigned i=0;i<sizeof highlight/sizeof *highlight;i++){
        Run r=highlight[i];unsigned *d=base+r.y*WIDTH+r.x;
        for(int k=0;k<r.n;k++)d[k]=on_pixel(r.value,d[k]);
    }
}
static void open_plate(void){
    plate_cache=calloc(1,sizeof *plate_cache);
    if(!plate_cache)return;
    for(unsigned i=0;i<sizeof highlight/sizeof *highlight;i++){
        Run r=highlight[i];
        int start=r.x-plate_start(r.y);
        for(int j=0;j<r.n;j++)if((unsigned)(start+j)<180)
            plate_cache->shine[r.y-74][start+j]=r.value;
    }
}
static inline void plate_blit(unsigned *p,const Run *r,int x,int n){
    int j=r->image-8,y=r->y-74,a=x-plate_start(r->y);
    PlateBank *bank=plate_cache->bank+(cached_glow==.45f);
    unsigned v=r->value;
    int offset=a-j*36;
    if(v==solid_ink[j]&&offset>=0&&offset+n<=108){
        memcpy(p,bank->paint[y][j]+offset,n*4);
    }else if(y<176){
        for(int i=0;i<n;i++)
            p[i]=on_pixel(plate_cache->shine[y][a+i],on_pixel(v,bank->under[y][a+i]));
    }else{
        for(int i=0;i<n;i++)p[i]=on_pixel(v,backdrop[WIDTH*r->y+x+i]);
    }
}
