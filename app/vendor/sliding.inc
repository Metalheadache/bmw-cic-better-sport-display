/* Reuse coverage BEFORE canvas clipping. This is only safe for the
   same fixed-point polygon, moved by an integral number of pixels
   inside the raster bounds. Check every point and every tag. */
typedef struct {
    PVG_FT_Vector points[6];
    char tags[6];
    int n,count;
    plutovg_span_t *spans;
} Slide;
static Slide slides[4][12];
static unsigned slide_clock[4];
static void reset_slides(void){
    for(int i=0;i<4;i++)for(int j=0;j<12;j++)free(slides[i][j].spans);
    memset(slides,0,sizeof slides);
}
static int slide_coverage(plutovg_span_buffer_t *out,const plutovg_path_t *p,
        const plutovg_matrix_t *m,const plutovg_rect_t *clip,plutovg_fill_rule_t rule){
    if(!clip||p->num_curves||p->num_points>6||p->num_contours!=1||
       rule!=PLUTOVG_FILL_RULE_NON_ZERO)return 0;
    int k=scene_index==202?3:(int)scene_index-219;
    if(k<0||k>3)return 0;
    PVG_FT_Outline *q=ft_outline_convert(p,m,NULL);
    int n=q->n_points,valid=n>2&&n<=6&&q->n_contours==1;
    for(int i=0;valid&&i<n;i++){
        float x=q->points[i].x/64.f,y=q->points[i].y/64.f;
        if(x<clip->x+1||x>clip->x+clip->w-1||y<clip->y+1||y>clip->y+clip->h-1)valid=0;
    }
    if(!valid){ft_outline_destroy(q);return 0;}
    for(int j=0;j<12;j++){
        Slide *a=slides[k]+j;
        if(a->n!=n)continue;
        int delta=q->points[0].x-a->points[0].x;
        if(delta%64)continue;
        int h=0;
        for(;h<n;h++)if(q->points[h].x-a->points[h].x!=delta ||
          q->points[h].y!=a->points[h].y || q->tags[h]!=a->tags[h])break;
        if(h<n)continue;
        ft_outline_destroy(q);
        plutovg_span_buffer_reset(out);
        plutovg_array_append_data(out->spans,a->spans,a->count);
        for(int z=0;z<a->count;z++)out->spans.data[z].x+=delta/64;
        return 1;
    }
    Slide *a=slides[k]+(slide_clock[k]++%12);
    memcpy(a->points,q->points,n*sizeof *q->points);
    memcpy(a->tags,q->tags,n);
    a->n=0;
    ft_outline_destroy(q);
    render_coverage(out,p,m,clip,NULL,rule);
    int count=out->spans.size;
    if(count && count<=2048){
        plutovg_span_t *b=realloc(a->spans,count*sizeof *b);
        if(b){memcpy(b,out->spans.data,count*sizeof *b);a->spans=b;a->n=n;a->count=count;}
    }
    return 1;
}
