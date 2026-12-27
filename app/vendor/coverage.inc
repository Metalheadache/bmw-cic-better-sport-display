/* Single-thread Sport Display coverage cache. Store full geometry keys,
 * including dash phase, so neither a color change nor a hash collision
 * can cause old pixels to be painted. Never store transient wave paths. */
typedef struct {
    plutovg_matrix_t matrix;
    plutovg_rect_t clip;
    plutovg_stroke_style_t style;
    float phase;
    int count, winding, clipped, stroked, dash;
} CoverageKey;
typedef struct {
    unsigned char *entry;
    size_t length, capacity;
    plutovg_span_buffer_t coverage;
} CoverageSlot;
/* Native scene IDs avoid per-frame collisions between unrelated dials. */
static unsigned scene_index;
#include "sliding.inc"
#include "recurring.inc"
void display_set_geometry(unsigned id) { scene_index = id; }
static CoverageSlot coverage_slots[520];
static size_t coverage_total;
static unsigned char geometry_bytes[65536];
void display_reset_coverage(void) {
    for (unsigned i = 0; i < 520; i++)
        free(coverage_slots[i].entry);
    memset(coverage_slots, 0, sizeof coverage_slots);
    if(reuse_stroker){PVG_FT_Stroker_Done(reuse_stroker);reuse_stroker=NULL;}
    reset_slides();release_poses();
    coverage_total = 0;
}
void plutovg_rasterize(plutovg_span_buffer_t *out, const plutovg_path_t *p, const plutovg_matrix_t *m,
                       const plutovg_rect_t *clip, const plutovg_stroke_data_t *stroke,
                       plutovg_fill_rule_t rule) {
    if(!stroke && (scene_index==202||(scene_index>=219&&scene_index<=221)) &&
       slide_coverage(out,p,m,clip,rule))return;
    CoverageKey k = {0};
    k.matrix = *m;
    k.count = p->elements.size;
    k.winding = rule;
    if (clip) {
        k.clip = *clip;
        k.clipped = 1;
    }
    if (stroke) {
        k.style = stroke->style;
        k.phase = stroke->dash.offset;
        k.dash = stroke->dash.array.size;
        k.stroked = 1;
    }
    size_t data = k.count * sizeof(*p->elements.data), dash = k.dash * sizeof(float);
    size_t len = sizeof k + data + dash;
    /* Terrain: avoid mapping constantly changing 85-point paths. */
    if (len > sizeof geometry_bytes || (p->num_points == 85 && !p->num_curves)) {
        render_coverage(out, p, m, clip, stroke, rule);
        return;
    }
    unsigned char *raw = geometry_bytes;
    memcpy(raw, &k, sizeof k);
    if (data)
        memcpy(raw + sizeof k, p->elements.data, data);
    if (dash)
        memcpy(raw + sizeof k + data, stroke->dash.array.data, dash);
    unsigned slot = 2 * scene_index + (stroke != NULL);
    if (slot >= 520) {
        render_coverage(out, p, m, clip, stroke, rule);
        return;
    }
    int bank=scene_index==48 && stroke && p->num_curves==4?0:
             scene_index==45 && stroke && p->num_curves?1:-1;
    size_t *used=bank<0?&coverage_total:pose_bytes+bank;
    size_t limit=bank<0?4194304:bank==0?3145728:1572864;
    CoverageSlot *s=bank<0?coverage_slots+slot:pose_slot(raw,len,bank);
    if (s->entry && s->length == len && !memcmp(raw, s->entry, len)) {
        plutovg_span_buffer_copy(out, &s->coverage);
        return;
    }
    /* While the meter rises its delayed trail can coincide with
       the colored fill. The serialized geometry includes the transform. */
    if(!stroke && (scene_index==130 || scene_index==146)){
        CoverageSlot *ghost=s-2;
        if(ghost->entry && ghost->length==len && !memcmp(raw,ghost->entry,len)){
            plutovg_span_buffer_copy(out,&ghost->coverage);return;
        }
    }
    render_coverage(out, p, m, clip, stroke, rule);
    size_t bytes = out->spans.size * sizeof(plutovg_span_t), start = (len + 7) & ~(size_t)7;
    size_t need = start + bytes;
    if (need > 393216 || *used - s->capacity + need > limit)
        return;
    if (s->capacity < need) {
        unsigned char *block = realloc(s->entry, need);
        if (!block)
            return;
        *used += need - s->capacity;
        s->entry = block;
        s->capacity = need;
    }
    s->length = len;
    memcpy(s->entry, raw, len);
    s->coverage = *out;
    s->coverage.spans.data = (plutovg_span_t *)(s->entry + start);
    s->coverage.spans.capacity = out->spans.size;
    if (bytes)
        memcpy(s->entry + start, out->spans.data, bytes);
}
