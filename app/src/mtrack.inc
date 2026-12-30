static double xo(double y) { return 958 + (404 - y) * .46; }
static double mirror(double x, int left_side) { return d1(left_side ? 1280 - x : x); }
static const char *quad(double f, int l) {
    double w = l ? 70 : 104, y = 404 - 330 * f;
    rail_key(l,mirror(xo(y),l),d1(y),mirror(xo(y)-w,l));
    char *s = tmp();
    sprintf(s, "M%.1f 404L%.1f 404L%.1f %.1fL%.1f %.1fZ", mirror(958 - w, l), mirror(958, l),
            mirror(xo(y), l), d1(y), mirror(xo(y) - w, l), d1(y));
    return s;
}
static void side(double f, int l, double line) {
    /* Approved M Track variant. Preserve both fade envelopes and the
       original shift lighting. Continue tracking the trail during driving
       so the original shutdown state is still available. */
    const int driving=m.in==1 && m.out==0;
    double y = 404 - 330 * f, w = l ? 70 : 104;
    double old = m.first ? f : m.ghost[l];
    m.ghost[l] = m.still || f > old ? f : f + (old - f) * exp(-m.dt * 4.2);
    (l ? Q(Lfill) : Q(Rfill))->d = quad(f, l);
    if(driving)op(l ? Q(Lghost) : Q(Rghost),0);
    else (l ? Q(Lghost) : Q(Rghost))->d = quad(m.ghost[l], l);
    char *s = tmp();
    sprintf(s, "M%.1f %.1fH%.1f", mirror(xo(y) - 106, l), d1(y), mirror(xo(y) + 3, l));
    (l ? Q(Lll) : Q(Rll))->d = s;
    double h = fmin(60, 16 + (l ? 0 : fabs(m.vel)) / 130), y2 = fmin(404, y + h);
    s = tmp();
    sprintf(s, "M%.1f %.1fH%.1fL%.1f %.1fH%.1fZ", mirror(xo(y) - w, l), d1(y), mirror(xo(y), l),
            mirror(xo(y2), l), d1(y2), mirror(xo(y2) - w, l));
    (l ? Q(Llg) : Q(Rlg))->d = s;
    dash(l ? Q(Ledge) : Q(Redge), 100 * line, 300);
    op(l ? Q(Ltop) : Q(Rtop), line);
    op(l ? Q(Lbot) : Q(Rbot), line);
    op(l ? Q(Lint) : Q(Rint), line);
    op(l ? Q(LG) : Q(RG), line > .01);
    op(l ? Q(Llead) : Q(Rlead), line);
    EACH(bR)
    op(l ? G(bL, i) : G(bR, i), E(P(m.in, .1 + i * .05, .4 + i * .05)) *
                                    (1 - P(m.out, .5 - i * .05, .9 - i * .05)) *
                                    (driving ? .34 : .34 + .66 * C(f * 7.4 - i - .6)));
    for (int i = 0; i < (l ? COUNT(on) : COUNT(rn)); i++) {
        Node *e = l ? G(on, i) : G(rn, i);
        double k = l ? C(1.1 - fabs(i * 20 - f * 110) / 20) : C(1.25 - fabs(i - f * 8.4));
        e->fill = k > .35 ? "#ffffff" : l ? "#9cbcff" : "#ff98a0";
        e->font_weight = k > .35 ? 700 : 500;
        op(e, line * (.55 + .45 * k));
        e->font_size = d1(30 + (l ? 6 : 12) * k);
    }
}
static void mtrack(void) {
    double in = m.in, out = m.out, o = E(out * 1.25), rf = m.r / 8400, of = C((val(OIL, 40) - 40) / 110);
    m.oil = m.first || m.still ? of : track(m.oil, of, 6);
    double sweep = E(P(in, .22, .62)), back = E(P(in, .64, 1));
    double r = fmin(1, in < 1 ? sweep + (rf - 1) * back : rf) * (1 - o),
           l = fmin(1, in < 1 ? sweep + (m.oil - 1) * back : m.oil) * (1 - o);
    double line = E(P(in, 0, .3)) * (1 - E(P(out, .45, 1)));
    side(r, 0, line);
    side(l, 1, line);
    op(Q(fac), line);
    op(Q(plate), line);
    op(Q(ltk), line);
    op(Q(rail), line);
    EACH(rl) {
        Node *e = G(rl, i);
        double a = e->data_a, t = fmin(e->data_b, fmax(a, l)), y = 404 - 330 * a, y2 = 404 - 330 * t;
        op(e, l > a + .004);
        char *s = tmp();
        sprintf(s, "M%.1f %.1fL%.1f %.1f", d1(1280 - xo(y) + 88), d1(y), d1(1280 - xo(y2) + 88), d1(y2));
        e->d = s;
    }
    double pk = C((fixed(val(OM,0),0) - 40) / 110);
    m.pk = m.first || m.still ? pk : track(m.pk, pk, 5);
    double py = 404 - 330 * m.pk;
    move(Q(peak), 1280 - xo(py) + 106, py);
    op(Q(peak), pk > 0 && m.pk - l > .02 ? P(in, .9, 1) * (1 - P(out, 0, .2)) : 0);
    double gl = in < 1 ? P(in, .5, 1) : C(m.sh / .42);
    move(Q(glint), in < 1 || m.dir > 0 ? -90 + 330 * gl : 240 - 330 * gl, 0);
    op(Q(glint), m.still ? 0 : .28 * sin(M_PI * gl));
    double kk = m.still ? 0 : fmax(0, 1 - m.sh / .4);
    move(Q(strp), m.dir * 34 * kk * kk, 0);
    double dx=d1(m.dir * 34 * kk * kk);
    ribbon_phase=(int)(dx*10+(dx>=0?.5:-.5));
    op(Q(Rfill), m.red && !blink(8) ? .72 : 1);
    Q(Lfill)->fill = m.heat[0] == HOT ? "#ff1f35" : "url(#Lfl)";
    op(Q(glow), E(P(in, .1, .7)) * (1 - o) * (m.red ? .45 : 1));
    op(Q(shaft), (1 - o) * P(in, .3, .8));
    EACH(led) {
        int j = i < 5 ? i : 9 - i;
        double v = in < 1 ? C(1 - fabs(P(in, .2, .75) * 7 - 1 - j)) : m.red ? blink(9) : m.led * 5.3 > j;
        op(G(led, i), v * (1 - o));
        G(led, i)->fill = m.red ? "#ff1f35" : j < 2 ? "#ffc400" : j < 4 ? "#ff7a00" : "#ff1f35";
    }
    double k = E(m.sh / .24), d = m.dir * 70;
    Q(gear)->textContent = gear(m.gear);
    Q(gear2)->textContent = gear(m.old);
    move(Q(gA), d * .46 * (1 - k), -d * (1 - k));
    op(Q(gA), k);
    move(Q(gB), -d * .2 * k, d * .42 * k);
    op(Q(gB), m.still ? 0 : 1 - C(m.sh / .09));
    Q(gear)->fill = m.red ? "#ff4a5a" : "#ffffff";
    /* The badge inherits the full centre group's scale and fade. */
    Q(gA)->first = m.gear < 0 ? 222 : 217;
    Q(gA)->count = m.gear < 0 ? 4 : 1;
    if (m.gear < 0) {
        move(Q(gA),0,0);
        op(Q(gA),1);
        op(Q(gB),0);
    }
    double mi = E(P(in, .45, .85));
    op(Q(mid), mi * (1 - P(out, 0, .45)));
    scale_at(Q(mid), .9 + .1 * mi - .06 * P(out, 0, .45), 240);
    EACH(mini) {
        double b = E(P(in, .5 + i * .05, .85 + i * .05));
        op(G(mini, i), b * (1 - P(out, .1, .5)));
        move(G(mini, i), -9.2 * (1 - b), 20 * (1 - b));
    }
    for (int j = 0; j < 5; j++) {
        Node *e = VALUES[j];
        e->textContent = m.text[j];
        if(turbo() && j==VOLT)e->font_size = strlen(m.text[j])>4 ? 30 : 36;
        double a = E(ago(j) / .32);
        op(e, .25 + .75 * a);
        move(e, -6 * (1 - a), 13 * (1 - a));
    }
    Q(speed)->textContent = m.speed;
    Q(rpm)->textContent = m.rpm;
    dash(Q(mb_clt), 100 * C((val(CLT, 40) - 40) / 90), 300);
    Q(mb_clt)->stroke = m.heat[1] == HOT ? "#ff1f35" : m.heat[1] == COLD ? "#2f7bff" : "#ffffff";
    dash(Q(mb_fuel), 100 * C(turbo() ? (val(FUEL,-50)+50)/200 : val(FUEL, 0)/63), 300);
    Q(mb_fuel)->stroke = m.low ? "#ffc400" : "#ffffff";
    static const char *const states[] = {"NO DATA", "COLD", "WARM UP", "READY", "HOT", "OIL --"};
    Q(state)->textContent = states[m.state];
    Q(chip)->fill = m.state == HOT ? "#c8102e" : "#1c4fd0";
    op(Q(chip), m.state == HOT ? (m.still ? 1 : .75 + .25 * sin(m.t * 7)) : m.state == COLD);
}
