/* Exact positioned digits. A slot is private to one node, digit and
   column. No translation of a previously sampled outline. Retain original
   positions before anchor shift, including the font's floating advances.
   Fall back to the joint path if any painted row touches another digit. */
typedef struct {
    Stamp paint;
    const char *font;
    float x,y,shift,size;
    unsigned ink,edge;
    plutovg_matrix_t matrix;
    unsigned short left[128],right[128];
    int top,bottom;
    unsigned first_x,width;
} Numeral;
static Numeral digits[10][10];
/* Michroma uses several advance widths. A 4, 7 or 9 in the middle
   can move every digit in a centred number. Preserve several exact
   positions per digit in Race, with a full key check before reuse.
   Optional, allocated only while this face is open. */
enum { RACE_WAYS=6 };
typedef struct {
    Numeral glyph[RACE_WAYS];
    uint32_t age[RACE_WAYS];
} Positions;
static Positions *positions;
static uint32_t position_clock;
enum { RACE_SLOTS=80 }; /* Five RPM and three speed columns. */
/* The fixed centre of Race has an opaque black background behind the
   RPM readout. Bake fill and stroke into a row only inside this area,
   and replay only after the normal digit disjointness check passes. */
/* The retained RPM stamp references its own columns. Replacing a glyph
   changes the serial in each Run so narrow() compares the complete,
   previous stamp even if its old glyph was evicted. */
