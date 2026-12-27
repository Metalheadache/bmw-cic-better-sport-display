/* The concentric lines of the tachometer are black coverage, applied
   after the illuminated arcs. Partition the actual recorded ink into
   64x16 tiles. Each word stores the linear pixel address and inverse
   alpha. Keep original order even where the stroke crosses itself. */
static unsigned *dial_ink;
static int ink_start[601];
static int prepare_ink(Stamp *s){
    int write[600]={0},n=0;
    for(int i=0;i<s->n;i++){
        Run r=s->runs[i];
        if(r.image||(r.value&0xffffffu))return 0;
        n+=r.n;
        for(int x=r.x;x<r.x+r.n;x++)write[20*(r.y>>4)+(x>>6)]++;
    }
    if(!n||n>65536)return 0;
    dial_ink=malloc(n*sizeof *dial_ink);
    if(!dial_ink)return 0;
    for(int t=0;t<600;t++){
        ink_start[t+1]=ink_start[t]+write[t];write[t]=ink_start[t];
    }
    for(int i=0;i<s->n;i++){
        Run r=s->runs[i];
        unsigned inv=(255-(r.value>>24))<<24;
        for(int x=r.x;x<r.x+r.n;x++)
            dial_ink[write[20*(r.y>>4)+(x>>6)]++]=inv|(r.y*WIDTH+x);
    }
    return 1;
}
static void apply_ink(unsigned *dst,Stamp *s,const unsigned *dirty){
    for(int b=s->first;b<=s->last;b++)for(unsigned v=dirty[b]&s->mask[b];v;v&=v-1){
        int t=20*b+__builtin_ctz(v);
        for(int j=ink_start[t];j<ink_start[t+1];j++){
            unsigned u=dial_ink[j],*d=dst+(u&0xffffffu);
            *d=(~u&0xff000000u)+scale_pixel(*d,u>>24);
        }
    }
}
