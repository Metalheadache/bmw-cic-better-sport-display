#include "freestanding.h"
extern void cfw_log(const char *,...);
/* Single-thread native player. Scene data compiled from the frozen SVG exports. */
#include "render.h"
#include "tnum.h"
#include <setjmp.h>
#pragma STDC FP_CONTRACT OFF
#include "../vendor/plutovg-private.h"
static int left[4][HEIGHT], right[4][HEIGHT];
static plutovg_span_t group_rows[HEIGHT];
#include <math.h>
#include <stdlib.h>
#include <string.h>
#include <stdio.h>

typedef struct {
    const char *tag, *face, *bold, *d, *textContent, *fill, *stroke, *transform, *text_anchor, *data_c,
        *patternTransform, *stop_color;
    float x, y, width, height, rx, cx, cy, r, font_size, font_weight, fill_opacity, stroke_opacity,
        stroke_width, pathLength, offset, stop_opacity, x1, x2, y1, y2, center, opacity, dash[2], rotation;
    double data_v, data_a, data_b;
    int dots, dot_count, first, count, group, clip, round_join, user, ridge;
} Node;
#include "scene.inc"
static const Scene *scene;
static Node nodes[MAX_NODES];
static const char *background;
static jmp_buf on_error;
static plutovg_path_t *paths[MAX_NODES];
extern void display_set_geometry(unsigned);
typedef struct {
    float x, y, size;
    const char *face, *anchor;
    char content[64];
} TextRun;
static TextRun text_cache[MAX_NODES];
typedef struct {
    short x, y, w;
} Dot;
static Dot dot_grid[17][512];
static plutovg_span_t dot_spans[512 * 11];
#define fail(...)                                                                                          \
    do {                                                                                                   \
        cfw_log(__VA_ARGS__);                                                                      \
        longjmp(on_error, 1);                                                                              \
    } while (0)
#define Q(k) (&nodes[scene->q[K_##k]])
#define G(k, i) (&nodes[scene->g[G_##k].ids[i]])
#define COUNT(k) scene->g[G_##k].n
static Node *definition(const char *s) {
    for (int i = 0; scene->defs[i].key; i++)
        if (!strcmp(scene->defs[i].key, s))
            return nodes + scene->defs[i].index;
    fail("unknown gradient %s", s);
}
static plutovg_canvas_t *cv;
/* Keep the parent canvases reachable if a nested draw exits via fail(). */
static plutovg_canvas_t *parents[4];
static plutovg_surface_t *screen, *metal, *hatch;
static plutovg_surface_t *layers[4];
static display_row_t working_rows[4][HEIGHT];
/* Keep only the widest active row at each depth. Clear it after
 * compositing and re-center the allocation on the next first write. */
void display_grow_row(display_row_t *r,int l,int h,int x,int end) {
    int empty=h<=l;
    int lo=empty || x<l ? x:l, hi=empty || end>h ? end:h;
    if(!empty && lo>=r->start && hi<=r->start+r->capacity) return;
    int size=(hi-lo+63)&~63;
    if (size>WIDTH) size=WIDTH;
    if (size>r->capacity) {
        if(r->capacity && size<2*r->capacity) size=2*r->capacity;
        if(size>WIDTH)size=WIDTH;
        unsigned *data=calloc(size,sizeof(*data));
        if(!data)fail("scratch row");
        if(!empty)memcpy(data+(l-lo),r->data+(l-r->start),4*(h-l));
        free(r->data);
        r->data=data;
        r->capacity=size;
    } else if(!empty) {
        memmove(r->data+(l-lo),r->data+(l-r->start),4*(h-l));
        memset(r->data,0,4*(l-lo));
        memset(r->data+(h-lo),0,4*(r->capacity-(h-lo)));
    }
    r->start=lo;
}
static int depth, layout;
extern void display_reset_coverage(void);
extern void display_free_maps(void);
extern void display_ring_center(int);
static uint32_t *backdrop,*other_backdrop;
static float other_glow;
static int switch_base,in_full_scene;
static float cached_glow = -1;
static int drive_base, fade_base;
static int back_ready, hatch_mode;
/* The first three SVG children of the pinned M Track export are an
 * opaque base, a radial glow and a shaft. Only glow and shaft opacity
 * change. Cache through the static hatch inside fac when both the
 * shaft and fac group are opaque. Never include the bars that follow. */
static struct {
    char name[160];
    plutovg_font_face_t *face;
} fonts[8];
static int nf;
/* Britain guilloche ends within radius 124. The 256 x 256 central
   crop is wholly inside the opaque disc. Keep its antialiased outer
   edge live against the changing metal. */