static Numeral *race_part[5];
static unsigned race_seq;
static Run *race_scratch;
static int race_capacity;
static void bake_number(Numeral *d,unsigned column){
    Stamp *a=&d->paint;

    unsigned l=WIDTH,r=0;
    for(int y=0;y<d->bottom-d->top;y++){
        if(d->left[y]<l)l=d->left[y];
        if(d->right[y]>r)r=d->right[y];
    }
    if(l<432 || r>848 || l>=r || d->top<176 || d->bottom>400)return;
    for(int j=0;j<a->n;j++)if(a->runs[j].image)return;
    int width=r-l,n=width*(d->bottom-d->top);
    if(n>a->cap){
        unsigned *p=realloc(a->image,n*4);
        if(!p)return;
        a->image=p;a->cap=n;
    }
    d->first_x=l;d->width=width;
    for(int j=0;j<n;j++)a->image[j]=0xff000000u;
    for(int j=0;j<a->n;j++){
        Run q=a->runs[j];
        unsigned *p=a->image+(q.y-d->top)*width+(q.x-l);
        unsigned v=q.value,alpha=255-(v>>24);
        if(alpha)for(int k=0;k<q.n;k++)p[k]=v+scale_pixel(p[k],alpha);
        else for(int k=0;k<q.n;k++)p[k]=v;
    }
    unsigned sequence=(++race_seq)&0xfffffffu;
    /* Retain only compact row descriptors. Share the unbaked scratch
       list across positions since only one outline is recorded at a time. */
    Run *row=malloc(128*sizeof *row);
    if(!row)return;
    if(a->capacity>race_capacity){
        free(race_scratch);
        race_scratch=a->runs;
        race_capacity=a->capacity;
    }else free(a->runs);
    a->runs=row;a->capacity=128;a->n=0;
    for(int y=0;y<d->bottom-d->top;y++){
        int x=d->left[y],w=d->right[y]-x;
        if(w>0)a->runs[a->n++]=(Run){x,d->top+y,w,12,(column<<28)|sequence};
    }
}
static Numeral *race_digit(int col,int digit,Numeral *fallback,float x,float shift,
                           unsigned ink,unsigned edge){
    if(!positions)positions=calloc(RACE_SLOTS,sizeof *positions);
    if(!positions)return fallback;
    Positions *p=&positions[col*10+digit];
    unsigned slot=0;
    for(unsigned k=0;k<RACE_WAYS;k++){
        Numeral *v=p->glyph+k;
        if(!v->font || (v->x==x && v->shift==shift && v->ink==ink && v->edge==edge)){
            slot=k;
            break;
        }
        if(p->age[k]<p->age[slot])slot=k;
    }
    p->age[slot]=++position_clock;
    return p->glyph+slot;
}
static void drop_digits(void){
    for(int j=0;j<10;j++)for(int k=0;k<10;k++)free(digits[j][k].paint.runs);
    memset(digits,0,sizeof digits);
    free(race_scratch);race_scratch=NULL;race_capacity=0;
    memset(race_part,0,sizeof race_part);race_seq=0;
    if(positions){
        for(int j=0;j<RACE_SLOTS;j++)for(int k=0;k<RACE_WAYS;k++)
            {free(positions[j].glyph[k].paint.runs);free(positions[j].glyph[k].paint.image);}
        free(positions);
        positions=NULL;
        position_clock=0;
    }
}
static int numerals(Node *i,Style st){
    if(!writing || depth || cv->state->clipping || i->dash[1]>0 ||
       !((layout==6&&drive_base&&(i==Q(speed)||i==Q(rpm))) || ((layout==0)&&i==Q(rpm)) ||
          (layout==1&&(i==Q(speed)||i==Q(gear)))))return 0;
    const char *s=i->textContent,*f=i->font_weight==700&&i->bold?i->bold:i->face;
    int n=strlen(s);
    if(!n||n>5||*st.fill!='#'||(i->stroke && *i->stroke!='#'))return 0;
    const unsigned short *ids=NULL;
    for(unsigned j=0;j<sizeof figures/sizeof *figures;j++)
        if(EQ(f,figures[j].file))ids=figures[j].ids;
    plutovg_font_face_t *face=font(f);
    float advance=0,x[5];
    unsigned code[5];
    for(int j=0;j<n;j++){
        if(s[j]<'0'||s[j]>'9')return 0;
        code[j]=ids?0x110000+ids[s[j]-'0']:(unsigned)s[j];
        float a;
        plutovg_font_face_get_glyph_metrics(face,st.size,code[j],&a,NULL,NULL);
        x[j]=i->x+advance;advance+=a;
    }
    float shift=EQ(st.anchor,"start")?0:-advance*(EQ(st.anchor,"middle")?.5f:1);
    unsigned ink=display_color(color(st.fill),st.opacity*st.fill_op);
    unsigned edge=i->stroke?display_color(color(i->stroke),st.opacity*i->stroke_opacity):0;
    Stamp *dst=writing;
    if(dst->n)return 0;
    Numeral *part[5];
    int total=0;
    for(int j=0;j<n;j++){
        int digit=s[j]-'0';
        int speed=(layout==6||layout==1)&&i==Q(speed);
        Numeral *d=&digits[j+(speed?5:0)][digit];
        int centre=layout==1 && i==Q(gear) && i->font_size<100 && st.opacity==1;
        if(centre || (layout==1 && speed && j<3 && st.opacity==1))
            d=race_digit(j+(speed?5:0),digit,d,x[j],shift,ink,edge);
        part[j]=d;
        Stamp *a=&d->paint;
        if(d->font!=f || d->x!=x[j] || d->y!=i->y || d->shift!=shift ||
           d->ink!=ink || d->edge!=edge || d->size!=st.size ||
           memcmp(&cv->state->matrix,&d->matrix,sizeof d->matrix)){
            d->font=NULL;
            if(centre && positions && race_capacity>a->capacity){
                free(a->runs);a->runs=race_scratch;a->capacity=race_capacity;
                race_scratch=NULL;race_capacity=0;
            }
            a->n=0;a->first=BANDS;a->last=-1;
            memset(a->mask,0,sizeof a->mask);
            writing=a;
            display_set_geometry(i-nodes);
            plutovg_canvas_new_path(cv);
            plutovg_path_t *path=plutovg_canvas_get_path(cv);
            plutovg_font_face_get_glyph_path(face,st.size,x[j],i->y,code[j],path);
            if(!EQ(st.anchor,"start")){
                plutovg_matrix_t m;
                plutovg_matrix_init_translate(&m,shift,0);
                plutovg_path_transform(path,&m);
            }
            paint(st.fill);
            plutovg_canvas_set_opacity(cv,st.opacity*st.fill_op);
            plutovg_canvas_fill_preserve(cv);
            if(i->stroke){
                paint(i->stroke);
                plutovg_canvas_set_opacity(cv,st.opacity*i->stroke_opacity);
                plutovg_canvas_set_line_width(cv,i->stroke_width);
                if(i->round_join)plutovg_canvas_set_line_join(cv,PLUTOVG_LINE_JOIN_ROUND);
                plutovg_canvas_stroke(cv);
            }
            plutovg_canvas_new_path(cv);
            writing=dst;
            d->top=a->first*16;d->bottom=(a->last+1)*16;
            if(!a->n||d->bottom-d->top>128)return 0;
            memset(d->left,255,sizeof d->left);
            memset(d->right,0,sizeof d->right);
            for(int k=0;k<a->n;k++){
                Run r=a->runs[k];int y=r.y-d->top;
                if(d->left[y]>r.x)d->left[y]=r.x;
                if(d->right[y]<r.x+r.n)d->right[y]=r.x+r.n;
            }
            if(centre && positions)bake_number(d,j);
            d->font=f;d->x=x[j];d->y=i->y;d->shift=shift;
            d->size=st.size;d->ink=ink;d->edge=edge;d->matrix=cv->state->matrix;
        }
        for(int h=0;h<j;h++){
            Numeral *p=part[h];
            int lo=p->top>d->top?p->top:d->top,hi=p->bottom<d->bottom?p->bottom:d->bottom;
            for(int y=lo;y<hi;y++)
                if(p->right[y-p->top]>d->left[y-d->top])return 0;
        }
        if(centre)race_part[j]=d;
        total+=a->n;
    }
    if(total>dst->capacity){
        Run *p=realloc(dst->runs,(total+256)*sizeof *p);
        if(!p)return 0;
        dst->runs=p;dst->capacity=total+256;
    }
    for(int j=0;j<n;j++){
        Stamp *a=&part[j]->paint;
        if(dst->first>a->first)dst->first=a->first;
        if(dst->last<a->last)dst->last=a->last;
        for(int b=a->first;b<=a->last;b++)dst->mask[b]|=a->mask[b];
        memcpy(dst->runs+dst->n,a->runs,a->n*sizeof(Run));dst->n+=a->n;
    }
    return 1;
}
