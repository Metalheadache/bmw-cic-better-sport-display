#ifndef SPORT_SUPPLEMENT_H
#define SPORT_SUPPLEMENT_H
#include "diagnostics.h"
#include "../src/telemetry.h"
/* Supplemental rules apply only alongside a verified primary profile. */
typedef enum { EXTRA_NONE, MSS60_COOLANT, MSS60_CONFIRM, MSV80_PACKED } ExtraRule;
ExtraRule sport_extra(const char *name, unsigned target, const CfwCarReply *id);
int sport_standard(Signal signal, double *value, ReadReport *report);
int sport_aux(Signal signal, unsigned option, double *value, ReadReport *report);
#endif
