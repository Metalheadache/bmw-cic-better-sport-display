/* Supplemental mappings adapted from wangshihao0726-lang/bmw-cic-sport-data
 * src/core/telemetry.c and src/plugin/sd_core_main.c. See licenses/Sport-Data.txt. */
#include "supplement.h"
#include <string.h>

/* Versioned with the live profile table. Each rule is specific to an
   address, named decoder, KWP variant and index. Zero supplier means any
   populated supplier, subject to additional measurement proof. */
static const struct {
    const char *name;
    unsigned address, variant, index, supplier;
    ExtraRule rule;
} supplements[] = {
    {"MSS60",0x12,0x4a5a,0,0,MSS60_CONFIRM},
    {"MSV80",0x12,0x4d57,0,4,MSV80_PACKED},
    {"MSV80",0x12,0x3637,0,4,MSV80_PACKED}
};

ExtraRule sport_extra(const char *name, unsigned target, const CfwCarReply *id) {
    if (!name || !id || id->cached || id->nrc || (id->size!=31 && id->size!=60))
        return EXTRA_NONE;
    const uint8_t *b=id->bytes;
    if (b[0]!=0x5a || b[1]!=0x80 || !b[18] || b[18]==0xff) return EXTRA_NONE;
    for (unsigned i=0; i<sizeof supplements/sizeof *supplements; ++i) {
        if (target!=supplements[i].address || strcmp(name,supplements[i].name) ||
            b[12]*256u+b[13]!=supplements[i].variant ||
            b[10]*256u+b[11]!=supplements[i].index ||
            (supplements[i].supplier && b[18]!=supplements[i].supplier)) continue;
        if (supplements[i].rule==MSS60_CONFIRM) {
            if (id->size==31 && b[18]==0x56 && !memcmp(b+4,"\x07\x85\x43\x17",4))
                return MSS60_COOLANT;
            /* Only consider populated BCD part fields. Never export the ID. */
            unsigned nonzero=0;
            for (unsigned j=4; j<8; ++j) {
                if ((b[j]&15)>9 || b[j]>>4>9) return EXTRA_NONE;
                nonzero|=b[j];
            }
            if (!nonzero) return EXTRA_NONE;
        }
        return supplements[i].rule;
    }
    return EXTRA_NONE;
}

/* Standard single-value 22 F4 requests from Sport Data's vendor-independent
   set. Never substitute a manufacturer block when the identity is unknown. */
int sport_standard(Signal signal, double *value, ReadReport *report) {
    if (signal!=RPM && signal!=CLT && signal!=OIL) return 0;
    const uint8_t q[]={0x22,0xf4,signal==RPM ? 0x0c : signal==CLT ? 5 : 0x5c};
    const CfwCarStep step={q,sizeof q};
    CfwCarReply r={0};
    if (sport_query(0x12,&step,1,300,&r,report) || r.size!=(signal==RPM ? 5u : 4u) ||
        r.bytes[0]!=0x62 || r.bytes[1]!=q[1] || r.bytes[2]!=q[2]) return 0;
    double v;
    if (signal==RPM) {
        v=(r.bytes[3]*256u+r.bytes[4])/4.0;
        if (v>9000) return 0;
    } else {
        v=(int)r.bytes[3]-40;
        if (v>(signal==CLT ? 150 : 180)) return 0;
    }
    *value=v;
    return 1;
}

typedef struct {
    unsigned ecu;
    uint8_t request[3];
    unsigned offset, min, max, divisor;
} Meter;

int sport_aux(Signal signal, unsigned option, double *value, ReadReport *report) {
    static const Meter volts[] = {
        {0x60,{0x21,0x21},2,4,4,1000}, {0x12,{0x22,0xf4,0x42},3,5,5,1000},
        {0x63,{0x22,0x17,0x0c},3,5,5,1000}
    };
    static const Meter litres[] = {
        {0x60,{0x21,0x0a},8,10,512,128}, {0x60,{0x22,0xd1,0x0d},3,5,6,100},
        {0x60,{0x22,0x20,0x10},3,5,6,10}
    };
    CfwCarReply r = {0};
    if (signal == CLT) {
        static const uint8_t clear[] = {0x2c,0xf0,4};
        static const uint8_t define[] = {0x2c,0xf0,2,1,2,0x58,2,1};
        static const uint8_t read[] = {0x21,0xf0};
        const CfwCarStep steps[] = {{clear,3},{define,8},{read,2}};
        if (sport_query(0x12,steps,3,300,&r,report) || r.size != 4 ||
            memcmp(r.bytes,"\x61\xf0",2)) return 0;
        *value = (r.bytes[2]*256u+r.bytes[3])/10.0 - 273.2;
        return *value >= -40 && *value <= 150;
    }
    if (option >= 3 || (signal != VOLT && signal != FUEL)) return 0;
    const Meter *m = (signal == VOLT ? volts : litres) + option;
    unsigned size = m->request[0] == 0x21 ? 2 : 3;
    const CfwCarStep step = {m->request,size};
    if (sport_query(m->ecu,&step,1,250,&r,report) || r.size < m->min || r.size > m->max ||
        r.bytes[0] != m->request[0]+0x40 || memcmp(r.bytes+1,m->request+1,size-1)) return 0;
    *value = (r.bytes[m->offset]*256u+r.bytes[m->offset+1])/(double)m->divisor;
    return signal == VOLT ? *value >= 9 && *value <= 16.5 : *value <= 100;
}
