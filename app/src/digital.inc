static void segment(void) {
    double in = m.in, out = m.out;
    int test = in < .52, dark = out > 0, inv = m.red && !m.still, pol = inv || (m.sh < .07 && !m.still);
    const char *fg = pol ? "#070908" : "#eef3ea", *bg = pol ? "#949791" : "#070908";
    Q(all)->fill = fg;
    background = bg;
    double front = P(in, 0, .3) * 8400, drain = P(in, .52, .95);
    EACH(bar) {
        Node *e = G(bar, i);
        double v = e->data_v;
        int on = in < 1 ? (test ? v <= front : v <= 8400 - (8400 - m.r) * drain) : v <= m.r + 50;
        if (dark)
            on = 0;
        if (inv && on && v > 6000)
            on = blink(10);
        fade(e, on ? 1 : dark && out > .7 ? 0 : v > m.limit ? .34 : .1, .04, dark ? .5 : .2);
    }
    if (m.still || !*m.held || m.t - m.held_at > .14 || m.t < m.held_at) {
        strcpy(m.held, m.rpm);
        m.held_at = m.t;
    }
    const double delay[] = {0, 1, .9, 1.4, 1.9, .4};
    const int group[] = {G_oil, G_clt, G_volt, G_fuel, G_range, G_rpm};
    static const char *mapping[] = {"abcdef", "bc",     "abged", "abgcd",   "fgbc",
                                    "afgcd",  "afgedc", "abc",   "abcdefg", "abcdfg"};
    for (int j = 0; j < 6; j++) {
        const char *s = j == 5 ? m.held : m.text[j];
        int len = j == 5 ? 4 : 3;
        int pad = len - (int)strlen(s) + (strchr(s, '.') != NULL), col = pad > 0 ? pad : 0;
        char digits[24] = "    ";
        while (*s) {
            if (*s != '.')
                digits[col++] = *s;
            s++;
        }
        int off = dark || (in < 1 && in < .1 + delay[j] * .12), all = in < 1 && in < .55 + delay[j] * .16;
        for (int i = 0; i < scene->g[group[j]].n; i++) {
            char ch = digits[i / 7];
            const char *lit = ch == '-' ? "g" : ch >= '0' && ch <= '9' ? mapping[ch - '0'] : "";
            fade(&nodes[scene->g[group[j]].ids[i]], !off && (all || strchr(lit, 'a' + i % 7)), .04,
                 j == 5 && in >= 1 ? .05 : .24);
        }
    }
    EACH(dot) {
        const char *text=m.text[i ? FUEL : VOLT];
        op(G(dot,i), (view ? strchr(text,'.')!=NULL : !EQ(m.text[VOLT],"--")) && !dark && in>.27);
    }
    for (int j = 0; j < 2; j++) {
        int hot = m.heat[j] == HOT && !dark && in >= 1;
        op(j ? Q(p_clt) : Q(p_oil), hot);
        (j ? Q(i_clt) : Q(i_oil))->fill = hot ? bg : fg;
    }
    for (int j = 1; j <= 4; j++) {
        int on = !dark && (test ? in > .12 : m.state == j) && !(j == HOT && !test && !blink(2));
        op(NODES(Q(b_cold), Q(b_warm), Q(b_ready), Q(b_hot))[j - 1], on);
        Node *w = NODES(Q(w_cold), Q(w_warm), Q(w_ready), Q(w_hot))[j - 1];
        w->fill = on ? bg : fg;
        static const volatile float lit_marker=1.f;
        w->fill_opacity = on ? lit_marker : dark ? .2 * (1 - P(out, .4, .8)) : .2;
    }
    op(Q(nums), P(in, .08, .2) * (1 - P(out, .35, .8)));
    Q(labs)->opacity = Q(nums)->opacity;
    op(Q(all), 1 - P(out, .75, 1));
    EACH(gho) op(G(gho, i), 1 - P(out, .5, .95));
}
/* Pixel-aligned dot masks. Each original SVG square covers an integer rectangle.
   Submit opaque coverage directly and let the normal paint apply its opacity. */
