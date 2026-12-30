#ifdef __sh__
#pragma GCC optimize ("O3","no-math-errno")
#endif
#include "sh4.h"
/* Retain the exact source-over span sequence, not a flattened image:
 * rounding between overlapping children is part of the artwork.
 * All nodes belong to the pinned scene. Only the properties changed by
 * the motion code are part of the key. Dynamic strings must be copied. */
enum { BANDS=30, FULL=(1u<<20)-1 };
typedef struct {
    float x,width,r,size,weight,opacity,fill_op,dash0,dash1,rotation;
    const char *fill,*stroke;
    const char *path;
    char text[64],matrix[128],data[128],tint[32];
    int dots;
} DrawKey;
typedef struct {
    unsigned short x,y,n,image;
    unsigned value; /* premultiplied solid or offset into image data */
} Run;
typedef struct {
    DrawKey key;
    Run *runs,*scratch;
    unsigned *image;
    const unsigned *strip;
    int n,capacity,len,cap,live,seen,first,last;
    unsigned mask[BANDS];
    int borrowed,visits,band[BANDS+1];
} Stamp;
static Stamp main_stamps[MAX_NODES],*alternate,*stamps=main_stamps, *stack_order[MAX_NODES],*writing;
static Dot saved_dots[17][512];
static unsigned affected[BANDS];
/* A snapshot stores the exact sequence of composited layers below the
   first changing object in each tile. DFS rank is independent of visibility.
   Lower the cut before using a snapshot if any earlier object changed,
   including one which disappeared, changed group boundaries or moved. */
static unsigned *prefix;
static unsigned char rank_of[MAX_NODES];
static int rank_counter,learning;
static unsigned short cut[600], recache[600], next_tile[600], heads[MAX_NODES];
static unsigned active[BANDS];
/* Only raise the snapshot boundary after a persistent change of layer.
   A lower layer changing always invalidates the snapshot immediately. */
static unsigned short earliest[600],candidate[600],streak[600];
static void change_cut(Stamp *s){
    unsigned rank=rank_of[s-stamps];
    for(int b=s->first;b<=s->last;b++)for(unsigned v=s->mask[b];v;v&=v-1){
        int t=b*20+__builtin_ctz(v);
        if(rank<earliest[t])earliest[t]=rank;
            if(rank<cut[t]){cut[t]=rank;recache[t]=1;}
    }
}
static unsigned char subtree[MAX_NODES];
static int order_n,retaining,valid_frame;
static const char *old_bg;
static int waves_top,waves_bottom;
unsigned *display_record_target;
const unsigned *display_damage_mask(void){return valid_frame?affected:NULL;}
static int string_changed(char *dst,const char *src,size_t len){
    if(!src)src="";
    if(!strcmp(dst,src))return 0;
    if(strlen(src)>=len)fail("draw key too long");
    strcpy(dst,src);
    return 1;
}
/* Segment has fixed geometry and text. Only fill and opacity are animated.
 * Continue comparing every node, including invisible descendants, so a
 * subsequent reveal and all group fades retain the original paint order. */
static int scan_segment(Node *e,int parent){
    int id=e-nodes;
    rank_of[id]=(unsigned char)rank_counter++;
    DrawKey *p=&stamps[id].key;
    int diff=parent || p->opacity!=e->opacity ||
             p->fill_op!=e->fill_opacity || p->fill!=e->fill;
    p->opacity=e->opacity;
    p->fill_op=e->fill_opacity;
    p->fill=e->fill;
    int any=diff;
    for(int j=0;j<e->count;j++)any|=scan_segment(nodes+e->first+j,diff);
    subtree[id]=any;
    return any;
}

