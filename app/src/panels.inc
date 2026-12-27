/* The twelve decorated panel groups have static children. Save their
   own pixels, before applying the animated parent opacity. Never include
   the background or flatten multiple independently animated groups. */
typedef struct {
    plutovg_matrix_t matrix;
    unsigned *samples;
    plutovg_span_t rows[HEIGHT];
    int count;
} Glass;
static Glass panels[13];
static Glass *glass_for(Node *i){
    if(layout!=6||depth||!writing||cv->state->clipping||cv->state->opacity!=1)return NULL;
    /* Only the stationary plate with an invisible moving highlight.
       Cache before its animated opacity, like the twelve side panels. */
    if(i==Q(plate) && fade_base && Q(glint)->opacity==0 &&
       (EQ(Q(strp)->transform,"translate(0.0 0.0)")||
        EQ(Q(strp)->transform,"translate(-0.0 0.0)"))){
        Glass *g=panels+12;
        if(!g->samples || !memcmp(&g->matrix,&cv->state->matrix,sizeof g->matrix))return g;
    }
    int index=i-nodes;
    if(index<108||index>119||i->first!=176+2*(index-108)||i->count!=2)return NULL;
    Glass *g=panels+index-108;
    if(g->samples && memcmp(&g->matrix,&cv->state->matrix,sizeof g->matrix))return NULL;
    return g;
}
static void record_glass(Glass *g,float alpha){
    unsigned coverage=(255u*(unsigned)lroundf(alpha*256))>>8;
    const unsigned *src=g->samples;
    for(int j=0;j<g->count;j++){
        plutovg_span_t r=g->rows[j];
        display_record_image(display_record_target+WIDTH*r.y+r.x,r.len,src,coverage);
        src+=r.len;
    }
}
static void cache_glass(Glass *g,plutovg_matrix_t m,int count,const display_row_t *rows){
    int n=0;
    for(int j=0;j<count;j++)n+=group_rows[j].len;
    if(!n||n>(g==panels+12?120000:24000))return;
    unsigned *p=g->samples=malloc(n*sizeof *p);
    if(!p)return;
    g->matrix=m;g->count=count;
    for(int j=0;j<count;j++){
        plutovg_span_t r=g->rows[j]=group_rows[j];
        const display_row_t *row=rows+r.y;
        memcpy(p,row->data+(r.x-row->start),r.len*sizeof *p);p+=r.len;
    }
}
/* Fixed Stuttgart triangles are keyed by the actual canvas transform
   and both colors. Recurrent needle poses can skip stroke generation. */
typedef struct {
    plutovg_matrix_t matrix;
    unsigned fill,stroke;
    int count,first,last;
    unsigned mask[BANDS];
    Run *runs;
} Pose;
static Pose needles[5][12];
static unsigned cursor[5];
static Pose *needle_slot(Node *i,Style st){
    if(layout!=3||!writing||depth||cv->state->clipping||st.opacity!=1||st.fill_op!=1)return NULL;
    int index=i-nodes;
    int k=index==Q(n_rpm)->first?0:index==Q(n_clt)->first?1:index==Q(n_oil)->first?2:
          index==Q(n_volt)->first?3:index==Q(n_fuel)->first?4:-1;
    if(k<0||i->d!=scene->nodes[index].d||!i->stroke||!st.fill||writing->n)return NULL;
    unsigned fill=display_color(color(st.fill),1),edge=display_color(color(i->stroke),i->stroke_opacity);
    for(int j=0;j<12;j++){
        Pose *p=needles[k]+j;
        if(p->count && p->fill==fill && p->stroke==edge &&
           !memcmp(&p->matrix,&cv->state->matrix,sizeof p->matrix))return p;
    }
    Pose *p=needles[k]+(cursor[k]++%12);
    p->count=0;p->matrix=cv->state->matrix;p->fill=fill;p->stroke=edge;
    return p;
}
static void store_pose(Pose *p,Stamp *s){
    if(!s->n||s->n>512||s->len)return;
    Run *q=realloc(p->runs,s->n*sizeof(Run));
    if(!q)return;
    p->runs=q;p->count=s->n;p->first=s->first;p->last=s->last;
    memcpy(p->mask,s->mask,sizeof p->mask);
    memcpy(p->runs,s->runs,s->n*sizeof(Run));
}
static int recall_pose(Pose *p,Stamp *s){
    if(!p->count||p->count>s->capacity)return 0;
    memcpy(s->runs,p->runs,p->count*sizeof(Run));
    memcpy(s->mask,p->mask,sizeof s->mask);
    s->n=p->count;s->first=p->first;s->last=p->last;
    return 1;
}
static void drop_panels(void){
    for(int j=0;j<12;j++){
        free(panels[j].samples);
        for(int k=0;k<5;k++)free(needles[k][j].runs);
    }
    free(panels[12].samples);
    memset(panels,0,sizeof panels);memset(needles,0,sizeof needles);
}