static uint32_t *dial_cache[2];
static float dial_heat[2];
static int dial_valid[2];
static void transfer_dial(int side, int save) {
    uint32_t *src = (uint32_t *)screen->data + 112 * WIDTH + 112 + 800 * side;
    uint32_t *buf = dial_cache[side];
    for (int y = 0; y < 256; y++, src += WIDTH, buf += 256) {
        if (save)
            memcpy(buf, src, 1024);
        else
            memcpy(src, buf, 1024);
    }
}
typedef struct {
    const char *fill, *anchor;
    float opacity, fill_op, size;
} Style;
#define EQ(a, b) (strcmp((a), (b)) == 0)
static plutovg_color_t color(const char *s) {
    plutovg_color_t c = {0, 0, 0, 1};
    if (!strncmp(s, "color-mix", 9))
        s = "#949791";
    if (!plutovg_color_parse(&c, s, -1))
        fail("color %s", s);
    return c;
}
static plutovg_font_face_t *font(const char *name) {
    for (int i = 0; i < nf; i++)
        if (EQ(fonts[i].name, name))
            return fonts[i].face;
    if (nf >= 8 || strlen(name) >= sizeof fonts[0].name || strncmp(name, "fonts/", 6) ||
        !(fonts[nf].face = plutovg_font_face_load_from_file(name, 0)))
        fail("font %s", name);
    strcpy(fonts[nf].name, name);
    return fonts[nf++].face;
}
#include "ridge.inc"
static void geometry(Node *i, Style st) {
    const char *tag = i->tag;
    float x = i->x, y = i->y;
    plutovg_canvas_new_path(cv);
    plutovg_path_t *p = plutovg_canvas_get_path(cv);
    int index = i - nodes;
    display_set_geometry(index);

    if (EQ(tag, "path")) {
        int line = (int)i->ridge - 1;
        if (line >= 0 && line < 22) {
            plutovg_path_move_to(p, ridges[line][0][0], ridges[line][0][1]);
            for (int k = 1; k < 85; k++)
                plutovg_path_line_to(p, ridges[line][k][0], ridges[line][k][1]);
            return;
        }
        const char *s = i->d;
        if (paths[index] && s == scene->nodes[index].d) {
            plutovg_path_add_path(p, paths[index], NULL);
            return;
        }
        if (layout==3 && i==Q(dash) && s==scene->nodes[index].d) {
plutovg_path_move_to(p,0x1.088cccp+9f,0x1.396666p+8f);
plutovg_path_cubic_to(p,0x1.06b252p+9f,0x1.33ca1ep+8f,0x1.050efcp+9f,0x1.2de7eep+8f,0x1.03a666p+9f,0x1.27ccccp+8f);
plutovg_path_move_to(p,0x1.02b334p+9f,0x1.238p+8f);
plutovg_path_cubic_to(p,0x1.0164bap+9f,0x1.1d4de4p+8f,0x1.0052ep+9f,0x1.16eb56p+8f,0x1.ff0002p+8f,0x1.106666p+8f);
plutovg_path_move_to(p,0x1.fb8p+8f,0x1.f76666p+7f);
plutovg_path_cubic_to(p,0x1.faebdcp+8f,0x1.e9f684p+7f,0x1.fadacp+8f,0x1.dc7512p+7f,0x1.fb4ccep+8f,0x1.cefffcp+7f);
plutovg_path_move_to(p,0x1.fb999ap+8f,0x1.c5ccccp+7f);
plutovg_path_cubic_to(p,0x1.fc42acp+8f,0x1.b86002p+7f,0x1.fd6e34p+8f,0x1.ab11ecp+7f,0x1.ff199ep+8f,0x1.9e0002p+7f);
plutovg_path_move_to(p,0x1.02f334p+9f,0x1.766666p+7f);
plutovg_path_cubic_to(p,0x1.04499p+9f,0x1.6a01cap+7f,0x1.05dbc8p+9f,0x1.5e0a02p+7f,0x1.07a666p+9f,0x1.52999ep+7f);
plutovg_path_move_to(p,0x1.08f334p+9f,0x1.4bp+7f);
plutovg_path_cubic_to(p,0x1.0ad4a2p+9f,0x1.3fd988p+7f,0x1.0ceb8p+9f,0x1.35493ep+7f,0x1.0f3334p+9f,0x1.2b6666p+7f);
plutovg_path_move_to(p,0x1.16e666p+9f,0x1.0eccccp+7f);
plutovg_path_cubic_to(p,0x1.198dd8p+9f,0x1.067e28p+7f,0x1.1c5cb6p+9f,0x1.fe0254p+6f,0x1.1f4cccp+9f,0x1.f0ccd2p+6f);
plutovg_path_move_to(p,0x1.21599ap+9f,0x1.e8p+6f);
plutovg_path_cubic_to(p,0x1.245446p+9f,0x1.db9d22p+6f,0x1.276bep+9f,0x1.d10cdep+6f,0x1.2a999ap+9f,0x1.c8666cp+6f);
plutovg_path_move_to(p,0x1.34cp+9f,0x1.b3999ap+6f);
plutovg_path_cubic_to(p,0x1.381232p+9f,0x1.af0888p+6f,0x1.3b6e48p+9f,0x1.ac7e1ep+6f,0x1.3eccccp+9f,0x1.ac0004p+6f);
plutovg_path_move_to(p,0x1.412666p+9f,0x1.acp+6f);
plutovg_path_cubic_to(p,0x1.4484eep+9f,0x1.ac7e1ep+6f,0x1.47e1p+9f,0x1.af0888p+6f,0x1.4b3336p+9f,0x1.b399ap+6f);
plutovg_path_move_to(p,0x1.55599ap+9f,0x1.c8p+6f);
plutovg_path_cubic_to(p,0x1.588bb4p+9f,0x1.d0a1ap+6f,0x1.5ba79ap+9f,0x1.db31f6p+6f,0x1.5ea668p+9f,0x1.e7999ep+6f);
plutovg_path_move_to(p,0x1.60a666p+9f,0x1.f0ccccp+6f);
plutovg_path_cubic_to(p,0x1.63967cp+9f,0x1.fe0252p+6f,0x1.66655cp+9f,0x1.067e26p+7f,0x1.690cccp+9f,0x1.0ecccep+7f);
plutovg_path_move_to(p,0x1.70cp+9f,0x1.2b3334p+7f);
plutovg_path_cubic_to(p,0x1.730c1ep+9f,0x1.351438p+7f,0x1.752744p+9f,0x1.3fa48ep+7f,0x1.770cccp+9f,0x1.4accccp+7f);
plutovg_path_move_to(p,0x1.784cccp+9f,0x1.52999ap+7f);
plutovg_path_cubic_to(p,0x1.7a16d8p+9f,0x1.5df98ap+7f,0x1.7ba91p+9f,0x1.69e02p+7f,0x1.7dp+9f,0x1.763334p+7f);
plutovg_path_move_to(p,0x1.806666p+9f,0x1.9dccccp+7f);
plutovg_path_cubic_to(p,0x1.813c1cp+9f,0x1.aadeb6p+7f,0x1.81d1ep+9f,0x1.b82cdp+7f,0x1.822666p+9f,0x1.c5999cp+7f);
plutovg_path_move_to(p,0x1.82599ap+9f,0x1.ceccccp+7f);
plutovg_path_cubic_to(p,0x1.8292a2p+9f,0x1.dc41e2p+7f,0x1.828a14p+9f,0x1.e9c352p+7f,0x1.824002p+9f,0x1.f73336p+7f);
plutovg_path_move_to(p,0x1.808p+9f,0x1.104cccp+8f);
plutovg_path_cubic_to(p,0x1.7fad22p+9f,0x1.16d1bcp+8f,0x1.7e9b48p+9f,0x1.1d344ap+8f,0x1.7d4ccep+9f,0x1.236666p+8f);
plutovg_path_move_to(p,0x1.7c6666p+9f,0x1.27b334p+8f);
plutovg_path_cubic_to(p,0x1.7afdd2p+9f,0x1.2dce54p+8f,0x1.795a7cp+9f,0x1.33b082p+8f,0x1.778p+9f,0x1.394cccp+8f);
        } else if (s && *s && !plutovg_path_parse(p, s, -1))
            fail("path %.40s", s);
        if (s == scene->nodes[index].d && !paths[index])
            paths[index] = plutovg_path_clone(p);
    } else if (EQ(tag, "circle")) {
        plutovg_path_add_circle(p, i->cx, i->cy, i->r);
    } else if (EQ(tag, "rect")) {
        float r = i->rx, w = i->width, h = i->height;
        if (w > 0 && h > 0)
            plutovg_path_add_round_rect(p, x, y, w, h, r, r);
    } else if (EQ(tag, "text")) {
        const char *f = i->face, *text = i->textContent;
        if (i->font_weight == 700)
            f = i->bold ? i->bold : f;
        TextRun *run = text_cache + index;
        if (paths[index] && run->x == x && run->y == y && run->face == f && run->anchor == st.anchor &&
            run->size == st.size && EQ(run->content, text)) {
            plutovg_path_add_path(p, paths[index], NULL);
            return;
        }
        plutovg_font_face_t *face = font(f);
        const unsigned short *ids = NULL;
        for (unsigned j = 0; j < sizeof figures / sizeof figures[0]; j++)
            if (EQ(f, figures[j].file))
                ids = figures[j].ids;
        plutovg_text_iterator_t it;
        plutovg_text_iterator_init(&it, text, -1, PLUTOVG_TEXT_ENCODING_UTF8);
        float advance = 0;
        while (plutovg_text_iterator_has_next(&it)) {
            unsigned ch = plutovg_text_iterator_next(&it);
            if (ids && ch >= '0' && ch <= '9')
                ch = 0x110000 + ids[ch - '0'];
            advance += plutovg_font_face_get_glyph_path(face, st.size, x + advance, y, ch, p);
        }
        if (!EQ(st.anchor, "start")) {
            plutovg_matrix_t shift;
            plutovg_matrix_init_translate(&shift, -advance * (EQ(st.anchor, "middle") ? .5f : 1), 0);
            plutovg_path_transform(p, &shift);
        }
        if (strlen(text) < sizeof run->content) {
            run->x = x;
            run->y = y;
            run->size = st.size;
            run->face = f;
            run->anchor = st.anchor;
            strcpy(run->content, text);
            if (!paths[index])
                paths[index] = plutovg_path_create();
            if (!paths[index]) fail("text path allocation");
            plutovg_path_reset(paths[index]);
            plutovg_path_add_path(paths[index], p, NULL);
        }
    } else
        fail("shape %s", tag);
}
static void paint(const char *s) {
    if (strncmp(s, "url(", 4)) {
        plutovg_color_t c = color(s);
        plutovg_canvas_set_color(cv, &c);
        return;
    }
    Node *a = definition(s);
    const char *tag = a->tag;
    plutovg_matrix_t mat;
    if (EQ(tag, "pattern")) {
        if (!hatch) {
            hatch = plutovg_surface_create(7, 7);
            if (!hatch) fail("hatch allocation");
            plutovg_canvas_t *tile = plutovg_canvas_create(hatch);
            if (!tile) fail("hatch canvas");
            plutovg_canvas_set_rgba(tile, 134 / 255.f, 168 / 255.f, 1, .16f);
            plutovg_canvas_fill_rect(tile, 0, 0, 1, 7);
            plutovg_canvas_destroy(tile);
        }
        plutovg_matrix_parse(&mat, a->patternTransform, -1);
        plutovg_canvas_set_texture(cv, hatch, PLUTOVG_TEXTURE_TYPE_TILED, 1, &mat);
        return;
    }
    plutovg_gradient_stop_t stops[16];
    int count = a->count;
    if (count > 16)
        fail("too many stops");
    for (int j = 0; j < count; j++) {
        Node *stop = nodes + a->first + j;
        stops[j].offset = stop->offset;
        stops[j].color = color(stop->stop_color);
        stops[j].color.a = stop->stop_opacity;
    }
    plutovg_matrix_init_identity(&mat);
    if (!a->user) {
        plutovg_rect_t b;
        plutovg_path_extents(plutovg_canvas_get_path(cv), &b, true);
        if (b.w <= 0 || b.h <= 0) {
            plutovg_canvas_set_rgba(cv, 0, 0, 0, 0);
            return;
        }
        plutovg_matrix_init(&mat, b.w, 0, 0, b.h, b.x, b.y);
    }
    if (EQ(tag, "radialGradient")) {
        float x = a->cx, y = a->cy;
        plutovg_canvas_set_radial_gradient(cv, x, y, a->r, x, y, 0, PLUTOVG_SPREAD_METHOD_PAD, stops, count,
                                           &mat);
    } else
        plutovg_canvas_set_linear_gradient(cv, a->x1, a->y1, a->x2, a->y2, PLUTOVG_SPREAD_METHOD_PAD, stops,
                                           count, &mat);
}
/* Britain's two CSS conic gradients share one texture. */
static int prepare_metal(void) {
    static const int stop[] = {0, 8, 17, 28, 38, 49, 58, 70, 81, 91, 100};
    static const unsigned rgb[] = {0xd9dcd8, 0x5d625f, 0xb9beba, 0x4a4f4c, 0xe4e6e2, 0x6a6f6c,
                                   0xc4c8c4, 0x4d524f, 0xdcdfdb, 0x595e5b, 0xd9dcd8};
    if (!metal) {
        metal = plutovg_surface_create(448, 448);
        if (!metal) return 0;
        uint32_t *dst = (uint32_t *)plutovg_surface_get_data(metal);
        for (int v = 0; v < 448; v++)
            for (int u = 0; u < 448; u++) {
                double t = (atan2(u - 223.5, 223.5 - v) * 180 / 3.141592653589793 - 20) / 3.6;
                if (t < 0)
                    t += 100;
                int n = 0;
                while (stop[n + 1] < t)
                    n++;
                double k = (t - stop[n]) / (stop[n + 1] - stop[n]);
                unsigned p = 0xff000000u;
                for (int b = 0; b < 24; b += 8)
                    p |= (unsigned)(((rgb[n] >> b) & 255) * (1 - k) + ((rgb[n + 1] >> b) & 255) * k + .5)
                         << b;
                *dst++ = p;
            }
    }
    return 1;
}
static void ring(float x, float rotation, float alpha) {
    plutovg_matrix_t m;
    plutovg_matrix_init_translate(&m, x, 240);
    plutovg_matrix_rotate(&m, rotation * .01745329252f);
    plutovg_matrix_translate(&m, -224, -224);
    plutovg_canvas_set_texture(cv, metal, PLUTOVG_TEXTURE_TYPE_PLAIN, alpha, &m);
    plutovg_canvas_new_path(cv);
    plutovg_path_add_circle(plutovg_canvas_get_path(cv), x, 240, 222);
    plutovg_canvas_fill(cv);
}

