static void sport(void) {
    double in = m.in, out = E(m.out * 1.5);
    double boot =
        in < 1 ? (in < .55 ? E(P(in, .12, .55)) : 1 - P(in, .6, 1) * (1 - m.r / 9000)) : m.r / 9000;
    double f = C(boot) * (1 - out);
    int flash = m.red && blink(11);
    dash(Q(ring), 678.4 * f, 2000);
    Q(ring)->stroke = m.red                             ? (flash ? "#ff2b1c" : "#e3170b")
                      : m.r > m.limit - 900 && !m.still ? "#ffcf00"
                                                        : "#c6f500";
    arc(Q(lim), 640, 262, 158, -138 + 246 * m.limit / 9000, 108, 1);
    EACH(rn) G(rn, i)->fill = f * 9 > i + .18 ? "#0a0d00" : "#d5dbc2";
    EACH(led) {
        Node *e = G(led, i);
        double o = in < 1  ? fmax(0, 1 - fabs(in * 1.6 * 12 - 1.5 - i) * .7)
                   : m.red ? flash
                           : m.led * 10.2 > i;
        op(e, o * (1 - out));
        e->fill = m.red ? "#ff2b1c" : e->data_c;
    }
    Q(gear)->textContent = gear(m.gear);
    Q(rpm)->textContent = m.rpm;
    double p = C(1 - m.sh / .26);
    scale_at(Q(gearG), 1 + .34 * p * p, 262);
    Q(gear)->fill = m.red ? (flash ? "#ff2b1c" : "#ffffff") : p > .35 ? "#c6f500" : "#ffffff";
    op(Q(gearG), P(in, .3, .55) * (1 - out));
    op(Q(rpm), P(in, .5, .75) * (1 - out));
    Q(rpmL)->opacity = Q(rpm)->opacity;
    /* Keep the original gear face available for a verified gear source. */
    int centreRPM = m.gear < 0;
    Node *number = Q(rpm);
    number->x = centreRPM ? 637 : 872;
    number->y = centreRPM ? 294 : 452;
    number->text_anchor = centreRPM ? "middle" : "end";
    number->font_size = centreRPM ? (strlen(m.rpm)>4 ? 78 : 96) : 84;
    if (centreRPM) {
        Q(gearG)->opacity = Q(rpmL)->opacity = 0;
    }
    for (int i = 0; i < 5; i++) {
        Node *v = VALUES[i], *e = NODES(Q(f_oil), Q(f_clt), Q(f_volt), Q(f_fuel), Q(f_range))[i];
        v->textContent = m.text[i];
        double a = ago(i);
        op(e, a < .7 ? 1 - a / .7 : 0);
        e->width = fixed(250 * E(a / .25), 0);
        if (i < 2) {
            int h = m.heat[i];
            v->fill = h == HOT && blink(3) ? "#ff4a3a"
                      : h == COLD          ? "#58a6ff"
                      : h == WARM          ? "#8ee6ff"
                                           : "#ffffff";
        }
    }
    Q(v_fuel)->fill = m.low ? "#ffcf00" : "#ffffff";
    Q(l_oil)->textContent = m.heat[0] == HOT    ? "OIL TEMP HIGH"
                            : m.heat[0] == COLD ? "OIL COLD"
                                                : "ENGINE OIL TEMP";
    Q(l_clt)->textContent = m.heat[1] == HOT ? "WATER TEMP HIGH" : "WATER TEMP";
    EACH(cell) {
        double b = E(P(in, .2 + i * .07, .6 + i * .07)), o = P(m.out, .05 * i, .4 + .05 * i);
        op(G(cell, i), b * (1 - o));
        move(G(cell, i), (i < 2 ? -1 : 1) * 46 * (1 - b + o), 0);
    }
    move(Q(mk), 40 + 300 * C((val(OIL, 20) - 20) / 120), 6);
    Q(fb)->width = d1(300 * C(turbo() ? (isnan(instant_boost) ? 0 : instant_boost/3) : val(FUEL, 0)/63));
    op(nodes + nodes->first, E(P(in, 0, .16)) * (1 - P(m.out, .62, 1)));
}
static double race_x(double v) { return 56 + 1168 * v / 9000; }
static void race(void) {
    double in = m.in, out = m.out, v = m.r;
    if (in < 1)
        v = in < .5 ? 9000 * E(P(in, .05, .5)) : 9000 + (m.r - 9000) * E(P(in, .55, 1));
    v *= 1 - E(out * 1.8);
    if (m.first || m.still) {
        m.pk = m.still ? v + 450 : v;
        m.pk_time = 0;
    }
    if (v > m.pk) {
        m.pk = v;
        m.pk_time = 0;
    } else if ((m.pk_time += m.dt) > .55)
        m.pk = fmax(v, m.pk - 6500 * m.dt);
    const char *zone = in < .55             ? (v < 5200   ? "#1f9fdc"
                                               : v < 7600 ? "#ffb400"
                                                          : "#ee1c1c")
                       : m.red              ? (blink(9) ? "#ff2a20" : "#d81414")
                       : v > m.limit - 400  ? "#ee1c1c"
                       : v > m.limit - 1400 ? "#ffb400"
                                            : "#1f9fdc";
    Q(bar)->width = d1(fmax(0, race_x(v) - (v < 1 ? 56 : 0)));
    Q(bar)->fill = m.still && !m.red ? (m.r > 7600 ? "#ffb400" : "#1f9fdc") : zone;
    move(Q(peak), race_x(m.pk), 0);
    op(Q(peak), !(out > 0 || in < .6));
    Q(lim)->x = d1(race_x(m.limit));
    Q(lim)->width = d1(1280 - race_x(m.limit));
    double k = E(m.sh / .16), d = m.dir * 150, gi = P(in, .45, .6) * (out <= .25);
    Q(gear)->textContent = gear(m.gear);
    if(!turbo())Q(gear2)->textContent = gear(m.old);
    move(Q(gA), 0, d * (1 - k));
    move(Q(gB), 0, -d * k);
    op(Q(gA), k * gi);
    op(Q(gB), m.still ? 0 : (1 - k) * gi);
    Q(gear)->fill = Q(gear)->stroke = m.red && blink(9) ? "#ee1c1c" : "#ffffff";
    /* Match the outline proportion of the Michroma numerals. */
    int centreRPM = m.gear < 0;
    Node *number = Q(gear);
    number->font_size = centreRPM ? (strlen(m.rpm)>4 ? 78 : 96) : 196;
    number->y = centreRPM ? 304 : 362;
    number->stroke_width = centreRPM ? number->font_size * .085 : 18;
    if (centreRPM) {
        number->textContent = m.rpm;
        move(Q(gA),0,0);
        op(Q(gA),gi);
        op(Q(gB),0);
    }
    if(turbo()){
        number->textContent=boost_centre;
        number->font_size=strlen(boost_centre)>4 ? 78 : 96;
        number->stroke_width=number->font_size*.085;
        number->y=304;
        move(Q(gA),0,0);move(Q(gB),0,0);
        op(Q(gA),gi);op(Q(gB),gi);
    }
    for (int j = 0; j < 5; j++) {
        Node *e = VALUES[j];
        e->textContent = m.text[j];
        if (j < 2 || j == FUEL) {
            int h = j < 2 ? m.heat[j] : m.low ? HOT : READY;
            e->fill = e->stroke = h == HOT    ? "#ff3b30"
                                  : h == COLD ? "#5cb8ff"
                                  : h == WARM ? "#ffe08a"
                                              : "#ffffff";
        }
    }
    Q(speed)->textContent = m.speed;
    static const char *const states[] = {"NO DATA", "COLD", "WARM UP", "READY", "OVERHEAT", "OIL --"};
    Q(state)->textContent = in < .55 ? "SELF TEST" : states[m.state];
    EACH(rl) {
        double a = 480 * (1 - E(P(in, .35 + i * .1, .65 + i * .1)) + E(P(out, .15 + i * .1, .55 + i * .1)));
        move(G(rl, i), -a, 0);
        move(G(rr, i), a, 0);
    }
    op(Q(foot), P(in, .6, .85) * (1 - P(out, .3, .6)));
    double mw = 620 * C((val(OIL, 20) - 20) / 120);
    Q(mb)->width = d1(mw);
    Q(mb)->fill = m.heat[0] == HOT                         ? "#ee1c1c"
                  : m.heat[0] == COLD || m.heat[0] == WARM ? "#1f9fdc"
                                                           : "#21d04a";
    Q(mm)->x = d1(326 + mw);
    op(nodes + nodes->first, E(P(in, 0, .14)) * (1 - P(out, .75, 1)));
}