static int scan_changes(Node *e,int parent){
    int id=e-nodes;
    rank_of[id]=(unsigned char)rank_counter++;
    Stamp *s=stamps+id;
    DrawKey *p=&s->key;
    int diff=parent || p->opacity!=e->opacity || p->x!=e->x || p->width!=e->width ||
        p->r!=e->r || p->size!=e->font_size || p->weight!=e->font_weight ||
        p->fill_op!=e->fill_opacity || p->dash0!=e->dash[0] || p->dash1!=e->dash[1] ||
        p->rotation!=e->rotation || p->fill!=e->fill || p->stroke!=e->stroke;
    p->opacity=e->opacity;p->x=e->x;p->width=e->width;p->r=e->r;
    p->size=e->font_size;p->weight=e->font_weight;p->fill_op=e->fill_opacity;
    p->dash0=e->dash[0];p->dash1=e->dash[1];p->rotation=e->rotation;
    p->fill=e->fill;p->stroke=e->stroke;
    if(e->transform || p->matrix[0])diff|=string_changed(p->matrix,e->transform,sizeof p->matrix);
    if(e->textContent || p->text[0])diff|=string_changed(p->text,e->textContent,sizeof p->text);
    if(e->d!=scene->nodes[id].d){
        diff|=string_changed(p->data,e->d,sizeof p->data);
        if(!p->path)diff=1;
        p->path=p->data;
    }else if(p->path){diff=1;p->path=NULL;}
    if(e->dots){
        size_t bytes=e->dot_count*sizeof(Dot);
        Dot *a=dot_grid[e->dots-1],*b=saved_dots[e->dots-1];
        if(p->dots!=e->dot_count || memcmp(a,b,bytes)){
            memcpy(b,a,bytes);p->dots=e->dot_count;diff=1;
        }
    }
    /* Terrain builds some CSS colors in reusable, frame-local storage. */
    if(layout==7 && e->fill)diff|=string_changed(p->tint,e->fill,sizeof p->tint);

    int any=diff;
    for(int j=0;j<e->count;j++)any|=scan_changes(nodes+e->first+j,diff);
    subtree[id]=any;
    return any;
}
static inline unsigned region(int x,int n){
    return ((2u<<((x+n-1)>>6))-1u)&(~0u<<(x>>6));
}
static inline void touch(Stamp *s){
    if(learning)change_cut(s);
    for(int b=s->first;b<=s->last;b++)affected[b]|=s->mask[b];
}
static inline Run *append_run(int x,int y,int n){
    Stamp *s=writing;
    if(s->n==s->capacity){
        int cap=s->capacity?2*s->capacity:64;
        Run *r=realloc(s->runs,sizeof(Run)*cap);
        if(!r)fail("span cache");
        s->runs=r;s->capacity=cap;
    }
    int b=y>>4;
    if(b<s->first)s->first=b;
    if(b>s->last)s->last=b;
    s->mask[b]|=region(x,n);
    Run *r=s->runs+s->n++;
    r->x=x;r->y=y;r->n=n;return r;
}
static __attribute__((always_inline)) inline unsigned scale_pixel(unsigned v,unsigned a){
    unsigned l=(v&0xff00ffu)*a,h=((v>>8)&0xff00ffu)*a;
    l+=((l>>8)&0xff00ffu)+0x800080u;
    h+=((h>>8)&0xff00ffu)+0x800080u;
    return ((l>>8)&0xff00ffu)|(h&0xff00ff00u);
}
#include "rail.inc"
#include "plate.inc"
#include "motion_blit.inc"
#include "film.inc"
/* The Segment paths never move. Keep each distinct raster's coverage
 * and apply the current premultiplied color on every active fade step. */
typedef struct {plutovg_span_t *span;int n;} SegmentShape;
static SegmentShape seg_shapes[MAX_NODES];
/* The moving arcs and pointer outlines arrive in long single-color
   batches. Reserve once, keep the coverage math identical, and update the
   retained extent a band at a time instead of after every small span. */
static void record_batch(const plutovg_span_t *p,int count,unsigned color){
    Stamp *s=writing;
    if(count>s->capacity-s->n){
        int cap=(s->n+count+255)&~255;
        Run *r=realloc(s->runs,cap*sizeof *r);
        if(!r)fail("span cache");
        s->runs=r;s->capacity=cap;
    }
    Run *out=s->runs+s->n;
    int band=-1;
    unsigned bits=0;
    for(;count--;p++){
        unsigned v=p->coverage==255?color:scale_pixel(color,p->coverage);
        if(!v || !p->len)continue;
        int y=p->y>>4;
        if(y!=band){
            if(bits)s->mask[band]|=bits;
            band=y;bits=0;
            if(y<s->first)s->first=y;
            if(y>s->last)s->last=y;
        }
        bits|=region(p->x,p->len);
        *out++=(Run){p->x,p->y,p->len,0,v};
    }
    if(bits)s->mask[band]|=bits;
    s->n=out-s->runs;
}
void display_record_color(const plutovg_span_t *p,int count,unsigned color){
    if(layout==2 && writing && count>0){
        int id=writing-stamps;
        SegmentShape *sh=seg_shapes+id;
        const Node *e=nodes+id;
        if(!sh->span && e->d && !e->fill && e->fill_opacity<0 && !e->stroke && !e->group){
            sh->span=malloc((size_t)count*sizeof *p);
            if(sh->span){memcpy(sh->span,p,(size_t)count*sizeof *p);sh->n=count;}
        }
    }
    if(!color)return;
    if(count>=32 && layout==3 && turbo()){
        record_batch(p,count,color);
        return;
    }
    for(;count--;p++){
        unsigned v=p->coverage==255?color:scale_pixel(color,p->coverage);
        if(!v||!p->len)continue;
        Run *r=append_run(p->x,p->y,p->len);
        r->image=0;r->value=v;
        if(drive_base && plate_cache && writing>=stamps+219 && writing<=stamps+221)
            r->image=8+(writing-stamps-219);
    }
}
/* Immutable samples are keyed by the exact screen-space span, including
   its starting x. A shifted origin would change fixed-point rounding. */
