#ifndef SPORT_ROAD_H
#define SPORT_ROAD_H
#include "diagnostics.h"
typedef enum { ROAD_INVALID, ROAD_LEGACY, ROAD_PARKED, ROAD_QUERY } RoadMode;
RoadMode road_event(const uint8_t *bytes, unsigned n, double *kmh);
enum { ROAD_METHODS = 3 };
int road_read(unsigned method, double *kmh, ReadReport *report);
#endif