void display_panel(int id);
void display_glow_background(unsigned);
void display_track_fade(int);
/* Single-thread solid ridges already have final coordinates. Keep the
   general path for clip masks, transformed geometry and group targets. */
extern int display_draw_ridge(plutovg_canvas_t *, const float (*)[2], plutovg_color_t,
                              float, plutovg_color_t, float, float);
#include "plan.inc"
static int turbo(void);
#include "retained.inc"
static void draw_body(Node *i, Style st) {
    const char *tag = i->tag, *transform = i->transform;
    st.opacity *= i->opacity;
    if (st.opacity <= 0)
        return;
    if(layout==6 && drive_base && retaining){
        int id=i-nodes;
        if((id>=108&&id<=121)||id==127||id==128)return;
    }
    if (i->center) {
        display_set_geometry(i - nodes);
        if(layout==4 && (i==Q(ringL)?Q(Odial):Q(Rdial))->opacity==1)
            display_ring_center((int)i->center);
        ring(i->center, i->rotation, st.opacity);
        display_ring_center(0);
        return;
    }
    if (i->fill)
        st.fill = i->fill;
    if (i->fill_opacity >= 0)
        st.fill_op = i->fill_opacity;
    if (i->font_size)
        st.size = i->font_size;
    if (i->text_anchor)
        st.anchor = i->text_anchor;
    plutovg_state_t *before_save = cv->state;
    plutovg_canvas_save(cv);
    if (cv->state == before_save) fail("canvas state");
    if (transform && *transform) {
        plutovg_matrix_t m;
        if (!plutovg_matrix_parse(&m, transform, -1))
            fail("transform %s", transform);
        plutovg_canvas_transform(cv, &m);
    }
    if (i->clip) {
        geometry(nodes + nodes[i->clip].first, st);
        plutovg_canvas_clip(cv);
    }
    if (i->dots) {
        if(writing && !depth && *st.fill=='#'){
            unsigned v=display_color(color(st.fill),st.opacity*st.fill_op);
            for(int j=0;v && j<i->dot_count;j++){
                Dot d=dot_grid[i->dots-1][j];
                int w=d.x+d.w>WIDTH?WIDTH-d.x:d.w;
                if(w<=0)continue;
                for(int y=d.y;y<d.y+d.w;y++)if((unsigned)y<HEIGHT){
                    Run *r=append_run(d.x,y,w);r->value=v;r->image=0;
                }
            }
            plutovg_canvas_restore(cv);return;
        }
        plutovg_span_buffer_t spans = {0};
        spans.spans.data = dot_spans;
        for (int j = 0; j < i->dot_count; j++) {
            Dot dot = dot_grid[i->dots - 1][j];
            for (int y = dot.y; y < dot.y + dot.w; y++)
                if (y >= 0 && y < HEIGHT && dot.x < WIDTH)
                    dot_spans[spans.spans.size++] =
                        (plutovg_span_t){dot.x, dot.x + dot.w > WIDTH ? WIDTH - dot.x : dot.w, y, 255};
        }
        paint(st.fill);
        plutovg_canvas_set_opacity(cv, st.opacity * st.fill_op);
        if (spans.spans.size)
            plutovg_blend(cv, &spans);
    } else if (i->group) {
        /* SVG group opacity is applied after overlapping children are painted. */
        plutovg_canvas_t *parent = cv;
        float alpha = st.opacity;
        Glass *glass=alpha<1?glass_for(i):NULL;
        plutovg_matrix_t saved_matrix=cv->state->matrix;
        if(glass && glass->samples){
            record_glass(glass,alpha);
            plutovg_canvas_restore(cv);
            return;
        }
        if (alpha < 1 && depth < 4) {
            if (!layers[depth]) {
                layers[depth] = plutovg_surface_create_for_data(NULL, WIDTH, HEIGHT, WIDTH*4);
                if(layers[depth])layers[depth]->rows=working_rows[depth];
            }
            if (!layers[depth])
                fail("group allocation");
            plutovg_matrix_t m;
            plutovg_canvas_get_matrix(cv, &m);
            plutovg_canvas_t *group = plutovg_canvas_create(layers[depth]);
            if (!group) fail("group canvas");
            parents[depth] = parent;
            cv = group;
            cv->dirty_left = left[depth];
            cv->dirty_right = right[depth++];
            for (int y = 0; y < HEIGHT; y++) {
                cv->dirty_left[y] = WIDTH;
                cv->dirty_right[y] = 0;
            }
            plutovg_canvas_transform(cv, &m);
            st.opacity = 1;
        }
        int n = i->count, first = 0, store_bg = 0;
        Node *kids = nodes + i->first;
        if (layout == 6 && i == Q(fac)) {
            first = hatch_mode == 1;
            store_bg = hatch_mode == 2;
        }
        if (layout == 6 && EQ(tag, "svg") && n == 48 && !depth && st.opacity == 1) {
            hatch_mode = 0;
            if(fade_base){
                first=3;
                hatch_mode=kids[3].opacity==1;
            }else if (kids[2].opacity == 1 && kids[3].opacity == 1) {
                float glow = kids[1].opacity;
                if (!backdrop)
                    backdrop = malloc(WIDTH * HEIGHT * 4);
                if (backdrop && back_ready && glow == cached_glow) {
                    if(!retaining) memcpy(screen->data, backdrop, WIDTH * HEIGHT * 4);
                    first = 3;
                    hatch_mode = 1;
                } else if (backdrop) {
                    if(back_ready && !other_backdrop && in_full_scene){
                        unsigned *new_base=malloc(WIDTH*HEIGHT*4);
                        if(new_base){
                            other_backdrop=backdrop;other_glow=cached_glow;
                            backdrop=new_base;
                        }
                    }
                    cached_glow = glow;
                    hatch_mode = 2;
                    back_ready = 0;
                }
            }
        }
        for (int j = first; j < n; j++) {
            /* M Track starts with the same opaque #030409 as the clear. */
            int glow=layout==6 && !retaining && !depth && n==48 && kids==nodes+59;
            if(glow && j==0)continue;
            if(glow && j==1)display_glow_background(0xff030409u);
            int dial = !retaining && layout == 4 && (i == Q(Odial) || i == Q(Rdial)) && j == 2 && alpha == 1 && !depth &&
                       kids[2].dash[0] == 1000;
            if (dial) {
                int side = i == Q(Rdial);
                if (dial_valid[side] && dial_heat[side] == kids[1].opacity) {
                    transfer_dial(side, 0);
                    continue;
                }
                draw(kids + j, st);
                if (!dial_cache[side])
                    dial_cache[side] = malloc(256 * 256 * 4);
                if (dial_cache[side]) {
                    transfer_dial(side, 1);
                    dial_heat[side] = kids[1].opacity;
                    dial_valid[side] = 1;
                }
            } else
                draw(kids + j, st);
            if(glow && j==1)display_glow_background(0);
            if (store_bg && j == 0) {
                memcpy(backdrop, screen->data, WIDTH * HEIGHT * 4);
                back_ready = 1;
            }
        }

        if (cv != parent) {
            plutovg_canvas_destroy(cv);
            cv = parent;
            plutovg_canvas_reset_matrix(cv);
            plutovg_canvas_set_texture(cv, layers[--depth], PLUTOVG_TEXTURE_TYPE_PLAIN, alpha, NULL);
            /* Preserve the exact blend and group order. Transparent
               pixels outside the painted runs cannot affect source-over. */
            plutovg_span_buffer_t rows = {0};
            rows.spans.data = group_rows;
            for (int y = 0; y < HEIGHT; y++) {
                int x = left[depth][y], w = right[depth][y] - x;
                if (w > 0)
                    group_rows[rows.spans.size++] = (plutovg_span_t){x, w, y, 255};
            }
            if(glass)cache_glass(glass,saved_matrix,rows.spans.size,working_rows[depth]);
            if (cv->state->clipping)
                plutovg_canvas_paint(cv);
            else
                plutovg_blend(cv, &rows);
            for (int j = 0; j < rows.spans.size; j++) {
                const plutovg_span_t *r = group_rows + j;
                display_row_t *row=working_rows[depth]+r->y;
                memset(row->data+(r->x-row->start), 0, r->len*4);
            }
        }
    } else {
        if (i->ridge && !depth && i->round_join && i->dash[1] == 0 &&
            display_draw_ridge(cv,ridges[i->ridge-1],color(st.fill),st.opacity*st.fill_op,
                               color(i->stroke),st.opacity*i->stroke_opacity,i->stroke_width)) {
            plutovg_canvas_restore(cv);
            return;
        }
        if(layout==6 && drive_base && i->textContent && track_value(i,st)){
            plutovg_canvas_restore(cv);return;
        }
        if(i->textContent && numerals(i,st)){
            plutovg_canvas_restore(cv);
            return;
        }
        Pose *pose=needle_slot(i,st);
        if(pose && recall_pose(pose,writing)){
            plutovg_canvas_restore(cv);return;
        }
        if(layout==3 && stuttgart_digits(i,st)){
            plutovg_canvas_restore(cv);return;
        }
        geometry(i, st);
        if (!EQ(st.fill, "none")) {
            paint(st.fill);
            plutovg_canvas_set_opacity(cv, st.opacity * st.fill_op);
            int panel = 0;
            if (layout == 6 && st.opacity * st.fill_op == 1 && i->d && i->d == scene->nodes[i-nodes].d) {
                static const char *names[] = {"url(#pl)", "url(#Lfar)", "url(#Lin)", "url(#Rfar)", "url(#Rin)"};
                for (int j = 0; j < 5; j++)
                    if (EQ(st.fill, names[j])) panel = j + 1;
            }
            if(layout==6 && writing && !depth && st.opacity*st.fill_op==1){
                if(i==Q(Lfill)&&EQ(st.fill,"url(#Lfl)"))panel=6;
                if(i==Q(Rfill)&&EQ(st.fill,"url(#Rfl)"))panel=7;
            }
            if (panel) display_panel(panel);
            plutovg_canvas_fill_preserve(cv);
            if (panel) display_panel(0);
        }
        const char *stroke = i->stroke;
        if (stroke && *stroke && !EQ(stroke, "none")) {
            paint(stroke);
            plutovg_canvas_set_opacity(cv, st.opacity * i->stroke_opacity);
            plutovg_canvas_set_line_width(cv, i->stroke_width);
            if (i->round_join)
                plutovg_canvas_set_line_join(cv, PLUTOVG_LINE_JOIN_ROUND);
            float d[2] = {i->dash[0], i->dash[1]};
            if (d[1] > 0) {
                float len = i->pathLength;
                if (len > 0) {
                    float scale = plutovg_path_length(plutovg_canvas_get_path(cv)) / len;
                    d[0] *= scale;
                    d[1] *= scale;
                }
                if (d[0] <= 0)
                    plutovg_canvas_set_opacity(cv, 0);
                else
                    plutovg_canvas_set_dash(cv, 0, d, 2);
            }
            plutovg_canvas_stroke(cv);
        }
        if(pose)store_pose(pose,writing);
        plutovg_canvas_new_path(cv);
    }
    plutovg_canvas_restore(cv);
}

