/* Included in the pinned moip.c after xfer(). One worker, one channel.
 * Native reports and MOIP frames share the stock parser for ECU messages. */
#include "channel.inc"
static struct {
    CicFwMoip *owner;
    unsigned gmtp, local, physical, destination, devices[5];
    Byte frame[4096];
} native;
#ifdef SPORT_MTP_COMPANION
/* Standalone worker has a process-level guard and an app lease. */
#include "../companion/mt_guard.inc"
#else
#include "guard.inc"
#endif
static const Byte testers[] = {0xf7,0xfa,0xf2,0xf4,0xf0};

static unsigned be16(const Byte *b) { return (unsigned)b[0] * 256u + b[1]; }
static void native_reg(CicFwMoip *m, const Byte *p, unsigned count, int add)
{
    unsigned i, k;
    for (i = 0; i < count; i++, p += 4) {
        if (p[2] != 6) continue;
        for (k = 0; k < sizeof testers; k++) if (p[3] == testers[k]) {
            unsigned id = p[3], mask = 1u << (id & 7u);
            if (add) {
                m->models[id >> 3] |= (Byte)mask;
                native.devices[k] = be16(p);
            } else if (native.devices[k] == be16(p)) {
                m->models[id >> 3] &= (Byte)~mask;
                native.devices[k] = 0;
            }
        }
    }
}

static int native_event(CicFwMoip *m, CicFwMoipEvent *ev, cicfw_u32 deadline)
{
    Byte *b = native.frame;
    unsigned n;
    int r;
    memset(ev, 0, sizeof *ev);
    if (left_ms(deadline) <= 0) return 0;
    hybrid_begin(deadline);
    r = hybrid_end(channel_recv(b, sizeof native.frame, deadline));
    if (r <= 0) return r;
    if (left_ms(deadline) <= 0) return 0;
    n = (unsigned)r;
    if (b[2] == 6) {
        if (n != 8 || b[3] != 0xdb || be16(b+4) != 1) return -1;
    } else if (n == 6 && b[3] == 0xdb && (b[2] == 4 || b[2] == 11)) {
        if (b[2] == 4) native.local = be16(b+4);
        else native.physical = be16(b+4);
    } else if (n == 4 && be16(b+2) == 0x0500) {
        b[3] = 1;
        if (native_write(b, 4, deadline)) return -1;
    } else if (n == 4 && (b[2] == 3 || b[2] == 10)) {
        if (b[2] == 3 ? b[3] == 5 || b[3] == 2 : !b[3]) m->network = 0;
        if (b[2] == 3 ? b[3] == 4 : b[3] == 1) m->network = 1;
    } else if (be16(b+2) == 0x0701) {
        unsigned add, del;
        if (n < 8 || (m->snapshot && !native.gmtp)) return -1;
        add = be16(b+4);
        del = be16(b+6);
        if (8u + 4u*(add+del) != n) return -1;
        native.gmtp = 1;
        m->snapshot = 1;
        if (m->network < 0) m->network = 1;
        native_reg(m, b+8, add, 1);
        native_reg(m, b+8+4*add, del, 0);
    } else if (n >= 12 && b[2] == 2 && (b[3] == 0xdb || b[3] <= 1)) {
        if (be16(b+6) == 0x0200 && b[8] == 10 && b[9] <= 1 && be16(b+10) == 0x0c00) {
            unsigned off = b[9] ? 12 : 13;
            if (native.gmtp || n < off || (n-off)%4) return -1;
            if (!b[9] && (!m->snapshot || b[12] > 4 || (b[12] < 2 && n != off))) return 1;
            if (b[9] || b[12] == 4) {
                memset(m->models, 0, sizeof m->models);
                memset(native.devices, 0, sizeof native.devices);
                m->snapshot = 1;
            }
            native_reg(m, b+off, (n-off)/4, b[9] || b[12] >= 3);
        } else if (m->registered && b[6] == 6 && b[7] == m->tester && be16(b+8) == 0x50) {
            if (b[11] == 0x12) return 1;
            b[3] = 0xdb;
            if (cicfw_moip_parse(b, n, m->tester, ev)) return -1;
            if (ev->type == CICFW_MOIP_EV_ERROR) {
                m->most_error = (unsigned)ev->a;
                m->most_info = (unsigned)ev->b;
            }
        }
    }
    if (m->registered && !(m->models[m->tester >> 3] & (1u << (m->tester & 7u)))) return -1;
    return 1;
}

static int native_tx(Byte *b, unsigned n, cicfw_u32 deadline)
{
    b[4] = (Byte)(native.destination >> 8);
    b[5] = (Byte)native.destination;
    b[11] = (Byte)native.gmtp;
    return native_write(b, n, deadline);
}

