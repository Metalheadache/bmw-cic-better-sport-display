static double dial_angle(double v) { return -128 + 256 * v / 9000; }
static void stuttgart(void) {
    double low[] = {0, 40, 40, 11, 0}, high[] = {9000, 130, 160, 16, 63};
    const double from[] = {-128, -150, 150, -150, 150}, to[] = {128, 24, -24, 14, -14};
    const int xs[] = {640, 338, 942, 130, 1150}, ys[] = {240, 262, 262, 284, 284};
    double values[] = {m.r, val(CLT, 40), val(OIL, 40), val(VOLT, 11), val(FUEL, 0)};
    if(turbo()){
        /* Original 5- and 3-interval scales, in physical gauge bar. */
        low[3]=0;high[3]=2.5;high[4]=3.15;
        values[3]=isnan(instant_boost) ? 0 : instant_boost;
        values[4]=isnan(instant_peak) ? 0 : instant_peak;
    }
    double in = m.in, out = m.out, nd = 0;
    for (int i = 0; i < 5; i++) {
        double lo = from[i], hi = to[i], a = mix(lo, hi, P(values[i], low[i], high[i]));
        double e = m.ease[i] = m.still || m.first || !i ? a : track(m.ease[i], a, 7);
        int order = (i + 1) / 2;
        double v = e, t = .12 + order * .07;
        if (in < 1) {
            double up = P(in, t, t + .33), dn = P(in, t + .36, t + .72);
            v = dn > 0 ? mix(hi, e, smooth(dn)) : mix(lo, hi, smooth(up));
        }
        if (out > 0) {
            double u = P(out, 0, .55);
            v = e + (lo - e) * u * u;
        }
        if (!i)
            nd = fixed(v, 2);
        rotate(NODES(Q(n_rpm), Q(n_clt), Q(n_oil), Q(n_volt), Q(n_fuel))[i], v, xs[i], ys[i]);
        op(NODES(Q(d_rpm), Q(d_clt), Q(d_oil), Q(d_volt), Q(d_fuel))[i],
           E(P(in, order * .09, .22 + order * .09)) * (1 - P(out, .5 - order * .16, .95 - order * .16)));
    }
    static const char *face[] = {"#0e0f11", "#0b3a86", "#10213d", "#0e0f11", "#a30d06"},
                      *bez[] = {"#4b4d51", "#8fc0ff", "#5f7ea8", "#4b4d51", "#ff8a7a"};
    for (int i = 0; i < 2; i++) {
        int h = m.heat[i];
        Node *f = i ? Q(face_clt) : Q(face_oil);
        f->fill = face[h];
        f->stroke = bez[h];
        (i ? Q(s_clt) : Q(s_oil))->fill = h == READY || !h ? "#c6c8ca" : "#ffffff";
    }
    Q(face_fuel)->stroke = m.low ? "#ffb000" : "#4b4d51";
    for (int i = 0; i < 5; i++) {
        Node *v = VALUES[i], *w = OLD_VALUES[i];
        double c = C(ago(i) / .38), ez = smooth(c);
        int h = (i < 2 ? 78 : i == 4 ? 40 : 48) * (rising(i) ? 1 : -1);
        v->textContent = m.text[i];
        w->textContent = previous(i);
        if(turbo() && i==VOLT){
            /* Leave room for the minus sign when the manifold is in vacuum. */
            v->font_size = strlen(v->textContent)>4 ? 40 : 50;
            w->font_size = strlen(w->textContent)>4 ? 40 : 50;
        }
        move(v, 0, h * (1 - ez));
        move(w, 0, -h * ez);
        op(w, c < 1);
    }
    Q(rpm)->textContent = m.rpm;
    op(Q(rpm), P(in, .4, .6));
    arc(Q(red), 640, 240, 201, dial_angle(m.limit), 128, 1);
    double l = out > 0 ? 0 : in < 1 ? sin(M_PI * P(in, .1, .8)) : m.red ? 1 : m.led;
    for (int i = 0; i < 2; i++) {
        Node *n = i ? Q(sl) : Q(sr);
        dash(n, 100 * l, 300);
        n->stroke = m.red ? "#3f8cff" : l > .78 ? "#ff2a1c" : l > .42 ? "#ff8a00" : "#ffc400";
        op(n, m.red ? (blink(9) ? 1 : .12) : l > .01);
    }
    double p = C(m.sh / .45);
    Q(rip)->r = d1(150 + 72 * E(p));
    op(Q(rip), m.still ? 0 : .7 * (1 - p));
    m.lm = m.first || m.still ? m.limit : track(m.lm, m.limit, 5);
    double full = -141 + 282 * E(P(in, .05, .5)) * (1 - E(P(out, .5, .95)));
    double bands[] = {-141, dial_angle(3500), dial_angle(m.lm), 141};
    for (int i = 0; i < 3; i++) {
        Node *b = NODES(Q(l0), Q(l1), Q(l2))[i];
        for (int j = 0; j < 2; j++) {
            Node *e = j ? b : NODES(Q(u0), Q(u1), Q(u2))[i];
            double end = fmin(bands[i + 1], j ? nd : full);
            if (end - bands[i] < .3)
                e->d = "M0 0";
            else
                arc(e, 640, 240, 164.5, bands[i], end, 1);
        }
        b->stroke = m.red ? "#dc1f2e" : i == 0 ? "#2f93dc" : i == 1 ? "#1d3f9e" : "#dc1f2e";
    }
    rotate(Q(c1), d1(bands[1]), 640, 240);
    rotate(Q(c2), d1(bands[2]), 640, 240);
    op(Q(c1), full > bands[1]);
    op(Q(c2), full > bands[2]);
    rotate(Q(edge), nd, 640, 240);
    op(Q(dash), P(in, .45, .7) * (1 - P(out, .3, .6)));
    double k = m.still ? 0 : fmax(0, 1 - m.sh / .35);
    rotate(Q(dash), m.dir * 16 * k * k, 640, 240);
}