void display_record_strip(const plutovg_span_t *p,const unsigned *strip,int opaque){
    Run *r=append_run(p->x,p->y,p->len);
    writing->strip=strip;
    r->image=opaque?4:3;r->value=p->y*112;
}
void display_record_image(unsigned *target,int n,const unsigned *src,unsigned coverage){
    if(!coverage||!n)return;
    /* The translucent hatch/panel group is the first foreground
       operation over the just-painted backdrop. Composite it once in
       the original order, skipping only mathematically clear pixels.
       No copy of the intermediate image has to survive a fade tick. */
    if(fade_base && writing==stamps+62){
        for(int k=0;k<n;k++){
            unsigned v=src[k];
            if(!v)continue;
            if(coverage!=255)v=scale_pixel(v,coverage);
            target[k]=v+scale_pixel(target[k],255-(v>>24));
        }
        return;
    }
    if(drive_base && writing==stamps+143){
        int x=(target-display_record_target)%WIDTH;
        if(x>=816)return;
        if(x+n>816)n=816-x;
    }
    /* Record flat runs exactly, including group opacity. Empty margins
       of a composited group have no contribution in source-over. */
    while(n && !*src){src++;target++;n--;}
    while(n && !src[n-1])n--;
    if(!n)return;
    Stamp *s=writing;
    int at=target-display_record_target;
    Run *r=append_run(at%WIDTH,at/WIDTH,n);
    if(src[0]==src[n-1]){
        int j=1;
        while(j<n && src[j]==src[0])j++;
        if(j==n){
            r->image=0;r->value=coverage==255?src[0]:scale_pixel(src[0],coverage);
            return;
        }
    }
    if(s->len+n>s->cap){
        int cap=s->cap+s->cap/4+2048;
        if(cap<s->len+n)cap=s->len+n;
        unsigned *v=realloc(s->image,cap*4);
        if(!v)fail("image cache");
        s->image=v;s->cap=cap;
    }
    r->image=1;r->value=s->len;
    unsigned *d=s->image+s->len;s->len+=n;
    if(coverage==255){
        unsigned shared=~0u;
        for(int k=0;k<n;k++){d[k]=src[k];shared&=src[k];}
        if((shared>>24)==255)r->image=2;
    }
    else if(fade_base && s>=stamps+100 && s<=stamps+106)
        for(int k=0;k<n;k++)d[k]=src[k]?scale_pixel(src[k],coverage):0;
    else for(int k=0;k<n;k++)d[k]=scale_pixel(src[k],coverage);
}
extern unsigned display_color(plutovg_color_t,float);
#include "numerals.inc"
#include "track_values.inc"
#include "stuttgart.inc"
#include "panels.inc"
#include "dial_mask.inc"
#include "readout.inc"
static void draw_body(Node *,Style);
/* Trim identical prefixes and suffixes of solid spans. The intervening
   spans are recomposited in order. An image run has external bytes, so it
   always terminates comparison. */
