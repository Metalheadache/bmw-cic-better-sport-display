/* M Track rail labels vary in tenths of a pixel. Their anchor, string,
   winding rule and position are fixed during a face load. The boost value
   moves as it fades, so its glyphs need the full transform and the exact
   accumulated advance. Keep opacity out of both keys and apply it live.
   Clipping, partial groups and both scene fades use the normal renderer. */
typedef struct { unsigned char x,y,len,coverage; } TrackSpan;
typedef struct {
    TrackSpan *span;
    unsigned short n,x,y;
    const char *face;
    float size,origin;
    unsigned code;
    plutovg_matrix_t matrix;
    unsigned mask[5];
} TrackShape;
enum { RAIL_SIZES=9*121+6*61, TRACK_SLOTS=1024, TRACK_COUNT=RAIL_SIZES+TRACK_SLOTS };
static TrackShape *track_shapes;
static size_t track_bytes;
static unsigned track_pixel[256];
static void clear_track_values(void){
    if(track_shapes){
        for(int k=0;k<TRACK_COUNT;k++)free(track_shapes[k].span);
        free(track_shapes);track_shapes=NULL;
    }
    track_bytes=0;
}
static int track_shape(TrackShape *a,Node *i,Style st,unsigned code,float origin){
    const char *face=i->font_weight==700&&i->bold?i->bold:i->face;
    if(a->span && a->size==st.size && a->face==face && a->origin==origin && a->code==code &&
       !memcmp(&a->matrix,&cv->state->matrix,sizeof a->matrix))return 1;
    if(!code)geometry(i,st);
    else{
        display_set_geometry(i-nodes);
        plutovg_canvas_new_path(cv);
        plutovg_font_face_get_glyph_path(font(face),st.size,origin,i->y,code,cv->path);
    }
    plutovg_rasterize(&cv->fill_spans,cv->path,&cv->state->matrix,&cv->clip_rect,NULL,cv->state->winding);
    plutovg_canvas_new_path(cv);
    const plutovg_span_t *sp=cv->fill_spans.spans.data;
    int n=cv->fill_spans.spans.size;
    if(n<=0||n>1024||track_bytes-a->n*sizeof(TrackSpan)+n*sizeof(TrackSpan)>2048*1024)return 0;
    int x=sp[0].x,y=sp[0].y;
    for(int k=1;k<n;k++)if(sp[k].x<x)x=sp[k].x;
    /* Compact offsets can span at most five adjacent 16-pixel bands. */
    for(int k=0;k<n;k++){
        if((unsigned)(sp[k].x-x)>255 || (unsigned)(sp[k].y-y)>63 ||
           (k && sp[k].y<sp[k-1].y) || sp[k].len<=0 || sp[k].len>255)return 0;
    }
    TrackSpan *p=realloc(a->span,n*sizeof *p);
    if(!p)return 0;
    for(int k=0;k<n;k++)p[k]=(TrackSpan){sp[k].x-x,sp[k].y-y,sp[k].len,sp[k].coverage};
    track_bytes=track_bytes-a->n*sizeof *p+n*sizeof *p;
    *a=(TrackShape){p,n,x,y,face,st.size,origin,code,cv->state->matrix,{0}};
    for(int k=0;k<n;k++)a->mask[(sp[k].y>>4)-(y>>4)]|=region(sp[k].x,sp[k].len);
    return 1;
}
static void track_paint(const TrackShape *a,unsigned ink){
    Stamp *s=writing;
    int b=a->y>>4,e=(a->y+a->span[a->n-1].y)>>4;
    if(s->first>b)s->first=b;
    if(s->last<e)s->last=e;
    for(int k=b;k<=e;k++)s->mask[k]|=a->mask[k-b];
    Run *r=s->runs+s->n;
    /* Premultiplied white has four equal channels. Preserve the same
       rounded integer product as scale_pixel with just one multiply. */
    if((ink&255)*0x1010101u==ink){
        unsigned white=ink&255;
        for(int k=0;k<a->n;k++){
            TrackSpan part=a->span[k];
            unsigned c=white*part.coverage;
            unsigned v=((c+(c>>8)+128)>>8)*0x1010101u;
            if(v)*r++=(Run){a->x+part.x,a->y+part.y,part.len,0,v};
        }
    }else{
        for(int k=0;k<a->n;k++){
            TrackSpan part=a->span[k];
            unsigned v=part.coverage==255?ink:scale_pixel(ink,part.coverage);
            if(v)*r++=(Run){a->x+part.x,a->y+part.y,part.len,0,v};
        }
    }
    s->n=(int)(r-s->runs);
}
static int track_room(int n){
    Stamp *s=writing;
    if(s->n+n>s->capacity){
        Run *p=realloc(s->runs,sizeof *p*(s->n+n+128));
        if(!p)return 0;
        s->capacity=s->n+n+128;s->runs=p;
    }
    return 1;
}
static int track_value(Node *i, Style st){
    int id=i-nodes,boost=i==Q(v_volt);
    if((!boost&&(id<66||id>80))||!writing||depth||cv->state->clipping||i->stroke||
       *st.fill!='#'||!turbo())return 0;
    if(!track_shapes){
        track_shapes=calloc(TRACK_COUNT,sizeof *track_shapes);
        if(!track_shapes)return 0;
        for(unsigned v=0;v<256;v++)track_pixel[v]=on_pixel(v*0x1010101u,0xff030409u);
    }
    unsigned ink=display_color(color(st.fill),st.opacity*st.fill_op);
    if(!boost){
        int step=(int)(st.size*10+.5f)-300;
        if((unsigned)step>(id<75?120:60))return 0;
        TrackShape *a=track_shapes+(id<75?(id-66)*121+step:9*121+(id-75)*61+step);
        if(!track_shape(a,i,st,0,0)||!track_room(a->n))return 0;
        track_paint(a,ink);
        return 1;
    }
    const char *text=i->textContent;
    int n=strlen(text);
    if(!n||n>5||!EQ(st.anchor,"start")||i->bold)return 0;
    plutovg_font_face_t *face=font(i->face);
    float advance=0;
    /* Both drive backgrounds are exactly #030409 under this readout.
       No preceding foreground crosses this rectangle. Store one opaque
       run per row, including the small gaps between glyphs. */
    enum { STRIDE=130, TOP=405, ROWS=55, WORDS=STRIDE*ROWS };
    Stamp *s=writing;
    if(s->n||s->len||(ink&255)*0x1010101u!=ink)return 0;
    if(s->cap<WORDS){
        unsigned *img=realloc(s->image,WORDS*sizeof *img);
        if(!img)return 0;
        s->image=img;s->cap=WORDS;
    }
    int end[ROWS]={0},start[ROWS];
    unsigned white=ink&255;
    for(int j=0;j<n;j++){
        unsigned c=text[j];
        if((c<'0'||c>'9')&&c!='.'&&c!='-')return 0;
        float origin=i->x+advance,step;
        plutovg_font_face_get_glyph_metrics(face,st.size,c,&step,NULL,NULL);
        advance+=step;
        unsigned slot=(((unsigned)(int)(cv->state->matrix.f*10+.5f)*31+c)*37+j*79)%TRACK_SLOTS;
        TrackShape *a=track_shapes+RAIL_SIZES+slot;
        if(!track_shape(a,i,st,c,origin))return 0;
        /* Check disjoint coverage on every row before splitting a path.
           This also guards against a changed glyph/advance in an asset. */
        for(int k=0;k<a->n;k++){
            TrackSpan p=a->span[k];
            unsigned y=a->y+p.y-TOP;
            int x=a->x+p.x;
            if(y>=ROWS || x+p.len>STRIDE || end[y]>x)return 0;
            unsigned *row=s->image+y*STRIDE;
            if(!end[y])start[y]=x;
            else for(int g=end[y];g<x;g++)row[g]=0xff030409u;
            unsigned v=white*p.coverage;
            unsigned pixel=track_pixel[(v+(v>>8)+128)>>8];
            for(int g=0;g<p.len;g++)row[x+g]=pixel;
            end[y]=x+p.len;
        }
    }
    s->len=WORDS;
    for(int y=0;y<ROWS;y++)if(end[y]){
        Run *r=append_run(start[y],TOP+y,end[y]-start[y]);
        r->image=2;r->value=y*STRIDE+start[y];
    }
    return 1;
}
