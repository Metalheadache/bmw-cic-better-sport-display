/* Shared, immutable scanline recipes. Standard rasterization is the
   fallback for missing assets, noncanonical endpoints or hot oil. */
#include "offsets.inc"
extern long cfw_file_size(int,const char *);
extern long cfw_file_read(int,const char *,uint32_t,void *,uint32_t);
static unsigned char *atlas;
static int top_key[2],rail_enabled[2];
static void open_rails(void){
    if(cfw_file_size(1,"rails.bin")!=RAIL_BYTES)return;
    unsigned char *p=malloc(RAIL_BYTES);
    if(!p)return;
    for(unsigned i=0;i<RAIL_BYTES;){
        unsigned n=RAIL_BYTES-i;if(n>262144)n=262144;
        if(cfw_file_read(1,"rails.bin",i,p+i,n)!=(long)n){free(p);return;}
        i+=n;
    }
    /* Reject an incomplete or stale cache before following any offsets. */
    unsigned u=0,v=0;
    for(unsigned i=0;i<RAIL_BYTES/4;i++){u+=((const unsigned*)p)[i];v+=u;}
    if(u!=RAIL_SUM||v!=RAIL_WEIGHT){free(p);return;}
    atlas=p;
}
static void rail_key(int left,double a,double y,double b){
    int t=(int)(y*10+.5),x=(int)(a*10+.5),z=(int)(b*10+.5);
    int d=4040-t;
    int side=!left;
    if(left)x=12800-x;
    int k=x-9580-(d*46)/100;
    top_key[side]=d>=0&&d<=3300&&(unsigned)k<=1&&z==(left?13500-x:x-1040)?d*2+k:-1;
}
static void rail_rows(Stamp *s,int side,int bank){
    (void)s;
    const unsigned *off=rail_offset[side];
    const unsigned *pos=(const unsigned*)(atlas+off[0]);
    int key=top_key[side];
    unsigned start=pos[key],count=pos[key+1]-start;
    const unsigned char *ids=atlas+off[1]+start;
    const unsigned *index=(const unsigned*)(atlas+off[2]);
    for(int j=0;j<352;j++){
        int y=j+64,center=958+(404-y)*46/100;
        int x=side?center-109:1280-center-8;
        unsigned id=(unsigned)(j+count-340)<count?ids[j+count-340]:0;
        Run *r=append_run(x,y,side?128:84);
        r->value=index[j]+(id*(side?3:2)+bank)*3;
        r->image=6+side;
    }
}
static void rail_blit(unsigned *dst,const Run *r,int x,int n){
    unsigned side=r->image-6;
    const unsigned *off=rail_offset[side];
    const unsigned *parts=(const unsigned*)(atlas+off[3])+r->value;
    const unsigned char *raw=atlas+off[4];
    int start=x-r->x;
    for(int j=0;n&&j<3;j++){
        int a=j==0?0:j==1?(side?6:9):side?107:77;
        int b=j==0?(side?6:9):j==1?(side?107:77):r->n;
        if(start>=b)continue;
        int m=n<b-start?n:b-start;
        unsigned link=parts[j];
        if(link&0x80000000u){
            const unsigned short *keys=(const unsigned short*)(raw+(link&0x7fffffffu))+start-a;
            const unsigned *palette=(const unsigned*)(atlas+off[5]);
            int h=0;
            for(;h+4<=m;h+=4){
                dst[h]=palette[keys[h]];dst[h+1]=palette[keys[h+1]];
                dst[h+2]=palette[keys[h+2]];dst[h+3]=palette[keys[h+3]];
            }
            for(;h<m;h++)dst[h]=palette[keys[h]];
        }else memcpy(dst,raw+link+4*(start-a),4*m);
        n-=m;start+=m;dst+=m;
    }
}
/* A height change usually affects only the antialiased boundaries of
   previously filled rows. Compare the exact slice identities and update
   only the tiles whose composited colors could have changed. */
static void rail_change(Stamp *s,int side,int bank){
    const unsigned *off=rail_offset[side];
    const unsigned *pos=(const unsigned*)(atlas+off[0]);
    const unsigned *parts=(const unsigned*)(atlas+off[3]);
    int key=top_key[side];
    unsigned start=pos[key],count=pos[key+1]-start;
    const unsigned char *ids=atlas+off[1]+start;
    const unsigned *index=(const unsigned*)(atlas+off[2]);
    const unsigned rank=rank_of[s-stamps];
    for(unsigned j=0;j<352;j++){
        unsigned id=j+count>=340&&j<340?ids[j+count-340]:0;
        unsigned current=index[j]+(id*(side?3:2)+bank)*3;
        Run *r=s->runs+j;
        if(current==r->value)continue;
        const unsigned *a=parts+current,*b=parts+r->value;
        r->value=current;
        unsigned mask=0,x=r->x,split=side?107:77,edge=side?6:9;
        if(a[0]!=b[0])mask|=region(x,edge);
        if(a[1]!=b[1])mask|=region(x+edge,split-edge);
        if(a[2]!=b[2])mask|=region(x+split,r->n-split);
        unsigned band=(j+64)>>4;
        affected[band]|=mask;
        if(learning)for(;mask;mask&=mask-1){
            unsigned t=band*20+__builtin_ctz(mask);
            if(rank<earliest[t])earliest[t]=rank;
            if(rank<cut[t]){cut[t]=rank;recache[t]=1;}
        }
    }
}