static Stamp swap_runs;
static inline int same_run(Run a,Run b){
    return (!a.image||a.image>=3)&&a.image==b.image&&a.value==b.value&&a.x==b.x&&a.y==b.y&&a.n==b.n;
}
static void narrow(Stamp *s){
    int lo=0,a=s->n,b=swap_runs.n;
    while(lo<a&&lo<b&&same_run(s->runs[lo],swap_runs.runs[lo]))lo++;
    while(a>lo&&b>lo&&same_run(s->runs[a-1],swap_runs.runs[b-1])){a--;b--;}
    if(a==lo&&b==lo)return;
    unsigned mask[BANDS]={0};
    if(layout==6 && s->n>64 && swap_runs.n>64){
        /* These four quadrilaterals are a single fill with sorted,
           non-overlapping coverage. Align matching runs by screen address.
           An image with changing source bytes never compares equal. */
        int u=lo,v=lo;
        while(u<a && v<b){
            Run *r=s->runs+u,*q=swap_runs.runs+v;
            if(same_run(*r,*q)){u++;v++;continue;}
            unsigned x=r->y*WIDTH+r->x,y=q->y*WIDTH+q->x;
            if(x<=y){mask[r->y>>4]|=region(r->x,r->n);u++;}
            if(y<=x){mask[q->y>>4]|=region(q->x,q->n);v++;}
        }
        for(;u<a;u++){Run *r=s->runs+u;mask[r->y>>4]|=region(r->x,r->n);}
        for(;v<b;v++){Run *r=swap_runs.runs+v;mask[r->y>>4]|=region(r->x,r->n);}
    }else{
    for(int j=lo;j<a;j++){
        Run *r=s->runs+j;mask[r->y>>4]|=region(r->x,r->n);
    }
    for(int j=lo;j<b;j++){
        Run *r=swap_runs.runs+j;mask[r->y>>4]|=region(r->x,r->n);
    }
    }
    unsigned rank=rank_of[s-stamps];
    for(int y=0;y<BANDS;y++){
        affected[y]|=mask[y];
        if(learning)for(unsigned v=mask[y];v;v&=v-1){
            int t=y*20+__builtin_ctz(v);
            if(rank<earliest[t])earliest[t]=rank;
            if(rank<cut[t]){cut[t]=rank;recache[t]=1;}
        }
    }
}
static void draw(Node *i,Style st){
    if(retaining && i->ridge)return;
    if(fade_base && film_mode && retaining && !depth){
        if(wing_ready && (i==Q(fac)||i==nodes+127||i==nodes+128||i==nodes+144))return;
        if(i==Q(fac) && i->opacity<1)return;
        if(film_mode==3 && (i==nodes+121||i==nodes+200||i==nodes+201))return;
        if(i==Q(plate) && film_mode==2)return;
    }
    if(!retaining||depth||writing||(i->group&&i->opacity*st.opacity>=1&&!i->dots&&!(drive_base&&plate_cache&&i==nodes+200))){
        draw_body(i,st);return;
    }
    if(st.opacity*i->opacity<=0)return;
    int id=i-nodes;
    if(drive_base && plate_cache && id==201)return;
    if(drive_base && (id==144 || (id>=131&&id<=132&&rail_enabled[0]) ||
        (id>=147&&id<=150&&rail_enabled[1])))return;
    Stamp *s=stamps+id;
    s->seen=1;
    stack_order[order_n++]=s;
    if(s->live && !subtree[id] && !(fade_base&&id==62) && !(drive_base && switch_base && (id==130||id==146)))return;
    if(drive_base && (id==130||id==146) && rail_enabled[id==146] &&
       s->live && s->n==352 && s->runs[0].image>=6){
        rail_change(s,id==146,id==146&&i->opacity==.72f?2:cached_glow==.45f);
        return;
    }
    /* Race's opaque left-aligned bar only changes at its moving end.
       Include both fractional pixel columns and leave the rest intact. */
    int edge=layout==1 && i==Q(bar) && s->live && s->n && s->runs[0].value==display_color(color(i->fill),1) &&
             i->width>=2 && s->runs[0].n>=2;
    int start=edge?(int)fmin(i->width,s->runs[0].n)-2:0;
    int end=edge?(int)fmax(i->width,s->runs[0].n)+2:0;
    if(end>WIDTH)end=WIDTH;
    int check=s->live && s->n && ((i->textContent && (layout==0||layout==1)) || (layout==0&&i==Q(ring)) ||
        (layout==3&&(i==Q(sl)||i==Q(sr)||i==Q(l0)||i==Q(l1)||i==Q(l2))) ||
        (layout==6&&(i==Q(Lghost)||i==Q(Rghost)||i==Q(Lfill)||i==Q(Rfill))));
    Label *label=label_key(i,st);
    if(check){
        Run *r=swap_runs.runs;int cap=swap_runs.capacity;
        swap_runs.runs=s->runs;swap_runs.capacity=s->capacity;swap_runs.n=s->n;
        s->runs=r;s->capacity=cap;
    }else if(s->live && !edge)touch(s);
    if(s->borrowed){s->borrowed=0;s->runs=s->scratch;s->scratch=NULL;}
    if(layout==3&&id==89){free(dial_ink);dial_ink=NULL;}
    s->visits=s->n=s->len=0;s->first=BANDS;s->last=-1;
    memset(s->mask,0,sizeof s->mask);
    if(!recall_label(label,s,i->textContent)){
        writing=s;display_record_target=(unsigned*)screen->data;
        if(drive_base && ((id==130&&rail_enabled[0])||(id==146&&rail_enabled[1])))
            rail_rows(s,id==146,id==146&&i->opacity==.72f?2:cached_glow==.45f);
        else if(drive_base && plate_cache && id==200)record_ribbon();
        else if(layout==2 && seg_shapes[id].span && *st.fill=='#'){
            SegmentShape *sh=seg_shapes+id;
            display_record_color(sh->span,sh->n,display_color(color(st.fill),st.opacity*i->opacity*st.fill_op));
        }else draw_body(i,st);
        writing=NULL;display_record_target=NULL;
        save_label(label,s,i->textContent);
    }
    s->live=1;
    if(check)narrow(s);
    else if(edge){
        for(int b=0;b<=7;b++)affected[b]|=region(start,end-start);
    }else touch(s);
}
static inline void fill_pixels(unsigned *dest,int n,unsigned v){
#ifdef DISPLAY_NATIVE_SPANS
    if(n>=16){
        relay_fill(dest,(unsigned)n>>3,v);
        dest+=(n&~7);n&=7;
    }
#endif
    if(n==3){dest[0]=dest[1]=dest[2]=v;return;}
    if(n==6){dest[0]=dest[1]=dest[2]=dest[3]=dest[4]=dest[5]=v;return;}
    for(;n>=8;n-=8,dest+=8)
        dest[0]=dest[1]=dest[2]=dest[3]=dest[4]=dest[5]=dest[6]=dest[7]=v;
    for(int j=0;j<n;j++)dest[j]=v;
}
/* The two source banks use one immutable x and length per row. Cache
   only exact pairs. A changed underlay always recomputes the blend. */
