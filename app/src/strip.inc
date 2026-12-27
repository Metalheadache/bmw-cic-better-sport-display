/* The Race scale is a stack of vertical solids, a horizontal gloss,
   the moving peak, and fixed ticks and numerals. Cache only the opaque
   runs. Rebuild every fractional edge and peak using the original
   premultiplied paint order, including overlapping outline passes. */
enum { REV_H=118, REV_COLORS=5 };
typedef struct { unsigned y, ink; } TickPaint;
typedef struct {
    unsigned *raw,*silver,*plate[REV_COLORS],key[REV_COLORS];
    unsigned gloss[REV_H],bar[WIDTH],peak[WIDTH],prev_bar[WIDTH],prev_peak[WIDTH];
    TickPaint *ticks;
    int offset[WIDTH+1];
    int valid;
} Scale;
static Scale *scale;
static void release_scale(void){
    if(!scale)return;
    free(scale->raw);free(scale->silver);free(scale->ticks);
    for(int i=0;i<REV_COLORS;i++)free(scale->plate[i]);
    free(scale);scale=NULL;
}
static inline unsigned cover_color(unsigned base,unsigned ink){
    return ink+scale_pixel(base,255-(ink>>24));
}
static void scale_labels(unsigned *p){
    for(int id=20;id<=31;id++){
        Stamp *s=stamps+id;
        for(int j=0;j<s->n;j++){
            Run *r=s->runs+j;
            put_run(p,s,r,r->x,r->n);
        }
    }
}
static int open_scale(void){
    Scale *a=scale=calloc(1,sizeof *a);
    if(!a)return 0;
    int cursor[WIDTH]={0};
    for(int i=15;i<=31;i++){
        Stamp *s=stamps+i;
        if(i==17||i==19)continue;
        if(!s->live)return 0;
        for(int j=0;j<s->n;j++){
            Run r=s->runs[j];
            if(r.y>=REV_H || r.image || r.x+r.n>WIDTH)return 0;
            if(i==18){
                if(r.x||r.n!=WIDTH||a->gloss[r.y])return 0;
                a->gloss[r.y]=r.value;
            }
            if(i>=20)for(int x=r.x;x<r.x+r.n;x++)a->offset[x+1]++;
        }
    }
    for(int x=0;x<WIDTH;x++){
        cursor[x]=a->offset[x];
        a->offset[x+1]+=a->offset[x];
    }
    a->ticks=malloc(a->offset[WIDTH]*sizeof(TickPaint));
    a->raw=calloc(WIDTH*REV_H,sizeof(unsigned));
    a->silver=malloc(WIDTH*REV_H*sizeof(unsigned));
    if(!a->ticks||!a->raw||!a->silver)return 0;
    for(int i=15;i<=31;i++){
        if(i==17||i==19)continue;
        Stamp *s=stamps+i;
        if(i==18)memcpy(a->silver,a->raw,WIDTH*REV_H*sizeof(unsigned));
        for(int j=0;j<s->n;j++){
            Run *r=s->runs+j;
            if(i<=16)put_run(a->raw,s,r,r->x,r->n);
            else put_run(a->silver,s,r,r->x,r->n);
            if(i>=20)for(int x=r->x;x<r->x+r->n;x++)
                a->ticks[cursor[x]++]=(TickPaint){r->y,r->value};
        }
    }
    a->valid=1;
    return 1;
}
static unsigned *color_plate(Scale *a,unsigned ink){
    if(!ink)return a->silver;
    for(int j=0;j<REV_COLORS;j++){
        if(a->key[j]==ink)return a->plate[j];
        if(a->key[j])continue;
        unsigned *p=malloc(WIDTH*REV_H*sizeof(unsigned));
        if(!p)return NULL;
        for(int y=0;y<REV_H;y++)fill_pixels(p+y*WIDTH,WIDTH,cover_color(ink,a->gloss[y]));
        scale_labels(p);
        a->key[j]=ink;a->plate[j]=p;
        return p;
    }
    return NULL;
}
static int vertical_ink(Stamp *s,unsigned *row){
    memset(row,0,WIDTH*sizeof(unsigned));
    if(!s->live||!s->n)return 1;
    int n=s->n/REV_H;
    if(n*REV_H!=s->n || n>3)return 0;
    for(int j=0;j<n;j++){
        Run r=s->runs[j];
        if(r.y||r.image||r.x+r.n>WIDTH)return 0;
        fill_pixels(row+r.x,r.n,r.value);
    }
    for(int j=n;j<s->n;j++){
        Run *r=s->runs+j,*q=r-n;
        if(r->x!=q->x||r->n!=q->n||r->value!=q->value||r->y!=q->y+1||r->image)return 0;
    }
    return 1;
}
static int render_scale(unsigned *dst){
    if(!in_full_scene || !valid_frame || subtree[16]){
        release_scale();return 0;
    }
    /* The moving gear glyphs can cross the rev scale, including the
       divider below it. Let the normal painter handle the whole overlay
       and its first uncovered frame before resuming column reuse. */
    for(int id=33;id<scene->n;id++){
        if(stamps[id].live && stamps[id].first<8){
            if(scale)scale->valid=0;
            return 0;
        }
    }
    if(scale && !scale->valid){
        scale->valid=1;
        return 0;
    }
    unsigned dirty=0;
    for(int b=0;b<8;b++)dirty|=affected[b];
    if(!dirty)return 0;
    if(!scale){
        if(!open_scale())release_scale();
        return 0;
    }
    Scale *a=scale;
    if(!vertical_ink(stamps+17,a->bar)||!vertical_ink(stamps+19,a->peak)){
        release_scale();return 0;
    }
    int x=0;
    while(x<WIDTH){
        unsigned ink=a->bar[x];
        if(a->valid==2 && ink==a->prev_bar[x] && a->peak[x]==a->prev_peak[x]){x++;continue;}
        if(!a->peak[x] && (!ink || (ink>>24)==255)){
            int start=x;
            while(x<WIDTH && !a->peak[x] && a->bar[x]==ink &&
                  (a->valid!=2 || a->prev_peak[x] || a->prev_bar[x]!=ink))x++;
            unsigned *plate=color_plate(a,ink);
            if(!plate){release_scale();return 0;}
            for(int y=0;y<REV_H;y++){
                int at=y*WIDTH+start;
                memcpy(dst+at,plate+at,4*(x-start));
            }
            continue;
        }
        unsigned marker=a->peak[x];
        for(int y=0;y<REV_H;y++){
            int at=y*WIDTH+x;
            unsigned v=cover_color(a->raw[at],ink);
            v=cover_color(v,a->gloss[y]);
            dst[at]=cover_color(v,marker);
        }
        for(int j=a->offset[x];j<a->offset[x+1];j++){
            TickPaint e=a->ticks[j];
            unsigned *p=dst+e.y*WIDTH+x;
            *p=cover_color(*p,e.ink);
        }
        x++;
    }
    memcpy(a->prev_bar,a->bar,sizeof a->bar);
    memcpy(a->prev_peak,a->peak,sizeof a->peak);
    a->valid=2;return 1;
}
