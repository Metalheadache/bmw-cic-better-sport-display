#ifndef SPORT_TUNING_H
#define SPORT_TUNING_H
/* Fixed per-theme choices. The lab may override only before opening a display. */
typedef struct {
    unsigned rows, parts, refine, layer, merge, late;
} DrawPlan;
extern DrawPlan display_plan;
void display_plan_for(int k);
#endif
