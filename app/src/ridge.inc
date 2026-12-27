/* Terrain's numeric path. Preserve each JS operation and the SVG decimal
 * parser's float addition. Avoid building and parsing 3,740 numbers per tick. */
#pragma STDC FP_CONTRACT OFF
static float ridges[22][85][2];
static float decimal_coord(double v) {
    /* Coordinates are bounded by the fixed scene. Subtraction of the
       integer part is exact. Resolve ambiguous midpoints by comparing
       a scaled integer against the exact product of the fraction and 10. */
    double mag = fabs(v);
    int whole = (int)mag;
    double part = mag - whole;
    int n = (int)(part * 10);
    double mid = n + 0.5;
    if (part * 10 > mid || (part * 10 == mid && (part * 8 - mid) + part * 2 >= 0))
        n++;
    float result = (float)whole + (float)n / 10.f;
    return v < 0 ? -result : result;
}
static void emit_ridge(int i, const float *row, int on, double half, double y, double amp, double up,
                       double lift, double phase, double time) {
    static double lift_time, wave[85];
    static int ready;
    if (lift != 0 && (!ready || lift_time != time)) {
        for (int k = 0; k <= 84; k++)
            wave[k] = 0.6 + 0.4 * sin(k * 0.32 + time * 9);
        lift_time = time;
        ready = 1;
    }
    for (int k = 0; k <= 84; k++) {
        double h = row ? row[k] : 0;
        h = h * up + (on ? 0.018 * sin(k * 7.3 + (i - phase) * 3.1) * up : 0);
        if (lift != 0)
            h += lift * wave[k];
        ridges[i][k][0] = decimal_coord(640 - half + 2 * half * k / 84);
        ridges[i][k][1] = decimal_coord(y - h * amp);
    }
}
#pragma STDC FP_CONTRACT DEFAULT
