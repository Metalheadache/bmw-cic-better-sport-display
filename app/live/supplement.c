/* Supplemental mappings adapted from wangshihao0726-lang/bmw-cic-sport-data
 * src/core/telemetry.c and src/plugin/sd_core_main.c. See licenses/Sport-Data.txt. */
#include "supplement.h"
#include <string.h>

int sport_mss60(const CfwCarReply *id) {
    const unsigned char *b = id->bytes;
    return id->size == 31 && b[18] == 0x56 && b[0] == 0x5a && b[1] == 0x80 &&
           !memcmp(b+4,"\x07\x85\x43\x17",4) && !memcmp(b+10,"\0\0\x4a\x5a",4);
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