typedef struct {unsigned base,result;} Memo;
static Memo *strip_memo[2];
static int over_strip(unsigned *p,const unsigned *src,const Stamp *s,int n){
    int bank=s==stamps+146;
    Memo *cache=strip_memo[bank];
    if(!cache){
        cache=strip_memo[bank]=calloc(480*112,sizeof *cache);
        if(!cache)return 0;
    }
    Memo *row=cache+(src-s->strip);
    while(n>=4 && p[0] && p[1] && p[2] && p[3] && !((p[0]^row[0].base)|(p[1]^row[1].base)|(p[2]^row[2].base)|(p[3]^row[3].base))){
        p[0]=row[0].result;p[1]=row[1].result;p[2]=row[2].result;p[3]=row[3].result;
        p+=4;row+=4;src+=4;n-=4;
    }
    for(int i=0;i<n;i++){
        unsigned v=p[i];
        if(v&&row[i].base==v){p[i]=row[i].result;continue;}
        unsigned c=src[i];
        unsigned out=c+scale_pixel(v,255-(c>>24));
        row[i]=(Memo){v,out};p[i]=out;
    }
    return 1;
}
static __attribute__((always_inline)) inline void put_run(unsigned *pixel,Stamp *s,Run *r,int x,int n){
    unsigned *p=pixel+r->y*WIDTH+x;
    if(r->image==12){
        Numeral *d=race_part[r->value>>28];
        memcpy(p,d->paint.image+(r->y-d->top)*d->width+(x-d->first_x),n*4);return;
    }
    if(r->image==11){ribbon_blit(p,r,x,n);return;}
    if(r->image>=8){plate_blit(p,r,x,n);return;}
    if(r->image>=6){rail_blit(p,r,x,n);return;}
    if(r->image){
        const unsigned *src=(r->image>=3?s->strip:s->image)+r->value+(x-r->x);
        if(!(r->image&1)){memcpy(p,src,n*4);return;}
        if(r->image==3 && (s==stamps+146||s==stamps+130) && over_strip(p,src,s,n))return;
        for(int j=0;j<n;j++){
            unsigned v=src[j];
            p[j]=v+scale_pixel(p[j],255-(v>>24));
        }
    }else{
        unsigned v=r->value,a=255-(v>>24);
        if(!a)fill_pixels(p,n,v);
        else if(n>=5 && (layout==2||layout==5||layout==6||layout==1)){
            unsigned base=*p,over=v+scale_pixel(base,a);
            for(int j=0;j<n;j++)p[j]=p[j]==base?over:v+scale_pixel(p[j],a);
        }
#ifdef DISPLAY_NATIVE_SPANS
        else if(n>=8)relay_over(p,n,v,a);
#endif
        else if(n==1)*p=v+scale_pixel(*p,a);
        else if(layout==1 && n>=32){
            /* Race gloss over the flat bar. Check every covered word. */
            unsigned base=*p,over=v+scale_pixel(base,a);
            for(int j=0;j<n;j++)p[j]=p[j]==base?over:v+scale_pixel(p[j],a);
        }
        else for(int j=0;j<n;j++)p[j]=v+scale_pixel(p[j],a);
    }
}
/* Moving readouts invalidate all the tiles covering their own ink. Once
   the snapshot boundary has reached those tiles we can replay the entire
   stamp in paint order. Keep the small, solid text loop free of the large
   panel/gradient code, preserving 8-bit rounding for every edge sample. */
