/* Direct non-zero winding sweep for solid Terrain contours.
   Match PlutoVG's separate premultiplied byte rounding on both operands. */
typedef struct { unsigned color,ready,paint[256],base[256]; } RidgePalette;
static RidgePalette palettes[8];
static unsigned *ridge_target,*ridge_paint;
static int ridge_stride;
static unsigned *ridge_on_bg;
static inline unsigned ridge_mul(unsigned x,unsigned a) {
    unsigned rb=(x&0xff00ffu)*a, ga=((x>>8)&0xff00ffu)*a;
    rb=rb+((rb>>8)&0xff00ffu)+0x800080u;
    ga=ga+((ga>>8)&0xff00ffu)+0x800080u;
    return ((rb>>8)&0xff00ffu)|(ga&0xff00ff00u);
}
void display_ridge_target(unsigned *pixels,int stride,unsigned color) {
    ridge_target=pixels;
    ridge_stride=stride;
    if(!pixels)return;
    /* Fill colors recur between adjacent rows. A collision only evicts
       a table and never reuses another color's premultiplied bytes. */
    RidgePalette *table=palettes+((color*2654435761u)>>29);
    ridge_paint=table->paint; ridge_on_bg=table->base;
    if(table->ready && table->color==color)return;
    table->ready=1;table->color=color;
    for(int i=0;i<256;i++){
        unsigned v=ridge_paint[i]=ridge_mul(color,i);
        ridge_on_bg[i]=v+ridge_mul(0xff02040au,255-(v>>24));
    }
}
static inline void ridge_run(unsigned *dst,int count,TArea area) {
    int cov=(int)(area>>(PIXEL_BITS*2+1-8));
    if(cov<0) cov=-cov;
    if(!cov) return;
    unsigned color=ridge_paint[cov<255?cov:255];
    unsigned inv=255-(color>>24);
    if(count==1 && *dst==0xff02040au){*dst=ridge_on_bg[cov<255?cov:255];return;}
    if(!inv) for(int i=0;i<count;i++) dst[i]=color;
    else for(int i=0;i<count;i++) dst[i]=color+ridge_mul(dst[i],inv);
}
static void ridge_sweep(RAS_ARG) {
    for(int y=0;y<ras.ycount;y++) {
        int x=0,cover=0;
        unsigned *row=ridge_target+(y+ras.min_ey)*ridge_stride+ras.min_ex;
        for(PCell c=ras.ycells[y];c;c=c->next) {
            if(c->x>x && cover) ridge_run(row+x,c->x-x,cover*(2*ONE_PIXEL));
            cover+=c->cover;
            TArea area=cover*(2*ONE_PIXEL)-c->area;
            if(c->x>=0 && area) ridge_run(row+c->x,1,area);
            x=c->x+1;
        }
        if(x<ras.count_ex && cover) ridge_run(row+x,ras.count_ex-x,cover*(2*ONE_PIXEL));
    }
}
