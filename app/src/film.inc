#include "film_map.inc"
static unsigned film_a[FILM_MAX];
static inline unsigned film_alpha(float v){return (255u*(unsigned)lroundf(v*256))>>8;}
static inline unsigned film_over(unsigned v,unsigned dst){
    return v+scale_pixel(dst,255-(v>>24));
}
/* Preserve the group boundary. A translucent parent gets the children
   first on transparent black. At unit opacity each child instead blends
   directly onto the illuminated background, with both rounding steps. */
#include "luma.inc"
static void film_fac(unsigned *dst){
    const unsigned short *code=film_codes;
    unsigned fac=film_alpha(Q(fac)->opacity);
    for(int k=0;k<13;k++){
        float op=k?nodes[107+k].opacity:0;
        unsigned panel=op<1?film_alpha(op):0;
        const unsigned *v=film_colors+film_base[k]*2;
        int count=film_base[k+1]-film_base[k];
        for(int i=0;i<count;i++,v+=2){
            unsigned ink=panel?scale_pixel(v[0],panel):0,hatch=v[1];
            film_a[i]=scale_pixel(film_over(ink,hatch),fac);
        }
        for(unsigned j=film_rows[k];j<film_rows[k+1];j++){
            unsigned r=film_spans[j],*p=dst+(r>>10);
            int n=r&1023;
            if(panel && n>=8){film_index(p,n,code,film_a);code+=n;continue;}
            for(int i=0;i<n;i++){
                unsigned h=film_a[*code++];
                if(h)p[i]=film_over(h,p[i]);
            }
        }
    }
}
static void film_plate(unsigned *dst){
    unsigned alpha=film_alpha(Q(plate)->opacity);
    int n=film_base[14]-film_base[13];
    for(int i=0;i<n;i++)film_a[i]=scale_pixel(film_colors[(film_base[13]+i)*2],alpha);
    const unsigned short *code=film_codes+sizeof(film_codes)/sizeof(*film_codes)-PLATE_PIXELS;
    for(unsigned j=film_rows[13];j<film_rows[14];j++){
        unsigned r=film_spans[j],*p=dst+(r>>10);
        int width=r&1023;film_index(p,width,code,film_a);code+=width;
    }
}
static void film_solid(unsigned *dst){
    const unsigned *src=film_interior;
    for(unsigned j=0;j<sizeof(film_lines)/4;j++){
        unsigned r=film_lines[j],n=r&1023;
        memcpy(dst+(r>>10),src,n*4);src+=n;
    }
    for(unsigned j=0;j<sizeof(film_edges)/4;j+=2){
        unsigned *d=dst+film_edges[j];
        *d=film_over(film_edges[j+1],*d);
    }
}
static int film_mode;
static void film_begin(void){
    film_mode=0;
    float a=Q(fac)->opacity;
    if(a<=0)return;
    if(a<1)for(int j=108;j<=119;j++)if(nodes[j].opacity>=1)return;
    unsigned *dst=(unsigned*)screen->data;
    if(a<1)film_fac(dst);
    film_mode=1;
    if(Q(plate)->opacity>0 && Q(plate)->opacity<1 && !Q(glint)->opacity && !ribbon_phase){
        film_plate(dst);film_mode=2;
    }
    if(Q(plate)->opacity==1 && !ribbon_phase)film_mode=3;
}
/* All pixels touched by this path have a fully opaque background.
   Compute the original per-channel multiply using its exact integer table. */
static __attribute__((always_inline)) inline unsigned film_mix(unsigned v,unsigned d){
    const unsigned char *p=film_scale+((v>>24)<<8);
    unsigned b=p[d&255],g=p[(d>>8)&255],r=p[(d>>16)&255];
    return 0xff000000u|((v&0xffffffu)+b+(g<<8)+(r<<16));
}
#include "wings.inc"
static int film_lit;
static void film_light(unsigned *out){
    const unsigned short *r=film_rle;
    unsigned *end=out+WIDTH*HEIGHT;
    while(out<end){
        unsigned v=*r++,color=film_lights[v>>1];
        if(!(v&1)){*out++=color;continue;}
        int n=*r++;
        while(n>=8){
            out[0]=out[1]=out[2]=out[3]=out[4]=out[5]=out[6]=out[7]=color;
            n-=8;out+=8;
        }
        while(n--)*out++=color;
    }
}
/* For a fade all runs are replayed in full. Keep the bounded set of
   possible run types outside the larger tiled drive loop. */
static __attribute__((noinline)) void film_replay(unsigned *dst,Stamp *s){
    if(film_mode==3 && s==stamps+120){film_solid(dst);return;}
    int side=0;
    if(film_lit){
        if(s==stamps+127||s==stamps+128)side=1;
        if(s==stamps+143||s==stamps+144)side=2;
    }
    int sparse=(s>=stamps+100 && s<=stamps+106);
    for(int i=0;i<s->n;i++){
        const Run *r=s->runs+i;
        unsigned *p=dst+r->y*WIDTH+r->x;
        int n=r->n,skip=0;
        if(wing_ready && s==stamps+143){
            if(r->x>=816)continue;
            if(r->x+n>816)n=816-r->x;
        }else if(side){
            int x=film_crop[r->y];
            if(side==1 && r->x<x){skip=x-r->x;n-=skip;if(n<=0)continue;p+=skip;}
            if(side==2 && r->x+n>WIDTH-x){n=WIDTH-x-r->x;if(n<=0)continue;}
        }
        if(r->image){
            const unsigned *src=(r->image>=3?s->strip:s->image)+r->value+skip;
            if(!(r->image&1)){memcpy(p,src,n*4);continue;}
            if(sparse){
                for(int j=0;j<n;j++){
                    unsigned c=src[j];
                    if(c)p[j]=film_mix(c,p[j]);
                }
            }else film_image(p,n,src);
            continue;
        }
        unsigned c=r->value,a=255-(c>>24);
        if(n==1){*p=film_mix(c,*p);continue;}
        if(a==0){
            for(;n>=8;p+=8,n-=8)p[0]=p[1]=p[2]=p[3]=p[4]=p[5]=p[6]=p[7]=c;
            while(n--)*p++=c;
        }else if(n>=8){
            unsigned d=*p,v=c+scale_pixel(d,a);
            for(int j=0;j<n;j++)p[j]=p[j]==d?v:film_mix(c,p[j]);
        }else while(n--){*p=film_mix(c,*p);p++;}
    }
}
