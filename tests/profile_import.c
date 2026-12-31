/* This test also runs against a staged import, before any app files change.
 * It uses the host compiler and requires neither CFW nor a vehicle. */
#include <assert.h>
#include <math.h>
#include <stdio.h>
#include <string.h>
#include "live/n57/diag.h"
#include "live/engine.h"

static N57Profile profile;

static const N57Read *reading(unsigned signal) {
    for (unsigned i=0; i<profile.count; ++i)
        if (profile.reads[i].signal==signal) return profile.reads+i;
    return NULL;
}

static void identity(const EngineDef *e) {
    N57Response id={0};
    if (e->kwp) {
        id.size=16;
        id.bytes[0]=0x5a;
        id.bytes[1]=0x80;
        id.bytes[10]=e->diag>>8;
        id.bytes[11]=e->diag;
        if (strcmp(e->variant,"*")) assert(n57_hex(e->variant,id.bytes+12,4)>0);
    } else {
        id.size=6;
        memcpy(id.bytes,"\x62\xf1\x50",3);
        id.bytes[3]=e->diag>>16;
        id.bytes[4]=e->diag>>8;
        id.bytes[5]=e->diag;
    }
    const EngineDef *found=engine_lookup(&id,e->address);
    assert(found && !strcmp(found->name,e->name) && !engine_used_fallback(found,&id));
}

static void voltage(const N57Read *r) {
    uint8_t bytes[N57_DIAG_BYTES]={0};
    unsigned end=r->offset+r->width;
    assert((r->width==1 || r->width==2) && !r->little && end<=sizeof bytes);
    memcpy(bytes,r->prefix,r->prefix_size);
    unsigned raw=(unsigned)round((14.2-r->add)/r->scale);
    for (unsigned i=0; i<r->width; ++i) bytes[end-1-i]=raw>>(i*8);
    double v;
    assert(!n57_decode(r,bytes,end,&v) && fabs(v-14.2)<=fabs(r->scale)/2+1e-6);
    assert(n57_decode(r,bytes,end-1,&v));
    bytes[0]^=1;
    assert(n57_decode(r,bytes,end,&v));
}

static void diesel_oil(const N57Read *r) {
    /* Cluster oil temperature definitions in DDE 6/7, KWP and UDS. */
    static const uint8_t dde6[]={0x6c,0x10,0x05,0xdc};
    static const uint8_t dde7[]={0x6c,0x10,0x88,0xb8};
    static const uint8_t uds[]={0x62,0x42,0x8e,0x88,0xb8};
    double v;
    if (r->size==3 && !memcmp(r->request,"\x22\x42\x8e",3)) {
        assert(!n57_decode(r,uds,sizeof uds,&v) && fabs(v-89.595)<0.001);
    } else if (r->size==4 && !memcmp(r->request,"\x2c\x10\x01\xba",4)) {
        assert(!n57_decode(r,dde7,sizeof dde7,&v) && fabs(v-89.595)<0.001);
    } else {
        assert(r->size==4 && !memcmp(r->request,"\x2c\x10\x00\xfd",4));
        assert(!n57_decode(r,dde6,sizeof dde6,&v) && fabs(v-90)<0.001);
    }
}

static void inventory(void) {
    unsigned total=0, primary=0, usable=0, voltage_ids=0, single=0, block=0, diesel=0;
    for (unsigned i=0; i<sizeof engines/sizeof engines[0]; ++i) {
        const EngineDef *e=engines+i;
        identity(e);
        assert(!n57_profile_builtin(e->definition,&profile));
        assert(profile.verified && profile.target==e->address && !strcmp(profile.name,e->name));
        assert(profile.version==(e->kwp?3:2) && profile.tester==(e->kwp?0xf7:0xf4));
        const N57Read *v=reading(N57_BATTERY);
        if (v) ++voltage_ids;
        unsigned j=0;
        while (j<i && strcmp(engines[j].name,e->name)) ++j;
        if (j!=i) continue;
        ++total;
        if (e->address==0x12) ++primary;
        if (reading(N57_RPM) || reading(N57_COOLANT) || reading(N57_OIL)) ++usable;
        if (e->diesel && reading(N57_OIL)) {
            diesel_oil(reading(N57_OIL));
            ++diesel;
        }
        if (!v) {
            assert(!strcmp(e->name,"EDME82"));
            continue;
        }
        voltage(v);
        unsigned steps=profile.jobs[v->job].step_count;
        assert(steps==0 || steps==2);
        if (steps) ++block; else ++single;
    }
    assert(total==85 && primary==77 && usable==84 && diesel==23);
    assert(voltage_ids==181 && single==50 && block==34);
}

static void examples(void) {
    /* Independent byte fixtures for the revised engine jobs. */
    double value;
    assert(!n57_profile_builtin(ef_MSS60,&profile));
    const N57Read *r=reading(N57_BATTERY);
    assert(r && !memcmp(profile.jobs[r->job].steps[1].request,"\x2c\xf0\x02\x01\x02\x58\x03\x01",8));
    const uint8_t volts[]={0x61,0xf0,0,142};
    assert(!n57_decode(r,volts,sizeof volts,&value) && fabs(value-14.2)<0.001);
    assert(!n57_profile_builtin(ef_MSD87,&profile));
    r=reading(N57_MAP);
    assert(r && !memcmp(profile.jobs[r->job].steps[1].request,"\x2c\x01\xf3\x03\x42\x02\x01\x02",8));
}

static void masks(void) {
    assert(N57_BATTERY==36 && N57_SIGNALS<=sizeof(N57Mask)*8);
    assert((N57_READ_MASK & N57_BIT(N57_BATTERY)) && !(N57_EXPORT_MASK & N57_BIT(N57_BATTERY)));
    /* UDS allows multiple values per job. Only the duplicate-signal check
       should prevent a second voltage definition on this job. */
    const char *invalid[]={"value 36 0 3 2 0 0 1 0\n", "value 37 0 3 2 0 0 1 0\n",
                           "value 32 0 3 2 0 0 1 0\n"};
    char text[sizeof ef_MSD87+64];
    for (unsigned i=0; i<sizeof invalid/sizeof invalid[0]; ++i) {
        snprintf(text,sizeof text,"%s%s",ef_MSD87,invalid[i]);
        assert(n57_profile_builtin(text,&profile));
        assert(!profile.verified && !profile.count && !profile.job_count);
    }
}

int main(void) {
    inventory();
    examples();
    masks();
    puts("85 controller profiles, 181 voltage mappings, 23 diesel oil profiles, MSD87 MAP and 64-bit signal guards passed");
    return 0;
}
