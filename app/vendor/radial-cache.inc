/* Each fixed radial geometry can reuse the exact table index computed
 * by the original gradient evaluator. Opacity and stop colors remain live.
 * Validate the transform and the entire clip before reusing a sample. */
typedef struct {
    plutovg_matrix_t matrix;
    float values[6];
    plutovg_spread_method_t spread;
    int count;
    size_t size;
    plutovg_span_t *spans;
    uint16_t *index;
} RadialMap;
static RadialMap maps[4];
static size_t mapped_bytes;
static int cover_center;
void display_ring_center(int center){cover_center=center;}
void display_free_maps(void){
    free_hatch();opaque_under=0;free_panels();
    for(int i=0;i<4;i++) free(maps[i].spans);
    memset(maps,0,sizeof maps);
    mapped_bytes=0;
    cover_center=0;
}
static const uint16_t *radial_map(const radial_gradient_values_t *v,
       const gradient_data_t *g,const plutovg_span_buffer_t *spans){
    if(v->extended||v->a==0||!spans->spans.size)return NULL;
    int n=spans->spans.size;
    size_t geom=n*sizeof(plutovg_span_t);
    RadialMap *m=NULL;
    for(int j=0;j<4;j++){
        RadialMap *p=maps+j;
        if(!p->spans){m=p;break;}
        if(p->count==n && p->spread==g->spread &&
           !memcmp(&p->matrix,&g->matrix,sizeof p->matrix)&&
           !memcmp(p->values,&g->values.radial,sizeof p->values)&&
           !memcmp(p->spans,spans->spans.data,geom))return p->index;
    }
    if(!m)return NULL;
    size_t pixels=0;
    for(int i=0;i<n;i++)pixels+=spans->spans.data[i].len;
    size_t bytes=geom+pixels*sizeof(uint16_t);
    if(mapped_bytes+bytes>1572864)return NULL;
    m->spans=malloc(bytes);
    if(!m->spans)return NULL;
    mapped_bytes+=bytes;
    m->count=n;m->matrix=g->matrix;m->spread=g->spread;m->size=bytes;
    memcpy(m->values,&g->values.radial,sizeof m->values);
    memcpy(m->spans,spans->spans.data,geom);
    m->index=(uint16_t*)(m->spans+n);
    gradient_data_t ids=*g;
    for(int j=0;j<COLOR_TABLE_SIZE;j++)ids.colortable[j]=j;
    uint16_t *out=m->index;
    for(int i=0;i<n;i++){
        const plutovg_span_t *s=m->spans+i;
        int left=s->len,x=s->x;
        while(left){
            uint32_t tmp[BUFFER_SIZE];
            int l=plutovg_min(left,BUFFER_SIZE);
            fetch_radial_gradient(tmp,v,&ids,s->y,x,l);
            for(int j=0;j<l;j++)*out++=(uint16_t)tmp[j];
            x+=l;left-=l;
        }
    }
    return m->index;
}
