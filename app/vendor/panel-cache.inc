/* Reuse only the source samples. The destination under each M Track
 * panel changes with the glow, the moving highlights and the fades. */
typedef struct {
    gradient_data_t gradient;
    int count;
    plutovg_span_t *spans;
    uint32_t *pixels;
} Panel;
static Panel panels[5];
/* Two bounded, immutable sample banks for the sloping meters. A different
   opacity, origin, transform or length goes through the standard sampler. */
typedef struct {
    gradient_data_t gradient;
    int ready;
    unsigned short x[480],n[480],opaque[480];
    uint32_t pixels[480*112];
} Strip;
static Strip *strips[2];
static Strip *strip_for(const gradient_data_t *g,int id){
    if(!strips[id])strips[id]=calloc(1,sizeof(Strip));
    Strip *s=strips[id];
    if(!s)return NULL;
    const gradient_data_t *k=&s->gradient;
    if(!s->ready){s->gradient=*g;s->ready=1;}
    if(g->spread!=k->spread||
       memcmp(&g->values.linear,&k->values.linear,sizeof k->values.linear)||
       memcmp(&g->matrix,&k->matrix,sizeof k->matrix)||
       memcmp(g->colortable,k->colortable,sizeof k->colortable))return NULL;
    return s;
}
extern void display_record_strip(const plutovg_span_t *,const unsigned *,int);
static int panel_id;
static size_t panel_bytes;
void display_panel(int id) { panel_id = id; }
static void free_panels(void) {
    for (int i = 0; i < 5; ++i) {
        free(panels[i].pixels);
        free(panels[i].spans);
    }
    for(int i=0;i<2;i++){free(strips[i]);strips[i]=NULL;}
    memset(panels, 0, sizeof panels);
    panel_id = 0;
    panel_bytes = 0;
}
static uint32_t *panel_samples(const linear_gradient_values_t *v, const gradient_data_t *g,
                               const plutovg_span_buffer_t *runs) {
    int n = runs->spans.size;
    if (!panel_id || panel_id>5 || !n) return NULL;
    Panel *p = &panels[panel_id - 1];
    size_t bytes = n * sizeof(plutovg_span_t);
    if (p->spans) {
        const gradient_data_t *k = &p->gradient;
        if (n != p->count || g->spread != k->spread ||
            memcmp(&g->values.linear, &k->values.linear, sizeof k->values.linear) ||
            memcmp(&g->matrix, &k->matrix, sizeof k->matrix) ||
            memcmp(g->colortable, k->colortable, sizeof k->colortable) ||
            memcmp(runs->spans.data, p->spans, bytes)) return NULL;
        return p->pixels;
    }
    size_t size = 0;
    for (int i = 0; i < n; ++i) size += runs->spans.data[i].len;
    if (panel_bytes + bytes + 4 * size > 1310720) return NULL;
    p->pixels = malloc(4 * size);
    if (!p->pixels) return NULL;
    p->spans = malloc(bytes);
    if (!p->spans) {
        free(p->pixels);
        p->pixels = NULL;
        return NULL;
    }
    panel_bytes += bytes + 4 * size;
    memcpy(p->spans, runs->spans.data, bytes);
    p->count = n;
    p->gradient = *g;
    uint32_t *out = p->pixels;
    for (int i = 0; i < n; ++i) {
        const plutovg_span_t *s = p->spans + i;
        for (int x = 0; x < s->len;) {
            int len = plutovg_min(s->len - x, BUFFER_SIZE);
            fetch_linear_gradient(out, v, g, s->y, s->x + x, len);
            out += len;
            x += len;
        }
    }
    return p->pixels;
}
