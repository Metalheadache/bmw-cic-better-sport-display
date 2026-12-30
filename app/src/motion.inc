/* The design clock advances by the supplied delta, even on catch-up steps. */
#pragma STDC FP_CONTRACT OFF
enum { NONE, COLD, WARM, READY, HOT, OIL_MISSING };
typedef struct {
    double start, from, target, alpha, span;
    int init;
} Fade;
typedef struct {
    double x, width, amp;
} Peak;
typedef struct {
    float h[85];
    int on;
} Row;
typedef struct {
    double t, dt, in, out, x, r, vel, shift, sh, read, led, limit, change[7], n[7], peak[2];
    int still, first, gear, old, dir, red, low, heat[2], state, missing;
    char text[7][20], prior[7][20], rpm[20], speed[20];
    char held[20], trail[20];
    double held_at;
    char words[6][20], previous[6][20];
    double at[6];
    double pk, pk_time, oil, ease[5], lm, hw, ow, pill, ghost[2];
    Fade fade[MAX_NODES];
    Row rows[24];
    Peak current, slice[16];
    int ns, nw;
    double phase, waves[10], hot, cold, sl_t, side;
    int seed;
} Motion;
static Motion m;
static char scratch[128][128];
static int used;
static char *tmp(void) {
    if (used >= 128)
        fail("frame scratch");
    return scratch[used++];
}
static double C(double x) { return x < 0 ? 0 : x > 1 ? 1 : x; }
static double P(double x, double a, double b) { return C((x - a) / (b - a)); }
static double E(double x) { return 1 - pow(1 - C(x), 3); }
static double smooth(double x) {
    double u = C(x);
    return u * u * (3 - 2 * u);
}
static double mix(double a, double b, double u) { return a + (b - a) * u; }
static double track(double a, double b, double rate) { return mix(a, b, 1 - exp(-m.dt * rate)); }
static int blink(double hz) { return m.still || fmod(m.t * hz, 1) < .5; }
static double ago(int j) { return m.change[j] < 0 ? 9 : m.t - m.change[j]; }
static int heat(double x, int max) {
    return isnan(x) ? NONE : x >= max ? HOT : x < 50 ? COLD : x < 75 ? WARM : READY;
}
static int engine_state(const Sample *a, int oil, int coolant) {
    /* The first valid sample can arrive between the 350 ms readout updates.
       Keep the normal temperature cadence once the readouts are populated. */
    if ((!coolant || !oil) && a[CLT].valid) coolant = heat(a[CLT].value, 112);
    if (!oil && a[OIL].valid) oil = heat(a[OIL].value, 125);
    if (oil == HOT || coolant == HOT) return HOT;
    if (!oil) return (coolant || a[RPM].valid) ? OIL_MISSING : NONE;
    if (oil == COLD || coolant == COLD) return COLD;
    if (oil == WARM || coolant == WARM) return WARM;
    return READY;
}
static double val(int i, double alt) { return isnan(m.n[i]) ? alt : m.n[i]; }
static const char *previous(int i) { return *m.prior[i] ? m.prior[i] : m.text[i]; }
static int rising(int i) {
    return !EQ(m.text[i], "--") && !EQ(previous(i), "--") && atof(m.text[i]) >= atof(previous(i));
}
static void op(Node *e, double u) { e->opacity = u < .004 ? 0 : u > .996 ? 1 : floor(u * 200 + .5) / 200; }
static void fade(Node *e, double v, double up, double down) {
    Fade *f = &m.fade[e - nodes];
    if (m.first || !f->init) {
        f->target = f->alpha = v;
        f->init = 1;
    }
    if (f->target != v) {
        f->span = v > f->target ? up : down;
        f->from = f->alpha;
        f->target = v;
        f->start = m.t;
    }
    if (f->alpha != v)
        f->alpha = mix(f->from, v, C((m.t - f->start) / f->span));
    e->opacity = f->alpha;
}
/* Match ECMAScript toFixed on bounded coordinates, including ties. */
static double fixed(double x, int p) {
    double scale = p == 0 ? 1 : p == 1 ? 10 : p == 2 ? 100 : 1000;
    double a = fabs(x), v = a * scale, k = floor(v), h = k + .5;
    if (v > h || (v == h && fma(a, scale, -h) >= 0))
        k++;
    return (x < 0 ? -k : k) / scale;
}
static double d1(double x) { return fixed(x, 1); }
static void dash(Node *e, double a, double b) {
    e->dash[0] = d1(a);
    e->dash[1] = d1(b);
}
static void move(Node *e, double x, double y) {
    char *v = tmp();
    sprintf(v, "translate(%.1f %.1f)", d1(x), d1(y));
    e->transform = v;
}
static void rotate(Node *e, double r, int x, int y) {
    char *v = tmp();
    sprintf(v, "rotate(%.2f %d %d)", fixed(r, 2), x, y);
    e->transform = v;
}
static void scale_at(Node *e, double k, int y) {
    char *v = tmp();
    sprintf(v, "translate(640 %d) scale(%.3f) translate(-640 -%d)", y, fixed(k, 3), y);
    e->transform = v;
}
static void arc(Node *e, int x, int y, double rad, double a, double b, int sweep) {
    double u = a * M_PI / 180, v = b * M_PI / 180;
    char *t = tmp();
    sprintf(t, "M%.1f %.1fA%g %g 0 %d %d %.1f %.1f", d1(x + rad * sin(u)), d1(y - rad * cos(u)), rad, rad,
            rad == 164.5 && b - a > 180, sweep, d1(x + rad * sin(v)), d1(y - rad * cos(v)));
    e->d = t;
}
static const char *gear(int n) {
    static const char *const label[] = {"N", "1", "2", "3", "4", "5", "6", "7", "8", "9", "10"};
    return n < 0 ? "-" : n == 'P' ? "P" : n == 'R' ? "R" : label[n];
}
#define NODES(...) ((Node *[]){__VA_ARGS__})
#define VALUES NODES(Q(v_oil), Q(v_clt), Q(v_volt), Q(v_fuel), Q(v_range))
#define OLD_VALUES NODES(Q(w_oil), Q(w_clt), Q(w_volt), Q(w_fuel), Q(w_range))
#define EACH(k) for (int i = 0; i < COUNT(k); i++)
static void reset_motion(const char *mode) {
    memset(&m, 0, sizeof m);
    m.gear = -1;
    m.shift = m.read = -9;
    m.dir = 1;
    m.still = !EQ(mode, "live");
    m.seed = EQ(mode, "cold") ? 1 : EQ(mode, "hot") ? 2 : EQ(mode, "nosignal") ? 3 : 0;
    for (int i = 0; i < 7; i++) {
        m.change[i] = -1;
        m.n[i] = NAN;
    }
    m.peak[0] = m.peak[1] = NAN;
}
#include "views.inc"
static char boost_centre[20];
static double instant_boost, instant_peak;
#include "sport.inc"
#include "instruments.inc"
#include "digital.inc"
#include "mtrack.inc"

