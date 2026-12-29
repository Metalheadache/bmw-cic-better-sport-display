/* Direct N20 alternatives from wangshihao0726-lang/bmw-cic-sport-data,
 * profiles/pid_maps/e8x_e9x_f10_n55_n20_mevd172.ini and src/core/telemetry.c.
 * See licenses/Sport-Data.txt. */
#include "bosch.h"
#include <string.h>

BoschN20 bosch_n20(const char *profile, unsigned target, const CfwCarReply *id) {
    if (!profile || target != 0x12 || !id || id->nrc) return BOSCH_NONE;
    const uint8_t *b = id->bytes;
    if (!strcmp(profile,"MEVD1724") && id->size == 6 &&
        !memcmp(b,"\x62\xf1\x50\x0f\x18\x10",6)) return BOSCH_MEVD1724;

    /* 1A80 needs both a matching N20 variant and the Bosch supplier byte.
       Accept newer diagnosis indices of that variant as in Live Monitor. */
    if (strcmp(profile,"MEVD174K") || (id->size != 31 && id->size != 60) ||
        b[0] != 0x5a || b[1] != 0x80 || b[18] != 0x08) return BOSCH_NONE;
    unsigned index = b[10]*256u+b[11], variant = b[12]*256u+b[13];
    if (index == 0 || index == 0xffff || (variant != 0x3233 && variant != 0x5a4a))
        return BOSCH_NONE;
    return BOSCH_MEVD174K;
}

typedef struct {
    unsigned did;
    enum { U8, U16_BE, S16_BE } encoding;
    int numerator, divisor, offset;
} Read;

/* 4000 is already the primary RPM/coolant request. The UDS profile also
   has a direct 4402 retry via n57_job_direct, so only KWP needs that here. */
static const Read rpm[] = {
    {0x4807,U16_BE,1,4,0}, {0x5819,S16_BE,1,2,0}
};
static const Read coolant[] = {
    {0x5805,U8,3,4,-48}
};
static const Read oil[] = {
    {0x5822,U8,1,1,-60}, {0x4408,S16_BE,1,10,0}, {0x4402,U16_BE,3,4,-48}
};

unsigned bosch_count(BoschN20 ecu, Signal signal) {
    if (ecu != BOSCH_MEVD174K && ecu != BOSCH_MEVD1724) return 0;
    if (signal == RPM) return sizeof rpm / sizeof *rpm;
    if (signal == CLT) return sizeof coolant / sizeof *coolant;
    if (signal == OIL) return sizeof oil / sizeof *oil - (ecu == BOSCH_MEVD1724);
    return 0;
}

int bosch_read(BoschN20 ecu, Signal signal, unsigned option, double *value, BoschDiag *diag) {
    if (diag) *diag = (BoschDiag){.rc=-2};
    if (!value || option >= bosch_count(ecu,signal)) return 0;
    const Read *r = (signal == RPM ? rpm : signal == CLT ? coolant : oil) + option;
    const uint8_t request[] = {0x22, (uint8_t)(r->did >> 8), (uint8_t)r->did};
    const CfwCarStep step = {request,sizeof request};
    CfwCarReply reply = {0};
    int rc = cfw_car_query(0x12,&step,1,0,300,&reply);
    if (diag) *diag = (BoschDiag){r->did,reply.nrc,reply.size,rc};
    const uint8_t *b = reply.bytes;
    if (rc || reply.nrc || reply.cached || reply.size != (r->encoding == U8 ? 4u : 5u) ||
        b[0] != 0x62 || b[1] != request[1] || b[2] != request[2]) return 0;

    int raw = b[3];
    if (r->encoding == U8) {
        if (raw == 0xff) return 0;
    } else {
        raw = raw*256+b[4];
        if (raw == 0xffff) return 0;
        if (r->encoding == S16_BE && raw >= 0x8000) raw -= 0x10000;
    }
    double v = raw*r->numerator/(double)r->divisor+r->offset;
    if (v < (signal == RPM ? 0 : -40) ||
        v > (signal == RPM ? 9000 : signal == CLT ? 150 : 180)) return 0;
    *value = v;
    return 1;
}
