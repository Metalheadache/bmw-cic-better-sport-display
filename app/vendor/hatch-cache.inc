/* Store the original filtered samples of the 7x7 hatch. Only samples
 * contributing nonzero alpha need an operation. Verify the source row,
 * transform, spans and opacity before using the sparse representation. */
typedef struct {
    plutovg_matrix_t transform;
    unsigned stripe[7];
    int alpha,count;
    plutovg_span_t *spans;
    struct HatchPixel {unsigned x,value;} *ink;
    int *rows;
} HatchCache;
static HatchCache hatch_cache;
static void free_hatch(void){
    free(hatch_cache.spans);free(hatch_cache.ink);free(hatch_cache.rows);
    memset(&hatch_cache,0,sizeof hatch_cache);
}
static int on_hatch(plutovg_surface_t *surface,plutovg_operator_t op,const texture_data_t *texture,
    const plutovg_span_buffer_t *spans,const uint32_t *stripe,int fdx){
    HatchCache *h=&hatch_cache;
    int n=spans->spans.size;
    if(n<=0||op!=PLUTOVG_OPERATOR_SRC_OVER||display_record_target)return 0;
    const plutovg_span_t *a=spans->spans.data;
    if(!h->spans){
        size_t capacity=0;
        for(int i=0;i<n;i++)capacity+=a[i].len;
        if(capacity>240000)return 0;
        h->spans=malloc(n*sizeof(*h->spans));
        h->ink=malloc(capacity*sizeof(*h->ink));
        h->rows=malloc((n+1)*sizeof(int));
        if(!h->spans||!h->ink||!h->rows){free_hatch();return 0;}
        memcpy(h->spans,a,n*sizeof(*a));h->count=n;
        h->transform=texture->matrix;h->alpha=texture->const_alpha;
        memcpy(h->stripe,stripe,28);
        int p=0;
        for(int j=0;j<n;j++){
            h->rows[j]=p;
            float cx=a[j].x+.5f,cy=a[j].y+.5f;
            int fx=(int)((texture->matrix.c*cy+texture->matrix.a*cx+texture->matrix.e)*FIXED_SCALE)-HALF_POINT;
            unsigned cov=(a[j].coverage*texture->const_alpha)>>8;
            for(int i=0;i<a[j].len;i++,fx+=fdx){
                int u=(fx>>16)%7;if(u<0)u+=7;
                unsigned l=stripe[u],r=stripe[u==6?0:u+1];
                unsigned v=interpolate_4_pixels(l,r,l,r,(fx&65535)>>8,0);
                if(cov<255)v=BYTE_MUL(v,cov);
                if(v)h->ink[p++]=(struct HatchPixel){(unsigned)i,v};
            }
        }
        h->rows[n]=p;
        if(p>0){
            struct HatchPixel *small=realloc(h->ink,p*sizeof *small);
            if(small)h->ink=small;
        }
    }else if(h->count!=n||h->alpha!=texture->const_alpha||
      memcmp(&h->transform,&texture->matrix,sizeof h->transform)||memcmp(h->stripe,stripe,28)||
      memcmp(h->spans,a,n*sizeof *a))return 0;
    for(int j=0;j<n;j++){
        uint32_t *row=display_at(surface,a[j].y,a[j].x);
        for(int i=h->rows[j];i<h->rows[j+1];i++){
            unsigned v=h->ink[i].value,x=h->ink[i].x;
            row[x]=v+BYTE_MUL(row[x],plutovg_alpha(~v));
        }
    }
    return 1;
}
