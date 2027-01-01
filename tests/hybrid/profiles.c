/* Host-only regression. The other end of the client is a real cfwdiagd.
 * Supply representative values for every profile channel used by Sport Display.
 * EDME82 only has pedal position, so exercise its one job as a negative control. */
#include <assert.h>
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <cicfw/diagc.h>
#include "live/n57/diag.h"
#include "live/engine.h"

static const double wanted[N57_SIGNALS] = {
    [N57_RPM]=2000,[N57_COOLANT]=85,[N57_OIL]=95,[N57_MAP]=1150,
    [N57_BARO]=1000,[N57_IAT]=30,[N57_BATTERY]=13.8
};
static double goal(const N57Profile *p,const N57Read *r) {
    if (r->signal==N57_PEDAL && !strcmp(p->name,"EDME82")) return 25;
    return wanted[r->signal];
}
static void hex(const unsigned char *p,unsigned n) {
    for (unsigned i=0;i<n;i++) printf("%02x",p[i]);
}
static void identity(const EngineDef *e) {
    unsigned char b[31]={0x5a,0x80};
    if (!e->kwp) {printf("62f150%06x",e->diag);return;}
    b[10]=e->diag>>8;b[11]=e->diag;
    /* For any-variant profiles, supply a non-reserved synthetic variant. */
    const char *variant=strcmp(e->variant,"*") ? e->variant : "AABB";
    assert(n57_hex(variant,b+12,4)>0);
    if (!strcmp(e->name,"MSS60")) {
        memcpy(b+4,"\x07\x85\x43\x17",4);
        b[18]=0x56;
    }
    hex(b,sizeof b);
}
static int include(const N57Profile *p,unsigned job) {
    for (unsigned i=0;i<p->count;i++)
        if (p->reads[i].job==job && goal(p,p->reads+i)) return 1;
    return 0;
}
static void emit_job(const N57Profile *p,unsigned j) {
    const N57Job *job=p->jobs+j;
    unsigned char reply[N57_DIAG_BYTES]={0};
    unsigned len=job->read.prefix_size;
    memcpy(reply,job->read.prefix,len);
    for (unsigned i=0;i<p->count;i++) {
        const N57Read *r=p->reads+i;
        if (r->job!=j) continue;
        if (len<r->offset+r->width) len=r->offset+r->width;
        double v=goal(p,r);
        if (!v) continue;
        unsigned raw=(unsigned)llround((v-r->add)/r->scale);
        for (unsigned k=0;k<r->width;k++)
            reply[r->offset+(r->little?k:r->width-k-1)]=raw>>(8*k);
    }
    putchar(' ');
    for (unsigned i=0;i<job->step_count;i++) {
        hex(job->steps[i].request,job->steps[i].size);
        putchar(',');
    }
    hex(job->read.request,job->read.size);
    putchar('=');
    hex(reply,len);
}
static void query(CicFwDiagClient *c,unsigned target,CicFwDiagStep *s,unsigned n,
                  CicFwDiagReply *reply) {
    int rc=cicfw_diagc_query(c,target,s,n,0,950,reply);
    if (rc || reply->cached) {
        fprintf(stderr,"target=%02x count=%u service=%02x result=%d nrc=%02x cached=%u\n",
                target,n,s[0].bytes[0],rc,reply->nrc,reply->cached);
        exit(1);
    }
}
static void exercise(unsigned port,const EngineDef *e) {
    CicFwDiagClient c;
    CicFwDiagReply reply;
    cicfw_diagc_init(&c);
    c.path=NULL;c.port=port;c.limit_ms=30000;
    assert(!cicfw_diagc_ready(&c,&reply));
    const unsigned char kwp[]={0x1a,0x80},uds[]={0x22,0xf1,0x50};
    CicFwDiagStep id={e->kwp?kwp:uds,e->kwp?2u:3u};
    query(&c,e->address,&id,1,&reply);
    N57Response id_reply={.size=reply.size};
    memcpy(id_reply.bytes,reply.bytes,reply.size);
    const EngineDef *found=engine_lookup(&id_reply,e->address);
    assert(found && found->diag==e->diag && !strcmp(found->name,e->name));
    assert(!engine_used_fallback(found,&id_reply));
    N57Profile p;
    assert(!n57_profile_builtin(found->definition,&p) && p.target==e->address);
    unsigned jobs=0,values=0;
    for (unsigned j=0;j<p.job_count;j++) {
        if (!include(&p,j)) continue;
        const N57Job *job=p.jobs+j;
        CicFwDiagStep steps[CICFW_DIAGC_STEPS];
        assert(job->step_count<CICFW_DIAGC_STEPS);
        for (unsigned k=0;k<=job->step_count;k++) {
            const N57Step *s=k<job->step_count?job->steps+k:&job->read;
            steps[k]=(CicFwDiagStep){s->request,s->size};
        }
        query(&c,p.target,steps,job->step_count+1,&reply);
        ++jobs;
        for (unsigned i=0;i<p.count;i++) {
            const N57Read *r=p.reads+i;
            if (r->job!=j || !goal(&p,r)) continue;
            double value;
            assert(!n57_decode(r,reply.bytes,reply.size,&value));
            assert(fabs(value-goal(&p,r))<=fabs(r->scale)*.51+.001);
            ++values;
        }
    }
    assert(values && jobs);
    printf("%u %u\n",jobs,values);
    cicfw_diagc_close(&c);
}
int main(int argc,char **argv) {
    const unsigned count=sizeof engines/sizeof *engines;
    if (argc==1) {
        for (unsigned k=0;k<count;k++) {
            const EngineDef *e=engines+k;
            N57Profile p;
            assert(!n57_profile_builtin(e->definition,&p));
            printf("%u %s %02x ",k,e->name,e->address);
            identity(e);
            for (unsigned j=0;j<p.job_count;j++) if (include(&p,j)) emit_job(&p,j);
            puts("");
        }
    } else {
        assert(argc==3 && atoi(argv[1])>1024 && atoi(argv[1])<=65535);
        assert(atoi(argv[2])>=0 && (unsigned)atoi(argv[2])<count);
        exercise(atoi(argv[1]),engines+atoi(argv[2]));
    }
    return 0;
}