/* Never use unsolicited or negative identification as proof of an ECU route. */
static int native_ident(CicFwMoip *m, unsigned target)
{
    static const Byte id[2][3] = {{0x1a,0x80,0},{0x22,0xf1,0x50}};
    unsigned i, k;
    for (i = 0; i < 2; i++) {
        cicfw_u32 until = cicfw_clock_ms() + 900u;
        if (cicfw_moip_send(m,target,m->tester,id[i],2u+i,until)) return -1;
        for (k = 0; k < 64; k++) {
            CicFwDiagFrame f;
            int r = cicfw_moip_receive(m, &f, until);
            if (r < 0) return -1;
            if (!r) break;
            if (f.source != target || f.target != m->tester) continue;
            if (f.size == 3 && f.bytes[0] == 0x7f && f.bytes[1] == id[i][0]) {
                if (f.bytes[2] != 0x78) break;
                continue;
            }
            if (!i && (f.size == 31 || f.size == 60) && be16(f.bytes) == 0x5a80 &&
                be16(f.bytes+10) != 0xffff && be16(f.bytes+12) && be16(f.bytes+12) != 0xffff) return 1;
            if (i && f.size == 6 && be16(f.bytes) == 0x62f1 && f.bytes[2] == 0x50 &&
                f.bytes[3] == 0x0f && be16(f.bytes+4) && be16(f.bytes+4) != 0xffff) return 1;
        }
    }
    return 0;
}

/* Close the previous tester before trying another. A device-specific route
 * is considered only after the ordinary GMTP engine address stayed silent. */
int hybrid_native_open(CicFwMoip *m, unsigned port, unsigned avoid, unsigned *identified)
{
    cicfw_u32 start = cicfw_clock_ms();
    unsigned attempt, tried = 0, k, rank, first = 0, guard;
    Byte hello[] = {0,8,6,0xdb,0,1,0,2}, ready[] = {0,4,1,9}, reg[] = {0,8,1,0,5,6,0,0};
    CicFwMoipEvent ev;
    if (native.owner || m->sock >= 0) return -1;
    *identified = 0;
#ifdef SPORT_MTP_COMPANION
    /* Two routes may both answer ID but never yield a measurement.
     * Continue through the list instead of alternating the first two. */
    for (k = 0; k < sizeof testers; ++k) if (testers[k] == avoid) first = k + 1;
#endif
    for (attempt = 0; attempt < sizeof testers; attempt++) {
        cicfw_u32 until = cicfw_clock_ms()+2500u;
        unsigned fallback = sizeof testers, device;
        int rc;
        memset(m, 0, sizeof *m);
        m->network = -1;
        m->sock = -1;
        if (cicfw_clock_ms()-start > 17500u) return -1;
        hybrid_begin(until);
        if (hybrid_end(channel_open(port, until))) return -1;
        memset(&native, 0, sizeof native);
        native.owner = m;
        m->sock = 0; /* logical open flag only, never passed to socket functions */
        if (native_write(hello, sizeof hello, until) || native_write(ready,sizeof ready,until)) goto fail;
        for (guard = 0; guard < 1024; guard++) {
            if (native_event(m, &ev, until) <= 0 || m->network == 0) goto fail;
            if (!m->snapshot || m->network != 1) continue;
            for (rank = 0; rank < sizeof testers; rank++) {
                unsigned id;
                k = first + rank;
                if (k >= sizeof testers) k -= sizeof testers;
                id = testers[k];
                if ((tried & (1u << k)) || !(m->models[id>>3] & (1u << (id&7u)))) continue;
                if (id != avoid) break;
                fallback = k;
            }
            if (rank == sizeof testers) k = fallback;
            if (k < sizeof testers) break;
            if (attempt) goto fail;
        }
        if (guard == 1024) goto fail;
        tried |= 1u << k;
        m->tester = reg[6] = testers[k];
        reg[7] = native.gmtp ? 0xdb : 0;
        m->listed = m->gateway = 1;
        if (native_write(reg, sizeof reg, until)) goto fail;
        m->registered = 1;
        until = cicfw_clock_ms()+1200u;
        for (guard = 0; guard < 1024; guard++) {
            rc = native_event(m, &ev, until);
            if (rc < 0 || m->network == 0) goto fail;
            if (!rc) break;
        }
        if (guard == 1024) goto fail;
        rc = native_ident(m, 0x12);
        device = native.devices[k];
        if (!rc && native.gmtp && device && device != 0xffff &&
            device != native.local && device != native.physical) {
            native.destination = device;
            rc = native_ident(m, 0x12);
            if (!rc) native.destination = 0;
        }
        if (rc > 0) { *identified = 0x12; return 0; }
        if (!rc && native_ident(m, 0x13) > 0) { *identified = 0x13; return 0; }
        cicfw_moip_close(m);
    }
    return -1;
fail:
    cicfw_moip_close(m);
    return -1;
}