static void dots(Node *e, int j, const char *txt, int lo, int hi, int top, int bottom, int all) {
    const int x[] = {346, 658, 40, 40, 1012, 998}, y[] = {236, 236, 342, 408, 342, 408},
              len[] = {3, 3, 4, 3, 4, 4};
    int px = j < 2 ? 12 : 7, cw = j < 2 ? 7 : 5, rows = j < 2 ? 11 : 7, col = 0;
    int pad = len[j] - (int)strlen(txt);
    const char *const *font = j < 2 ? font_b : font_s;
    for (int k = pad > 0 ? -pad : 0; k < 0 || txt[k]; k++) {
        unsigned ch = k < 0 ? ' ' : (unsigned char)txt[k];
        const char *bits = ch < 128 ? font[ch] : NULL;
        for (int r = top; r < rows && r < bottom; r++)
            for (int c = 0; c < cw; c++) {
                if (col + c < lo || col + c >= hi)
                    continue;
                if (ch == '.' ? (c != 0 || r != 6) : (!all && (!bits || bits[r * cw + c] != '#')))
                    continue;
                if (e->dot_count >= 512)
                    fail("dot overflow");
                dot_grid[e->dots - 1][e->dot_count++] = (Dot){x[j] + (col + c) * px, y[j] + r * px, px - 1};
            }
        col += ch == '.' ? 2 : cw + 1;
    }
}
static void word(int j) {
    const int map[] = {OIL, CLT, FUEL, RANGE, VOLT, RPM};
    const char *s = j == 5 ? m.rpm : m.text[map[j]];
    int rows = j < 2 ? 11 : 7;
    Node *a = NODES(Q(m_oil), Q(m_clt), Q(m_fuel), Q(m_range), Q(m_volt), Q(m_rpm))[j];
    Node *b = NODES(Q(t_oil), Q(t_clt), Q(t_fuel), Q(t_range), Q(t_volt), Q(t_rpm))[j];
    a->dots = j * 2 + 1;
    b->dots = j * 2 + 2;
    a->dot_count = b->dot_count = 0;
    if (!m.words[j][0]) {
        strcpy(m.words[j], s);
        strcpy(m.previous[j], s);
        m.at[j] = -9;
    }
    if (!EQ(s, m.words[j])) {
        strcpy(m.previous[j], m.words[j]);
        strcpy(m.words[j], s);
        m.at[j] = m.still ? -9 : m.t;
    }
    double u = m.t - m.at[j], to = 0;
    if (m.in < .5)
        dots(a, j, s, 0, 99, 0, ceil(rows * P(m.in, .08 + j * .03, .34 + j * .03)), 1);
    else if (m.in < 1) {
        int col = ceil(30 * P(m.in, .52 + j * .03, .8 + j * .03));
        dots(a, j, s, 0, col, 0, 99, 0);
        if (col < 30)
            dots(b, j, s, col, 99, 0, 99, 1);
        to = .55;
    } else if (m.out > 0) {
        int cut = rows - floor(rows * (1 - P(m.out, .1 + j * .05, .55 + j * .05)));
        dots(a, j, s, 0, 99, cut, 99, 0);
        if (cut)
            dots(b, j, s, 0, 99, fmax(0, cut - 3), cut, 0);
        to = .3;
    } else if (j == 5) {
        dots(a, j, s, 0, 99, 0, 99, 0);
        if (*m.trail && !EQ(m.trail, s))
            dots(b, j, m.trail, 0, 99, 0, 99, 0);
        to = .16;
    } else {
        int col = u > .2 ? 99 : ceil(26 * u / .2);
        dots(a, j, s, 0, col, 0, 99, 0);
        if (col < 99)
            dots(a, j, m.previous[j], col, 99, 0, 99, 0);
        if (u < .6) {
            dots(b, j, m.previous[j], 0, col, 0, 99, 0);
            to = .38 * exp(-u * 6);
        }
    }
    op(b, to);
}
static void amber(void) {
    if(m.first && turbo() && !(view&UNIT_PSI)){
        /* Keep the unlit dot matrix aligned with the hundredths column. */
        for(int i=0;i<2;i++){
            int j=i ? 4 : 2;
            Node *grid=G(ghost,j);
            grid->dots=16+i;
            grid->dot_count=0;
            dots(grid,j,"8.88",0,99,0,99,1);
        }
    }
    double in = m.in, out = m.out;
    if (!m.still && m.t - m.held_at > .07) {
        strcpy(m.trail, m.held);
        strcpy(m.held, m.rpm);
        m.held_at = m.t;
    }
    double front = P(in, .05, .42) * 9000, dn = P(in, .5, .95);
    EACH(bar) {
        Node *e = G(bar, i);
        double v = e->data_v;
        int on = in < 1 ? (in < .5 ? v <= front : v <= 9000 - (9000 - m.r) * dn) : v <= m.r + 50;
        if (out > 0)
            on = v <= m.r * (1 - P(out, 0, .35));
        if (m.red && on && v > 7400)
            on = blink(9);
        fade(e, on ? 1 : out > 0 ? .13 * (1 - P(out, .5, .9)) : v > m.limit ? .26 : .13, .03, .34);
    }
    EACH(num)
    op(G(num, i), P(in, .05 + i * .03, .15 + i * .03) * (.62 + .38 * C(1.3 - fabs(i - m.r / 1000))) *
                      (1 - P(out, .55, .9)));
    EACH(led) {
        double v = 5750 + i * 250, o = v > 8400 || (v > m.limit && m.limit < 8000);
        if (m.red)
            o = blink(9) || fabs(fmod(m.t * 26, 14) - i) < 2 ? 1 : .1;
        if (in < 1)
            o = in < .45 ? (P(in, .1, .42) * 15 > i)
                         : (P(in, .5, .9) * 15 > 14 - i && o < 1 ? 0
                            : in < .9                            ? 1
                                                                 : o);
        if (out > 0)
            o *= 1 - P(out, .02 * i, .2 + .02 * i);
        op(G(led, i), o);
    }
    for (int j = 0; j < 6; j++)
        word(j);
    for (int j = 0; j < 2; j++) {
        int hot = m.heat[j] == HOT && in >= 1 && out <= 0;
        op(j ? Q(p_clt) : Q(p_oil), hot ? (m.still ? 1 : .86 + .14 * sin(m.t * 6))
                                    : m.heat[j] == COLD && in >= 1 && out <= 0 ? .12
                                                                               : 0);
        (j ? Q(m_clt) : Q(m_oil))->fill = (j ? Q(t_clt) : Q(t_oil))->fill = (j ? Q(lc) : Q(lo))->fill =
            hot ? "#1a0a02" : "#ff9322";
    }
    Q(m_fuel)->fill = Q(m_range)->fill = m.low && blink(1.5) ? "#ffe2b8" : "#ff9322";
    EACH(lab) op(G(lab, i), P(in, .5, .6) * (1 - P(out, .3, .6)));
    EACH(ghost) op(G(ghost, i), P(in, 0, .1) * (1 - P(out, .7, 1)));
}