static void tick(const Snapshot *raw, double dt, double in, double out, int reset) {
    static const double freq[] = {40, 60, 60, 30, 15, 55, 34, 38},
                        zeta[] = {.95, 1, 1, .85, .62, 1, .9, .9};
    static void (*const draw_face[])(void) = {sport,   race,  segment, stuttgart,
                                              NULL, amber, mtrack, NULL};
    const Sample *a = raw->item;
    used = 0;
    m.dt = dt;
    m.t += dt;
    m.in = in;
    m.out = out;
    m.first = reset || m.read < 0;
    m.missing = !a[RPM].valid;
    double rpm = m.missing ? 0 : a[RPM].value;
    if (m.first || m.missing) {
        m.x = rpm;
        m.vel = 0;
    } else {
        double w = freq[layout], z = zeta[layout];
        int steps = fmax(1, ceil(dt * 240));
        double h = dt / steps;
        for (int j = 0; j < steps; j++) {
            m.vel += (w * w * (rpm - m.x) - 2 * z * w * m.vel) * h;
            m.x += m.vel * h;
        }
    }
    if (m.missing && layout == 2)
        *m.held = 0;
    int g = a[GEAR].valid ? (int)a[GEAR].value : -1;
    if (g > 10 && g != 'P' && g != 'R')
        g = -1;
    if (g != m.gear && g >= 0 && m.gear >= 0 && !reset) {
        m.shift = m.t;
        m.dir = g > m.gear ? 1 : -1;
        m.old = m.gear;
    }
    m.gear = g;
    m.sh = m.t - m.shift;
    m.r = fmax(0, m.x);
    if (m.missing)
        strcpy(m.rpm, "--");
    else
        sprintf(m.rpm, "%d", (int)floor((m.still ? rpm : m.x) / 10 + .5) * 10);
    if (!a[SPEED].valid)
        strcpy(m.speed, "--");
    else
        sprintf(m.speed, "%d", (int)floor(display_value(SPEED,a[SPEED].value) + .5));
    if(turbo()){
        instant_boost=a[BOOST].valid ? a[BOOST].value : NAN;
        instant_peak=a[PEAK_BOOST].valid ? a[PEAK_BOOST].value : NAN;
        if(layout==1)reading(boost_centre,BOOST,instant_boost);
    }
    int drop = 0;
    for (int j = 0; j < 5; j++) {
        if (j < 2 && a[j].valid)
            m.peak[j] = fmax(m.peak[j], a[j].value);
        if (!a[slot_signal(j)].valid && !isnan(m.n[j]))
            drop = 1;
    }
    /* A peak can never trail the current Race readout. Its digits have
       no transition of their own, so apply the latest pair atomically. */
    if(turbo() && layout==1){
        m.n[FUEL]=instant_peak;
        reading(m.text[FUEL],PEAK_BOOST,m.n[FUEL]);
    }
    if (m.first || drop || m.t - m.read >= .35) {
        for (int j = 0; j < 7; j++) {
            Signal id=slot_signal(j);
            double v = a[id].valid ? a[id].value : j >= OM && a[j - OM].valid ? m.peak[j - OM] : NAN;
            m.n[j] = v;
            char t[20];
            reading(t,id,v);
            if (!m.first && !EQ(t, m.text[j])) {
                strcpy(m.prior[j], m.text[j]);
                m.change[j] = m.t;
            }
            strcpy(m.text[j], t);
        }
        m.read = m.t;
    }
    int oh = m.heat[0] = heat(m.n[0], 125), ch = m.heat[1] = heat(m.n[1], 112);
    m.state = engine_state(a, oh, ch);
    m.low = !turbo() && val(FUEL, 10) < 10;
    m.limit = oh == COLD ? 5600 : oh == WARM ? 7000 : 8000;
    double shift = m.limit == 8000 ? 8120 : m.limit;
    m.red = rpm >= shift && !(m.still && m.limit != 8000);
    m.led = C((m.x - (shift - 2100)) / 2050);
    draw_face[layout]();
}
