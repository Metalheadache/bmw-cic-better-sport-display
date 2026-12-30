#ifndef SPORT_RENDER_H
#define SPORT_RENDER_H
#include <stdint.h>
#include "telemetry.h"
extern const char *titles[8];
int frame_snapshot(const Snapshot *s, double dt, double in, double out, int reset, int paint);
#define WIDTH 1280
#define HEIGHT 480
extern const char *designs[8];
/* Configure only between face loads. Values and the motion model stay metric. */
enum { VIEW_TURBO=1, UNIT_MPH=2, UNIT_MILES=4, UNIT_F=8, UNIT_GAL=16, UNIT_PSI=32,
       UNIT_US=UNIT_MPH|UNIT_MILES|UNIT_F|UNIT_GAL|UNIT_PSI };
void display_options(unsigned flags);
int begin_display(int design, const char *scene);
const uint32_t *pixels(void);
int save_frame(const char *path);
void end_display(void);
#endif
