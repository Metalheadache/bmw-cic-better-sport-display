#include "tuning.h"
DrawPlan display_plan={32,2,0,0,0,0};
void display_plan_for(int k){
    static const DrawPlan plans[8]={
        {16,1,1,5,1200,0},
        {32,2,2,0,0,0},
        {48,3,2,3,300,0},
        {32,2,0,5,0,0},
        {32,2,0,0,0,0},
        {32,2,3,5,0,0},
        {64,4,4,1,0,0},
        {32,2,0,0,0,0}};
    display_plan=plans[k];
#ifdef MEASURE_PLANS
    const char *p=getenv("DRAW_PLAN");
    if(p&&sscanf(p,"%u,%u,%u,%u,%u,%u",&display_plan.rows,&display_plan.parts,
      &display_plan.refine,&display_plan.layer,&display_plan.merge,&display_plan.late)!=6)abort();
#endif
}