static __attribute__((noinline)) void replay_complex(unsigned *dst,Stamp *s,Run *r){
    put_run(dst,s,r,r->x,r->n);
}
static void replay_whole(unsigned *dst,Stamp *s){
    for(int j=0;j<s->n;j++){
        Run *r=s->runs+j;
        if(r->image){replay_complex(dst,s,r);continue;}
        unsigned *p=dst+r->y*WIDTH+r->x;
        unsigned v=r->value,a=255-(v>>24);
        int n=r->n;
        if(n==1){*p=a?v+scale_pixel(*p,a):v;continue;}
        if(!a){
            while(n>=4){p[0]=p[1]=p[2]=p[3]=v;p+=4;n-=4;}
            while(n--)*p++=v;
        }else{
            unsigned bg=*p,result=v+scale_pixel(bg,a);
            *p++=result;
            for(int k=1;k<n;k++,p++)*p=*p==bg?result:v+scale_pixel(*p,a);
        }
    }
}
static void replay(unsigned *dst,Stamp *s,const unsigned *mask){
    /* During either fade every row is already dirty. Keep paint order,
       avoid index construction, lookups and tile intersections. */
    if(fade_base){film_replay(dst,s);return;}
    if((layout==3||layout==6) && s->n && turbo()){
        int j=s->first;
        while(j<=s->last && !(s->mask[j]&~mask[j]))j++;
        if(j>s->last){replay_whole(dst,s);return;}
    }
    if(layout==2 && s->first<=s->last){
        int j=s->first;
        while(j<=s->last && !(s->mask[j]&~mask[j]))j++;
        if(j>s->last){
            for(int i=0;i<s->n;i++){Run *r=s->runs+i;put_run(dst,s,r,r->x,r->n);}
            return;
        }
    }
    if(layout==6 && s->first<=s->last && s->first==s->last &&
       !(s->mask[s->first]&~mask[s->first])){
        for(int i=0;i<s->n;i++){Run *r=s->runs+i;put_run(dst,s,r,r->x,r->n);}
        return;
    }
    int b=s->first;
    while(b<=s->last && !(mask[b]&s->mask[b]))b++;
    if(b>s->last)return;
    if(layout==3 && s==stamps+89 && (dial_ink||prepare_ink(s))){
        apply_ink(dst,s,mask);return;
    }
    /* Index persistent layers once. Stable bucketing preserves every
       source-over operation on each scanline, including fill then stroke. */
    if(!s->key.text[0] && !s->key.dots && s->n>=80 && s->visits<3 && ++s->visits==3){
        int pos[BANDS]={0};
        for(int i=0;i<s->n;i++)pos[s->runs[i].y>>4]++;
        s->band[0]=0;
        for(int j=0;j<BANDS;j++){
            s->band[j+1]=s->band[j]+pos[j];
            pos[j]=s->band[j];
        }
        Run *tmp=malloc(s->capacity*sizeof *tmp);
        if(tmp){
            for(int i=0;i<s->n;i++){
                Run a=s->runs[i];tmp[pos[a.y>>4]++]=a;
            }
            free(s->runs);s->runs=tmp;
        }else s->visits=0;
    }
    int indexed=s->visits==3;
    for(;b<=s->last;b++){
      if(!(mask[b]&s->mask[b]))continue;
      int end=indexed?s->band[b+1]:s->n;
      if(indexed && !(s->mask[b]&~mask[b])){
        for(int i=s->band[b];i<end;i++){
          Run *r=s->runs+i;put_run(dst,s,r,r->x,r->n);
        }
        continue;
      }
      for(int i=indexed?s->band[b]:0;i<end;i++){
        Run *r=s->runs+i;
        unsigned dirty=mask[r->y>>4];
        if(!dirty)continue;
        int x=r->x,n=r->n;
        if((x&63)+n<=64){
            if(dirty&(1u<<(x>>6)))put_run(dst,s,r,x,n);
        }else{
            unsigned bits=region(x,n),work=bits&dirty;
            if(bits==work){put_run(dst,s,r,x,n);continue;}
            while(work){
                int start=__builtin_ctz(work),end=start+__builtin_ctz(~(work>>start));
                int a=x>start*64?x:start*64,z=x+n<end*64?x+n:end*64;
                put_run(dst,s,r,a,z-a);work&=~0u<<end;
            }
        }
      }
      if(!indexed)break;
    }
}
/* Bucket changed tiles by the first layer that needs replay. Snapshot
   immediately before that layer, even when it is currently invisible. */
