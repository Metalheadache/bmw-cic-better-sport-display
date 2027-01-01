#ifndef SD_HYBRID_API_H
#define SD_HYBRID_API_H
#include "cicfw/diag.h"
int hybrid_stalled(void);
int hybrid_native_open(CicFwMoip *, unsigned port, unsigned avoid, unsigned *identified);
#endif
