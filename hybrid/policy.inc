/* Worker-owned route state. Never switch during a client sequence. */
#include "api.h"
enum Mode { AUTO, STANDARD, NATIVE };
static struct {
    enum Mode mode;
    unsigned port, active, identity, verified, avoid, misses, trials, losses;
    cicfw_u32 first_miss, last_try;
    int change;
} route;

static int route_mode(const char *s)
{
    if (!strcmp(s,"auto")) route.mode = AUTO;
    else if (!strcmp(s,"standard")) route.mode = STANDARD;
    else if (!strcmp(s,"native")) route.mode = NATIVE;
    else return -1;
    return 0;
}

/* Fixed text only. A mode applies for the lifetime of the process. */
static int route_config(const char *path)
{
    char line[16];
    FILE *in = fopen(path, "rb");
    unsigned n;
    if (!in) return 0;
    n = (unsigned)fread(line, 1, sizeof line, in);
    unsigned i;
    for (i = 0; i < n; i++) if (!line[i]) { fclose(in); return -1; }
    if (ferror(in) || n >= sizeof line) { fclose(in); return -1; }
    if (fclose(in)) return -1;
    if (n && line[n-1] == '\n') --n;
    if (n && line[n-1] == '\r') --n;
    line[n] = 0;
    return route_mode(line);
}

static void flush_replies(void)
{
    pthread_mutex_lock(&mx);
    memset(cache, 0, sizeof cache);
    pthread_mutex_unlock(&mx);
    memset(owner, 0, sizeof owner);
    memset(late, 0, sizeof late);
}

static void route_reset(void)
{
    memset(&routes, 0, sizeof routes);
    memset(via, 0, sizeof via);
    memset(protocol, 0, sizeof protocol);
    memset(reads, 0, sizeof reads);
    renewed = heard = engine_silent = 0;
    lost_read = -1;
    prefer = SERVICE_TESTER;
    route.verified = route.identity = route.misses = route.losses = 0;
    route.change = 0;
    flush_replies();
}

static void route_missed(const CicFwMoip *m, unsigned target, int ident)
{
    cicfw_u32 now;
    if (m == &second || !is_engine(target) || route.mode == STANDARD) return;
    /* Do not let a silent secondary bank displace a working primary. */
    if (route.identity && target != route.identity) return;
    (void)ident;
    now = cicfw_clock_ms();
    if (!route.misses++) route.first_miss = now;
    if (route.active) {
        if (route.misses >= 6 && now - route.first_miss >= 5000u) route.change = 1;
    } else if (route.misses >= 6 && now - route.first_miss >= 30000u &&
               (!route.trials || now - route.last_try >= 60000u)) route.change = 1;
}

/* A response to identification alone does not verify a measurement route.
 * Only a successful read with a payload counts. The app validates its units. */
static void route_success(const CicFwMoip *m, unsigned target, const unsigned char *q,
                          int ident, const CicFwDiagFrame *f)
{
    if (m == &second || !is_engine(target)) return;
    if (ident) {
        if (!route.identity) route.identity = target;
        return;
    }
    if (!((q[0] == 0x22 && f->size > 3) || (q[0] == 0x21 && f->size > 2) ||
          (q[0] == 0x2c && q[1] == 0x10 && f->size > 2))) return;
    if (route.identity && route.identity != target) return;
    route.losses = route.misses = 0;
    route.change = 0;
    if (route.identity != target || route.verified) return;
    route.verified = 1;
    note_log("validated route=%s tester=%02X ecu=%02X",
             route.active ? "native" : "standard", m->tester, target);
}

static int route_standard(CicFwMoip *m, char *note, unsigned size)
{
    int r = cicfw_moip_open_routes(m, moip_port, prefer, &routes, 8000u, note, size);
    if (r && m->network == 0) return -2;
    if (r == -1) {
        note[0] = 0;
        r = cicfw_moip_open_routes(m, moip_port, prefer, &routes, 8000u, note, size);
    }
    return r && m->network == 0 ? -2 : r;
}

static void route_lost(CicFwMoip *m)
{
    if (m == &second) return;
    flush_replies();
    /* An engine may still identify on every native reopen while its first
     * measurement tears down the session. Give stock a fresh chance. */
    if (route.mode == AUTO && route.active) route.change = 1;
    else if (route.mode == AUTO && ++route.losses >= 2 && m->network != 0 &&
        (!route.trials || cicfw_clock_ms()-route.last_try >= 15000u)) route.change = 1;
}

static int route_open(CicFwMoip *m, char *note, unsigned size)
{
    int r = -1;
    int tried_standard = 0;
    int try_native = route.mode == NATIVE || (route.active && !route.change) ||
                     (!route.active && route.change);
    int from_native = route.active;
    unsigned last = m->tester;
    if (route.change || from_native) {
        route_reset();
        route.active = 0;
        if (from_native) route.avoid = last;
    } else flush_replies();
    if (!try_native) {
        cicfw_u32 start = cicfw_clock_ms();
        tried_standard = 1;
        r = route_standard(m,note,size);
        if (!r || r == -2 || route.mode == STANDARD || from_native ||
            (route.trials && cicfw_clock_ms()-route.last_try < 15000u)) return r;
        /* Give a cold localhost listener one more chance before switching. */
        if (!route.trials && cicfw_clock_ms()-start < 2500u) {
            cf_nap(800);
            cf_nap(800);
            cf_nap(900);
            r = route_standard(m,note,size);
            if (!r || r == -2) return r;
        }
    }
    route_reset();
    route.trials++;
    if (!hybrid_native_open(m, route.port, route.avoid, &route.identity)) {
        route.active = 1;
        routes.main = m->tester;
        routes.engine = 1;
        snprintf(note,size,"native %02X reply=%02X",m->tester,route.identity);
        route.last_try = cicfw_clock_ms();
        return 0;
    }
    route.last_try = cicfw_clock_ms();
    route_reset();
    if (route.mode == NATIVE) {
        snprintf(note,size,"native no engine identification");
        return -1;
    }
    if (tried_standard) return r;
    /* Preserve the stock body-only route if a native trial was inconclusive. */
    return route_standard(m,note,size);
}