static void copy_tile(unsigned *to,const unsigned *from,int t){
    int at=(t/20)*16*WIDTH+(t%20)*64;
    for(int y=0;y<16;y++,at+=WIDTH){
        for(int x=0;x<64;x+=8){
            unsigned *d=to+at+x;const unsigned *s=from+at+x;
            unsigned a=s[0],b=s[1],c=s[2],e=s[3];
            d[0]=a;d[1]=b;d[2]=c;d[3]=e;
            a=s[4];b=s[5];c=s[6];e=s[7];d[4]=a;d[5]=b;d[6]=c;d[7]=e;
        }
    }
}
static void composite(unsigned *dst,unsigned base){
    memset(heads,0,sizeof heads);
    memset(active,0,sizeof active);
    int low=MAX_NODES;
    for(int b=0;b<BANDS;b++)for(unsigned v=affected[b];v;v&=v-1){
        int col=__builtin_ctz(v),t=b*20+col,r=cut[t];
        if(display_plan.layer){
            int now=earliest[t];
            if(now<=r || now>=MAX_NODES)streak[t]=0;
            else if(!streak[t] || now<candidate[t]){candidate[t]=now;streak[t]=1;}
            else if(++streak[t]>=display_plan.layer){
                cut[t]=r=candidate[t];streak[t]=0;recache[t]=1;
            }
        }
        if(r>=MAX_NODES)fail("missing layer");
        next_tile[t]=heads[r];heads[r]=t+1;
        if(r<low)low=r;
        if(!recache[t])continue;
        active[b]|=1u<<col;low=0;
        if(layout==6)copy_tile(dst,backdrop,t);
        else for(int j=0;j<16;j++)fill_pixels(dst+WIDTH*(b*16+j)+64*col,64,base);
    }
    int q=0;
    for(int i=0;i<order_n;i++){
        Stamp *s=stack_order[i];int r=rank_of[s-stamps];
        if(r<low)continue;
        for(;q<=r;q++)for(int h=heads[q];h;h=next_tile[h-1]){
            int t=h-1;
            if(recache[t]){copy_tile(prefix,dst,t);recache[t]=0;}
            else copy_tile(dst,prefix,t);
            active[t/20]|=1u<<(t%20);
        }
        replay(dst,s,active);
    }
    for(;q<rank_counter;q++)for(int h=heads[q];h;h=next_tile[h-1]){
        int t=h-1;
        if(recache[t]){copy_tile(prefix,dst,t);recache[t]=0;}
        else copy_tile(dst,prefix,t);
    }
}
/* Pair the two retained stamp banks with their exact composited images.
 * Both keep their original storage. On a polarity reversal update only
 * the changed nodes on that bank, then expose a full damage mask. */