#include "format.inc"
#undef sprintf
#define sprintf draw_format
#include "motion.inc"
#undef sprintf
int begin_display(int design, const char *mode) {
    if (design < 0 || design >= 8 || !titles[design])
        return 0;
    layout = design;
    display_plan_for(design);
    /* Turbo readouts move at opposite ends of the display. Trim the
       outer edges before the host combines the damage into one box. */
    if(turbo() && layout==3)display_plan.refine=3;
    if(turbo() && layout==6)display_plan=(DrawPlan){32,3,3,5,0,0};
    scene = &scenes[layout];
    background = scene->bg;
    memcpy(nodes, scene->nodes, scene->n * sizeof(Node));
    view_legends();
    screen = plutovg_surface_create(WIDTH, HEIGHT);
    if (!screen)
        return 0;
    cv = plutovg_canvas_create(screen);
    if (!cv) {
        plutovg_surface_destroy(screen);
        screen = NULL;
        return 0;
    }
    if (layout == 4 && !prepare_metal()){end_display();return 0;}
    if(layout==6){open_rails();if(atlas)open_plate();}
    reset_motion(mode);
    return 1;
}
/* The two fully lit scene bases include the opaque shaft and first
   hatch pass. The variable light, text and meters stay untouched. */
#include "base.inc"
static void decode_background(unsigned *out,int red){
    const unsigned short *src=red?red_runs:normal_runs;
    const unsigned *colors=red?red_colors:normal_colors;
    unsigned *end=out+WIDTH*HEIGHT;
    while(out<end){
        unsigned code=*src++,count=(code&1)+1;
        if(count==2) count+=*src++;
        fill_pixels(out,count,colors[code>>1]);
        out+=count;
    }
}

