#ifndef SPORT_RENDER_H
#define SPORT_RENDER_H
#include <stdint.h>
#include "telemetry.h"
extern const char *titles[8];
int frame_snapshot(const Snapshot *s, double dt, double in, double out, int reset, int paint);
#define WIDTH 1280
#define HEIGHT 480
extern const char *designs[8];
int begin_display(int design, const char *scene);
const uint32_t *pixels(void);
int save_frame(const char *path);
void end_display(void);
#endif
