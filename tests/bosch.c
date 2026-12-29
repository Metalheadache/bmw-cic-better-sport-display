/* Offline fixtures for the direct N20 alternatives. No vehicle transport. */
#include "live/bosch.h"
#include <assert.h>
#include <stdio.h>

static unsigned calls, expected;
static int status;
static CfwCarReply response;

int cfw_car_query(unsigned target, const CfwCarStep *steps, unsigned count,
                  uint32_t age, uint32_t timeout, CfwCarReply *out) {
    assert(target == 0x12 && count == 1 && !age && timeout && timeout <= 300);
    assert(steps && steps->size == 3 && steps->bytes[0] == 0x22);
    assert(steps->bytes[1]*256u+steps->bytes[2] == expected);
    ++calls;
    *out = response;
    return status;
}

static void identity(void) {
    CfwCarReply k = {.size=31,.bytes={0x5a,0x80,[11]=1,0x32,0x33,[18]=0x08}};
    CfwCarReply u = {.size=6,.bytes={0x62,0xf1,0x50,0x0f,0x18,0x10}};
    assert(bosch_n20("MEVD174K",0x12,&k) == BOSCH_MEVD174K);
    assert(bosch_n20("MEVD1724",0x12,&u) == BOSCH_MEVD1724);
    assert(!bosch_n20(NULL,0x12,&k) && !bosch_n20("MEVD1724",0x12,NULL));
    assert(!bosch_n20("MEVD174K",0x13,&k) && !bosch_n20("MEVD1724",0x13,&u));
    assert(!bosch_n20("MEVD1724",0x12,&k) && !bosch_n20("MEVD174K",0x12,&u));
    assert(!bosch_n20("MEVD172",0x12,&u) && !bosch_n20("MSV80",0x12,&k));
    u.size = 7;
    assert(!bosch_n20("MEVD1724",0x12,&u));
    u.size = 6; u.bytes[4] = 0x13; u.bytes[5] = 0xf0;
    assert(!bosch_n20("MEVD1724",0x12,&u)); /* N55 */
    k.size = 18;
    assert(!bosch_n20("MEVD174K",0x12,&k));
    k.size = 60; k.bytes[12] = 0x5a; k.bytes[13] = 0x4a; k.bytes[11] = 0x12;
    assert(bosch_n20("MEVD174K",0x12,&k) == BOSCH_MEVD174K);
    k.bytes[18] = 4;
    assert(!bosch_n20("MEVD174K",0x12,&k));
    k.bytes[18] = 8; k.bytes[11] = 0;
    assert(!bosch_n20("MEVD174K",0x12,&k));
    k.bytes[10] = k.bytes[11] = 0xff;
    assert(!bosch_n20("MEVD174K",0x12,&k));
    k.bytes[10] = 0; k.bytes[11] = 1; k.bytes[13] = 0x5a;
    assert(!bosch_n20("MEVD174K",0x12,&k));
}

static void check(BoschN20 ecu, Signal signal, unsigned option, int ok, double want) {
    unsigned prior = calls;
    double value = -9999;
    BoschDiag diag;
    assert(bosch_read(ecu,signal,option,&value,&diag) == ok);
    assert(calls == prior+1 && diag.did == expected && diag.rc == status);
    assert(diag.nrc == response.nrc && diag.size == response.size);
    assert(value == (ok ? want : -9999));
}

static void reads(BoschN20 ecu) {
    /* Bosch fixtures from Sport Data tests/test_core.c, with fractional
       degrees retained until presentation, as in the primary provider. */
    static const struct {
        Signal signal;
        unsigned option, did, size, raw, invalid;
        double want;
    } cases[] = {
        {RPM,0,0x4807,5,3000,36001,750},
        {RPM,1,0x5819,5,1500,0xfffe,750},
        {CLT,0,0x5805,4,143,10,59.25},
        {OIL,0,0x5822,4,150,241,90},
        {OIL,1,0x4408,5,890,1801,89},
        {OIL,1,0x4408,5,0xff83,0xfe6f,-12.5},
        {OIL,2,0x4402,5,184,305,90}
    };
    assert(bosch_count(ecu,RPM) == 2 && bosch_count(ecu,CLT) == 1);
    assert(bosch_count(ecu,OIL) == (ecu == BOSCH_MEVD174K ? 3u : 2u));
    assert(!bosch_count(ecu,VOLT) && !bosch_count(ecu,SPEED));
    for (unsigned i=0; i<sizeof cases/sizeof *cases; ++i) {
        Signal signal = cases[i].signal;
        unsigned option = cases[i].option, n = cases[i].size, raw = cases[i].raw;
        expected = cases[i].did;
        if (ecu == BOSCH_MEVD1724 && expected == 0x4402) continue;
        CfwCarReply good = {.size=n,.bytes={0x62,expected>>8,expected&255,
            n == 4 ? raw : raw>>8,raw&255}};
        response = good;
        check(ecu,signal,option,1,cases[i].want);
        response.size = n-1;
        check(ecu,signal,option,0,0);
        response.size = n+1;
        check(ecu,signal,option,0,0);
        for (unsigned j=0; j<3; ++j) {
            response = good; response.bytes[j] ^= 1;
            check(ecu,signal,option,0,0);
        }
        response = good; response.bytes[3] = response.bytes[4] = 0xff;
        check(ecu,signal,option,0,0);
        raw = cases[i].invalid;
        response.bytes[3] = n == 4 ? raw : raw>>8;
        response.bytes[4] = raw&255;
        check(ecu,signal,option,0,0);
        response = good; response.cached = 1;
        check(ecu,signal,option,0,0);
        response = good; response.nrc = 0x31;
        check(ecu,signal,option,0,0);
        status = 1;
        check(ecu,signal,option,0,0);
        response = good; status = 2;
        check(ecu,signal,option,0,0);
        status = -1;
        check(ecu,signal,option,0,0);
        status = 0;
    }
}

int main(void) {
    BoschDiag d;
    double v = -9999;
    identity();
    assert(!bosch_read(BOSCH_NONE,RPM,0,&v,&d) && d.rc == -2);
    assert(!bosch_read(BOSCH_MEVD174K,CLT,0,NULL,&d) && d.rc == -2);
    assert(!bosch_read(BOSCH_MEVD1724,OIL,2,&v,NULL));
    assert(!bosch_read(BOSCH_MEVD174K,FUEL,0,&v,NULL));
    assert(!calls && v == -9999);
    reads(BOSCH_MEVD174K);
    reads(BOSCH_MEVD1724);
    puts("Bosch N20 direct read fixtures passed");
    return 0;
}
