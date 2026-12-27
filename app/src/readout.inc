/* Whole, already shaped runs for the variable-width numerals. Entries
   belong to a single frozen text node. Compare the string and matrix
   exactly. The live stamp borrows the immutable span array until the
   next change. A direct-mapped collision only costs another draw. */
typedef struct {
    Run *runs;
    char text[8];
    int n,first,last;
    unsigned mask[BANDS];
    plutovg_matrix_t matrix;
} Label;
static Label labels[640];
static size_t label_bytes;
static void clear_labels(void){
    for(int j=0;j<640;j++)free(labels[j].runs);
    memset(labels,0,sizeof labels);
    label_bytes=0;
}
static Label *label_key(Node *i,Style st){
    if(!i->textContent || st.opacity!=1 || st.fill_op!=1 || i->opacity!=1 ||
       cv->state->clipping || i->clip || i->transform ||
       !((layout==3&&i==Q(rpm))||(layout==6&&(i==Q(rpm)||i==Q(speed)))))return NULL;
    const Node *original=scene->nodes+(i-nodes);
    if(i->font_size!=original->font_size || i->font_weight!=original->font_weight ||
       i->fill!=original->fill || i->fill_opacity!=original->fill_opacity ||
       i->x!=original->x || i->stroke!=original->stroke || !i->text_anchor)return NULL;
    unsigned v=0;
    const char *p=i->textContent;
    while(*p){
        if(*p<'0'||*p>'9'||p-i->textContent>=6)return NULL;
        v=v*10+(*p++-'0');
    }
    return labels+(layout==6&&i==Q(speed)?512+v%128:(v/10)%512);
}
static int recall_label(Label *a,Stamp *s,const char *text){
    if(!a || !a->runs || strcmp(text,a->text) ||
       memcmp(&cv->state->matrix,&a->matrix,sizeof a->matrix))return 0;
    /* Park the owned scratch buffer until the next miss. A cache hit
       must neither orphan that memory nor free the borrowed array. */
    s->scratch=s->runs;
    s->borrowed=1;s->runs=a->runs;s->n=a->n;
    s->first=a->first;s->last=a->last;
    memcpy(s->mask,a->mask,sizeof s->mask);return 1;
}
static void save_label(Label *a,Stamp *s,const char *text){
    if(!a || s->len || !s->n)return;
    size_t bytes=s->n*sizeof(Run);
    if(label_bytes-a->n*sizeof(Run)+bytes>4*1024*1024)return;
    Run *runs=realloc(a->runs,bytes);
    if(!runs)return;
    label_bytes=label_bytes-a->n*sizeof(Run)+bytes;
    a->runs=runs;memcpy(a->runs,s->runs,bytes);
    a->matrix=cv->state->matrix;a->n=s->n;a->first=s->first;a->last=s->last;
    memcpy(a->mask,s->mask,sizeof a->mask);strcpy(a->text,text);
}