static void select_background(void){
    float glow=Q(glow)->opacity;
    if((glow!=1.f && glow!=.45f)||Q(shaft)->opacity!=1.f||Q(fac)->opacity!=1.f)return;
    if(back_ready && (glow==cached_glow || (other_backdrop&&glow==other_glow)))return;
    unsigned *next=other_backdrop;
    if(!next)next=malloc(WIDTH*HEIGHT*4);
    if(!next)return;
    decode_background(next,glow==.45f);
    prepare_plate(next,glow==.45f);
    other_backdrop=backdrop;other_glow=cached_glow;
    backdrop=next;cached_glow=glow;back_ready=1;switch_base=1;
}

int frame_snapshot(const Snapshot *raw, double dt, double in, double out, int reset, int paint_frame) {
    if (!raw || dt < 0 || dt > 10 || !isfinite(dt) || !isfinite(in) || !isfinite(out))
        return 0;
    if (setjmp(on_error)) {
        while(depth>0){
            plutovg_canvas_destroy(cv);
            cv=parents[--depth];
        }
        display_track_fade(0);fade_base=0;
        display_glow_background(0);
        retained_reset();
        return 0;
    }
    tick(raw, dt, in, out, reset);
    if (!paint_frame)
        return 1;
    plutovg_color_t bg = color(background);
    Style initial={"#000", "start", 1, 1, 16};
    switch_base=0;
    in_full_scene=(in==1 && out==0);
    if(layout==6){
        if(drive_base!=in_full_scene){
            back_ready=valid_frame=0;other_glow=-1;cached_glow=-1;
            drive_base=in_full_scene;
        }
        if(in_full_scene){
            select_background();
            if(!back_ready||(cached_glow!=Q(glow)->opacity &&
                !(other_backdrop && other_glow==Q(glow)->opacity))){
                drive_base=back_ready=0;cached_glow=other_glow=-1;
            }
        }
    }
    if(layout==6&&in_full_scene&&other_backdrop&&back_ready&&
       Q(glow)->opacity!=cached_glow&&Q(glow)->opacity==other_glow){
        unsigned *tmp=backdrop;backdrop=other_backdrop;other_backdrop=tmp;
        other_glow=cached_glow;cached_glow=Q(glow)->opacity;switch_base=1;
    }
    if(layout==6 && !turbo()){
        display_plan.refine=(!drive_base || m.red || m.r>=m.limit*.5) ? 4 : 0;
    }
    if(layout==6 && drive_base){
        rail_enabled[0]=atlas&&top_key[0]>=0&&EQ(Q(Lfill)->fill,"url(#Lfl)");
        rail_enabled[1]=atlas&&top_key[1]>=0&&(Q(Rfill)->opacity==1||Q(Rfill)->opacity==.72f);
    }
    if(layout==6 && !in_full_scene){
        /* The backdrop changes during the fade. Draw it into the render
           buffer, then replay the live foreground with retained coverage.
           Keep the hatch inside its group while the group is translucent. */
        fade_base=1;display_track_fade(Q(plate)->opacity==1?2:1);
        back_ready=0;
        switch_base=1;
        film_lit=Q(glow)->opacity==1 && Q(fac)->opacity==1 &&
            Q(LG)->opacity==1 && Q(RG)->opacity==1 &&
            Q(Lint)->opacity==1 && Q(Rint)->opacity==1;
        wing_ready=film_lit && Q(shaft)->opacity==1 && Q(plate)->opacity==1 && !ribbon_phase;
        if(wing_ready)wing_light((unsigned*)screen->data);
        else if(film_lit)film_light((unsigned*)screen->data);
        else if(Q(glow)->opacity>0){
            display_glow_background(0xff030409u);
            draw(Q(glow),initial);
            display_glow_background(0);
        }else fill_pixels((unsigned*)screen->data,WIDTH*HEIGHT,0xff030409u);
        if(!wing_ready)draw(Q(shaft),initial);
        film_begin();
        if(!wing_ready && Q(fac)->opacity==1)draw(nodes+107,initial);
        paint_retained(bg,initial);
        fade_base=0;display_track_fade(0);
        return 1;
    }
    if((in_full_scene || layout==0 || layout==1 || layout==2 || layout==3 || layout==5 || layout==6) && (layout!=6 || (back_ready && cached_glow==Q(glow)->opacity &&
        Q(shaft)->opacity==1 && Q(fac)->opacity==1))){
        paint_retained(bg,initial);
    }else{
        valid_frame=0;
        plutovg_surface_clear(screen, &bg);
        draw(nodes, initial);
    }
    return 1;
}
const uint32_t *pixels(void) { return (const uint32_t *)plutovg_surface_get_data(screen); }
#ifndef PLUTOVG_DISABLE_IMAGE_WRITE
int save_frame(const char *path) { return plutovg_surface_write_to_png(screen, path); }
#endif
void end_display(void) {
    retained_reset();
    for (int j = 0; j < 2; j++) {
        free(dial_cache[j]);
        dial_cache[j] = NULL;
        dial_valid[j] = 0;
    }
    display_free_maps();
    display_reset_coverage();
    free(plate_cache);plate_cache=NULL;
    free(atlas);atlas=NULL;display_track_fade(0);fade_base=drive_base=0;
    free(other_backdrop);other_backdrop=NULL;
    free(backdrop);
    backdrop = NULL;
    back_ready = 0;
    for (int i = 0; i < MAX_NODES; i++) {
        plutovg_path_destroy(paths[i]);
        paths[i] = NULL;
    }
    plutovg_canvas_destroy(cv);
    plutovg_surface_destroy(screen);
    plutovg_surface_destroy(metal);
    plutovg_surface_destroy(hatch);
    for (int i = 0; i < nf; i++)
        plutovg_font_face_destroy(fonts[i].face);
    for (int i = 0; i < 4; i++) {
        plutovg_surface_destroy(layers[i]);
        layers[i] = NULL;
        for(int y=0;y<HEIGHT;y++) free(working_rows[i][y].data);
        memset(working_rows[i],0,sizeof working_rows[i]);
    }
    depth = 0;
    nf = 0;
    screen = metal = hatch = NULL;
    cv = NULL;
}