static unsigned char *segment_base,*segment_other;
static int segment_warm;
#include "strip.inc"
static void retained_reset(void){
    release_scale();
    if(segment_other){
        screen->data=segment_base;
        free(segment_other);
        segment_other=segment_base=NULL;
    }
    segment_warm=0;
    free(dial_ink);dial_ink=NULL;
    for(int i=0;i<2;i++){free(strip_memo[i]);strip_memo[i]=NULL;}
    clear_labels();clear_track_values();clear_stuttgart();drop_digits();drop_panels();
    for(int id=0;id<MAX_NODES;id++)free(seg_shapes[id].span);
    memset(seg_shapes,0,sizeof seg_shapes);
    free(swap_runs.runs);memset(&swap_runs,0,sizeof swap_runs);
    free(prefix); prefix=NULL; learning=0;
    for(int j=0;j<MAX_NODES;j++){free(stamps[j].borrowed?stamps[j].scratch:stamps[j].runs);free(stamps[j].image);}
    Stamp *other=stamps==main_stamps?alternate:main_stamps;
    if(other)for(int j=0;j<MAX_NODES;j++){free(other[j].runs);free(other[j].image);}
    free(alternate);alternate=NULL;stamps=main_stamps;
    memset(main_stamps,0,sizeof main_stamps);
    valid_frame=retaining=0;writing=NULL;display_record_target=NULL;old_bg=NULL;
}
static void paint_retained(plutovg_color_t bg,Style initial){
    int fresh=!valid_frame||old_bg!=background||switch_base;
    int reused=0,reverse=0;
    if(!valid_frame)segment_warm=0;
    if(layout==2 && valid_frame && fresh){
        if(!alternate){
            alternate=calloc(MAX_NODES,sizeof *alternate);
            if(alternate){
                segment_base=screen->data;
                segment_other=malloc(WIDTH*HEIGHT*4);
            }
        }
        if(alternate){
            stamps=stamps==main_stamps?alternate:main_stamps;
            if(segment_other){
                screen->data=stamps==main_stamps?segment_base:segment_other;
                reverse=segment_warm;
                segment_warm=1;
            }
            reused=1;
        }
    }
    if(!valid_frame)for(int j=0;j<scene->n;j++){
        stamps[j].live=0;
        if(alternate)(stamps==main_stamps?alternate:main_stamps)[j].live=0;
    }
    old_bg=background;
    rank_counter=0;
    if(fresh){
        if(!prefix && (display_plan.layer||layout==0||layout==3||layout==5||layout==6))
            prefix=malloc(WIDTH*HEIGHT*4);
        memset(streak,0,sizeof streak);
        memset(cut,255,sizeof cut);
        memset(recache,0,sizeof recache);
    }
    memset(earliest,255,sizeof earliest);
    learning=prefix!=NULL&&!fresh;
    memset(affected,0,sizeof affected);
    order_n=0;
    if(layout==2){
        int changed=scan_segment(nodes,fresh&&!reused);
        if(!fresh&&!changed)return; /* tick already advanced. No damaged tiles. */
    }else scan_changes(nodes,fresh&&!reused&&(!switch_base||!valid_frame));
    retaining=1;
    draw(nodes,initial);
    retaining=0;
    for(int j=0;j<scene->n;j++){
        Stamp *s=stamps+j;
        if(s->live&&!s->seen){touch(s);s->live=0;}
        s->seen=0;
    }
    if(layout==7){
        int top=HEIGHT-1,bottom=0;
        for(int j=0;j<22;j++)for(int k=0;k<85;k++){
            int y=(int)ridges[j][k][1];
            if(y-5<top)top=y-5;
            if(y+5>bottom)bottom=y+5;
        }
        if(top<0)top=0;
        if(bottom>=HEIGHT)bottom=HEIGHT-1;
        int a=top<waves_top?top:waves_top,z=bottom>waves_bottom?bottom:waves_bottom;
        for(int b=a/16;b<=z/16;b++)affected[b]=FULL;
        waves_top=top;waves_bottom=bottom;
    }
    /* Britain: the engraved centres completely cover the turning metal.
       Bake only the opaque crop and reuse it while its heat is unchanged. */
    int bake[2]={0,0};
    if(layout==4)for(int side=0;side<2;side++){
        Node *dial=side?Q(Rdial):Q(Odial);
        float heat=nodes[dial->first+1].opacity;
        if(!dial_cache[side])dial_cache[side]=malloc(256*256*4);
        if(!dial_valid[side]||dial_heat[side]!=heat){
            bake[side]=1;
            dial_heat[side]=heat;
            dial_valid[side]=0;
            for(int j=7;j<23;j++)affected[j]|=region(112+800*side,256);
        }
    }
    unsigned *dst=(unsigned*)screen->data;
    unsigned v=plutovg_color_to_argb32(&bg);
    if(learning){composite(dst,v);return;}
    unsigned top_dirty[8];
    int strip=layout==1 && !fresh && render_scale(dst);
    if(strip){
        memcpy(top_dirty,affected,sizeof top_dirty);
        memset(affected,0,sizeof top_dirty);
    }
    for(int b=0;b<BANDS;b++){
        if(fresh&&!reverse)affected[b]=FULL;
        if(fade_base)continue;
        unsigned mask=affected[b];
        while(mask){
            int first=__builtin_ctz(mask),end=first+__builtin_ctz(~(mask>>first));
            int at=b*16*WIDTH+first*64,n=(end-first)*64;
            for(int y=0;y<16;y++,at+=WIDTH){
                if(layout==6)memcpy(dst+at,backdrop+at,4*n);
                else fill_pixels(dst+at,n,v);
            }
            mask&=~0u<<end;
        }
    }
    if(layout==7)for(int j=0;j<22;j++)draw(nodes+2+j,initial);
    for(int j=0;j<order_n;j++){
        Stamp *s=stack_order[j];
        if(layout==4 && (s==stamps+scene->q[K_Ogui] || s==stamps+scene->q[K_Rgui])){
            int side=s==stamps+scene->q[K_Rgui];
            if(dial_cache[side] && !bake[side] && dial_valid[side]){
                int x=112+800*side;
                for(int b=7;b<23;b++){
                    unsigned bits=affected[b]&region(x,256);
                    while(bits){
                        int start=__builtin_ctz(bits),end=start+__builtin_ctz(~(bits>>start));
                        int l=start*64>x?start*64:x,h=end*64<x+256?end*64:x+256;
                        for(int y=b*16;y<(b+1)*16;y++)
                            memcpy(dst+WIDTH*y+l,dial_cache[side]+256*(y-112)+l-x,(h-l)*4);
                        bits&=~0u<<end;
                    }
                }
                continue;
            }
            replay(dst,s,affected);
            if(dial_cache[side]){transfer_dial(side,1);dial_valid[side]=1;}
        }else replay(dst,s,affected);
    }
    if(reverse)for(int b=0;b<BANDS;b++)affected[b]=FULL;
    if(strip)memcpy(affected,top_dirty,sizeof top_dirty);
    valid_frame=1;
}

#ifdef __sh__
#pragma GCC reset_options
#endif
