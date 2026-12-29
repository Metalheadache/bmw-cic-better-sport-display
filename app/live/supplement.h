#ifndef SPORT_SUPPLEMENT_H
#define SPORT_SUPPLEMENT_H
#include "diagnostics.h"
#include "../src/telemetry.h"
int sport_mss60(const CfwCarReply *id);
int sport_aux(Signal signal, unsigned option, double *value, ReadReport *report);
#endif
