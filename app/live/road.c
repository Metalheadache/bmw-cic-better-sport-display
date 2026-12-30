#include "road.h"
#include <string.h>
int n57_place_speed(const unsigned char *, unsigned, double *);

/* CIC model 231. The tagged unsigned integer matches the speed_value
   format and real_parcels fixture in cic-xdrive (0a4e4a3). Only use it
   for an identified N47. E84 still requires a separate moving speed. */
RoadMode road_event(const uint8_t *b, unsigned n, double *kmh) {
    if (!b || n<2 || n>128 || n%2) return ROAD_INVALID;
    if (n>=4 && !memcmp(b,"\0\0\0\xe7",4)) {
        if (n!=8 || !memcmp(b+4,"\xff\xff\xff\xff",4)) return ROAD_INVALID;
        unsigned v=0;
        for (unsigned i=4;i<8;++i) v=v*256u+b[i];
        if (v>400) return ROAD_QUERY;
        *kmh=v;
        return v ? ROAD_TAGGED : ROAD_PARKED;
    }
    if (b[0]==0 && (b[1]==4 || b[1]==0)) {
        if (n!=6) return ROAD_INVALID;
        unsigned v = 0;
        for (unsigned i=2; i<n; ++i) v = v*256u+b[i];
        if (v>400) return ROAD_INVALID;
        *kmh = v;
        return ROAD_LEGACY;
    }
    /* Keep Live Monitor's text decoding for strings only. In particular,
       do not search unrelated binary packets for printable fragments. */
    if (!((b[0]==0 && (b[1]==9 || (b[1]>='0' && b[1]<='9'))) ||
          (b[1]==0 && b[0]>='0' && b[0]<='9'))) return ROAD_INVALID;
    return !n57_place_speed(b,n,kmh) ? ROAD_LEGACY : ROAD_INVALID;
}

/* Stock CFW forwards the entire parcel, including any model ID.
   Sport Data's on_data_tankrange accepts a 16- or 32-bit km payload
   after the envelope. Never scan the payload for a plausible distance. */
int range_event(const uint8_t *b, unsigned n, unsigned *km) {
    if (!b || !km || (n!=4 && n!=6 && n!=8)) return 0;
    int tagged = n>=6 && !memcmp(b,"\0\0\0\xec",4);
    if (!tagged && (n==8 || b[0] || (b[1]!=0 && b[1]!=4))) return 0;
    unsigned v=0;
    for (unsigned i=tagged?4:2; i<n; ++i) v=v*256u+b[i];
    if (v>(tagged ? 2000u : 3000u)) return 0;
    *km=v;
    return 1;
}

/* 22 F4 0D as in Sport Data telemetry.c. MEVD174K IVKMH (5AB1)
   is an unsigned word in 1/128 km/h, read directly or via the same
   single-value KWP block layout as Live Monitor. One CFW job per try.
   Only a confirmed E84-type Bosch profile can use the two IVKMH reads. */
int road_read(unsigned method, double *kmh, ReadReport *report) {
    static const uint8_t obd[]={0x22,0xf4,0x0d}, ivkmh[]={0x22,0x5a,0xb1};
    static const uint8_t clear[]={0x2c,0xf0,4}, define[]={0x2c,0xf0,2,1,2,0x5a,0xb1,1};
    static const uint8_t read[]={0x21,0xf0};
    static const CfwCarStep seq[]={{obd,3},{ivkmh,3},{clear,3},{define,8},{read,2}};
    CfwCarReply reply={0};
    if (method>=ROAD_METHODS ||
        sport_query(0x12,seq+method,method==2 ? 3 : 1,180,&reply,report)) return 0;
    const uint8_t *b=reply.bytes;
    if (method==0) {
        if (reply.size!=4 || memcmp(b,"\x62\xf4\x0d",3) || b[3]==0xff) return 0;
        *kmh=b[3];
    } else {
        unsigned pos=method==1 ? 3 : 2;
        if (reply.size!=pos+2 || memcmp(b,method==1 ? "\x62\x5a\xb1" : "\x61\xf0",pos)) return 0;
        unsigned v=b[pos]*256u+b[pos+1];
        if (v>400u*128u) return 0;
        *kmh=v/128.;
    }
    return 1;
}
