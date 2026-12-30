/* The rolling readouts use a pure Y translation. Cache each disjoint
   glyph before the stationary dial clip. The phase only selects a slot:
   check every point at the rasterizer's 26.6 precision before reusing
   coverage. Never assume that translating a float by an integer preserves
   the fractional bits at a half-unit boundary. */
typedef struct {float y; int fixed;} RollPoint;
typedef struct {unsigned short x,y;unsigned char n,coverage;} RollSpan;
typedef struct {
    const char *face;
    float size,x,y,shift;
    int n,count,left,right,origin;
    unsigned code;
    RollPoint *points;
    RollSpan *spans;
} RollGlyph;
enum {ROLL_SLOTS=5*5*12*10};
static RollGlyph *rollers;
static size_t roll_bytes;

static void clear_stuttgart(void){
    if(rollers){
        for(int k=0;k<ROLL_SLOTS;k++)free(rollers[k].points);
        free(rollers);rollers=NULL;
    }
    roll_bytes=0;
}
static int roll_hit(RollGlyph *g,float dy,int origin){
    for(int j=0;j<g->n;j++){
        RollPoint p=g->points[j];
        if((int)((p.y+dy)*64.f+.5f)!=p.fixed+64*origin)return 0;
    }
    return 1;
}

static int roll_build(RollGlyph *g,plutovg_font_face_t *font_face,const char *face,
                      float size,float x,float y,float shift,unsigned code,int origin){
    plutovg_path_t *path=plutovg_canvas_get_path(cv);
    plutovg_canvas_new_path(cv);
    plutovg_font_face_get_glyph_path(font_face,size,x,y,code,path);
    plutovg_matrix_t anchor;
    plutovg_matrix_init_translate(&anchor,shift,0);
    plutovg_path_transform(path,&anchor);
    const plutovg_matrix_t *matrix=&cv->state->matrix;
    int n=path->num_points;
    if(n<=0||n>256){plutovg_canvas_new_path(cv);return 0;}
    plutovg_rasterize(&cv->fill_spans,path,matrix,&cv->clip_rect,NULL,cv->state->winding);
    int count=cv->fill_spans.spans.size;
    size_t old=g->n*sizeof(RollPoint)+g->count*sizeof(RollSpan);
    size_t bytes=n*sizeof(RollPoint)+count*sizeof(RollSpan);
    if(count<=0||count>2048||roll_bytes-old+bytes>2*1024*1024){plutovg_canvas_new_path(cv);return 0;}
    RollPoint *points=realloc(g->points,bytes);
    if(!points){plutovg_canvas_new_path(cv);return 0;}
    roll_bytes+=bytes;roll_bytes-=old;
    RollSpan *spans=(RollSpan *)(points+n);
    *g=(RollGlyph){NULL,size,x,y,shift,n,count,WIDTH,0,origin,code,points,spans};
    int used=0,ok=1;
    for(int j=0;j<path->elements.size;){
        const plutovg_path_element_t *e=path->elements.data+j;
        for(int k=1;k<e->header.length;k++){
            float py=e[k].point.y;
            if(used>=n || py<82 || py>HEIGHT-(y==416?42:82)){ok=0;break;}
            points[used++]=(RollPoint){py,(int)((py+matrix->f)*64.f+.5f)-64*origin};
        }
        j+=e->header.length;
    }
    plutovg_canvas_new_path(cv);
    if(!ok||used!=n)return 0;
    for(int j=0;j<count;j++){
        plutovg_span_t r=cv->fill_spans.spans.data[j];
        if(r.len<=0||r.len>255)return 0;
        if(r.x<g->left)g->left=r.x;
        if(r.x+r.len>g->right)g->right=r.x+r.len;
        spans[j]=(RollSpan){r.x,r.y,r.len,r.coverage};
    }
    g->face=face;
    return 1;
}
static int stuttgart_digits(Node *i,Style st){
    if(!i->textContent || !writing || writing->n || depth || !turbo() ||
       !cv->state->clipping || st.opacity!=1 || st.fill_op!=1 || i->stroke ||
       !EQ(st.fill,"#ffffff") || !EQ(st.anchor,"middle"))return 0;
    int id=i-nodes;
    int bank=id==60||id==61?0:id==67||id==68?1:id==74||id==75?2:
             id==81||id==82?3:id==96||id==97?4:-1;
    const plutovg_matrix_t *matrix=&cv->state->matrix;
    if(bank<0 || cv->state->winding!=PLUTOVG_FILL_RULE_NON_ZERO || matrix->a!=1||matrix->d!=1||matrix->b||matrix->c||matrix->e||
       matrix->f < -80 || matrix->f > 80)return 0;
    int origin=(int)(matrix->f+100)-100;
    int phase=(int)((matrix->f-origin)*10+.5f);
    if(phase<0||phase>=10 || (i->y==416 && (origin < -40 || origin > 40)))return 0;
    int rows=cv->state->clip_spans.spans.size;
    const plutovg_span_t *clip=cv->state->clip_spans.spans.data;
    if(!rows)return 0;
    for(int j=0;j<rows;j++)if(clip[j].y!=clip[0].y+j)return 0;
    const char *text=i->textContent,*f=i->face;
    if(i->font_weight==700 && i->bold)f=i->bold;
    int len=strlen(text);
    if(!len||len>5)return 0;
    if(!rollers)rollers=calloc(ROLL_SLOTS,sizeof *rollers);
    if(!rollers)return 0;
    plutovg_font_face_t *face=font(f);
    const unsigned short *ids=NULL;
    for(unsigned j=0;j<sizeof figures/sizeof *figures;j++)
        if(EQ(f,figures[j].file))ids=figures[j].ids;
    float x[5],advance=0;
    RollGlyph *parts[5];unsigned code[5];
    for(int j=0;j<len;j++){
        int ch=text[j],d=ch=='.'?10:ch=='-'?11:ch-'0';
        if(ch!='-' && ch!='.' && (ch<'0'||ch>'9'))return 0;
        parts[j]=rollers+(((bank*5+j)*12+d)*10+phase);
        code[j]=ids&&d<10?0x110000+ids[d]:(unsigned)ch;
        float a;
        plutovg_font_face_get_glyph_metrics(face,st.size,code[j],&a,NULL,NULL);
        x[j]=i->x+advance;advance+=a;
    }
    float shift=-advance*.5f;
    display_set_geometry(id);
    for(int j=0;j<len;j++){
        RollGlyph *g=parts[j];
        if(g->face!=f || g->size!=st.size || g->code!=code[j] || g->x!=x[j] ||
           g->y!=i->y || g->shift!=shift || !roll_hit(g,matrix->f,origin)){
            if(!roll_build(g,face,f,st.size,x[j],i->y,shift,code[j],origin))return 0;
        }
        if(j && parts[j-1]->right>g->left)return 0;
    }
    /* The source glyphs cannot overlap. Reserve their combined upper
       bound once, then intersect the exact original clip for each row. */
    Stamp *s=writing;
    int total=0;
    for(int j=0;j<len;j++)total+=parts[j]->count;
    if(total>s->capacity){
        int capacity=(total+255)&~255;
        Run *runs=realloc(s->runs,capacity*sizeof *runs);
        if(!runs)return 0;
        s->capacity=capacity;s->runs=runs;
    }
    Run *end=s->runs;
    for(int j=0;j<len;j++){
        RollGlyph *g=parts[j];
        int offset=origin-g->origin-clip[0].y;
        for(int k=0;k<g->count;k++){
            RollSpan r=g->spans[k];
            int row=r.y+offset;
            if((unsigned)row>=(unsigned)rows)continue;
            plutovg_span_t c=clip[row];
            int l=r.x>c.x?r.x:c.x;
            int h=r.x+r.n<c.x+c.len?r.x+r.n:c.x+c.len;
            unsigned alpha=c.coverage==255?r.coverage:c.coverage*r.coverage/255;
            if(h<=l || !alpha)continue;
            *end++=(Run){l,c.y,h-l,0,alpha*0x01010101u};
            int b=c.y>>4;
            if(s->first>b)s->first=b;
            if(s->last<b)s->last=b;
            s->mask[b]|=region(l,h-l);
        }
    }
    s->n=end-s->runs;
    return 1;
}
