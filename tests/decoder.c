#include "bus.h"
#include <stdio.h>
#include <math.h>
#include "live/provider.h"
#include "live/n57/diag.h"
#include "live/engine.h"

void cfw_log(const char *fmt,...){(void)fmt;}

static Snapshot snap;
static void run(unsigned times){
    while(times--){live_snapshot(&snap);live_poll();finish();now+=20;}
}

static N57Profile p;
static N57Response identity;

/* Route each synthetic ID through the real scheduler. Answer only the
   exact request and setup sequence in that identity's compiled profile. */
static int match_step(const CfwCarStep *step, const N57Step *spec){
    return step->size==spec->size && !memcmp(step->bytes,spec->request,step->size);
}
static int answer(unsigned target,const CfwCarStep *s,unsigned n,CfwCarReply *reply){
    if(target!=p.target)return 2;
    if((p.version==3 && s[0].size==2 && !memcmp(s[0].bytes,"\x1a\x80",2)) ||
       (p.version==2 && s[0].size==3 && !memcmp(s[0].bytes,"\x22\xf1\x50",3))){
        reply->size=identity.size;
        memcpy(reply->bytes,identity.bytes,identity.size);
        return 0;
    }
    for(unsigned j=0;j<p.job_count;++j){
        const N57Job *spec=p.jobs+j;
        if(n!=spec->step_count+1 || !match_step(s+n-1,&spec->read))continue;
        unsigned i=0;
        while(i<n-1 && match_step(s+i,spec->steps+i))++i;
        if(i<n-1)continue;
        for(unsigned k=0;k<p.count;++k){
            const N57Read *a=p.reads+k;
            if(a->job!=j || a->signal>N57_OIL)continue;
            memcpy(reply->bytes,a->prefix,a->prefix_size);
            unsigned raw=(unsigned)round(((a->signal?85:2000)-a->add)/a->scale);
            for(unsigned b=0;b<a->width;++b)
                reply->bytes[a->offset+(a->little?b:a->width-1-b)]=raw>>(8*b);
            if(reply->size<a->offset+a->width)reply->size=a->offset+a->width;
        }
        if(reply->size && !strcmp(p.name,"MEVD1724") && !memcmp(reply->bytes,"\x62\x40\0",3))
            reply->size=31; /* complete Bosch UDS measurement block */
        if(reply->size)return 0;
    }
    return 2;
}
static void profiles(void){
    fixture=answer;
    unsigned count=0, values=0;
    for(unsigned i=0;i<sizeof engines/sizeof engines[0];++i){
        const EngineDef *e=engines+i;
        N57Response r={0};
        if(e->kwp){
            r.size=16;r.bytes[0]=0x5a;r.bytes[1]=0x80;
            r.bytes[10]=e->diag>>8;r.bytes[11]=e->diag;
            if(strcmp(e->variant,"*"))assert(n57_hex(e->variant,r.bytes+12,4)>0);
        }else{
            memcpy(r.bytes,"\x62\xf1\x50",3);r.size=6;
            r.bytes[3]=e->diag>>16;r.bytes[4]=e->diag>>8;r.bytes[5]=e->diag;
        }
        const EngineDef *found=engine_lookup(&r,e->address);
        assert(found && !strcmp(found->name,e->name));
        assert(!engine_lookup(&r,0x60));
        assert(!n57_profile_builtin(e->definition,&p));
        assert(p.verified && p.target==e->address && !strcmp(p.name,e->name));
        assert(p.version==(e->kwp?3:2));
        ++count;
        identity=r;
        live_visible(1);
        run(100);
        if(!strcmp(e->name,"EDME82"))assert(!snap.item[RPM].valid);
        static const Signal channels[]={RPM,CLT,OIL};
        for(unsigned n=0;n<p.count;n++){
            N57Read *a=p.reads+n;
            if(a->signal>N57_OIL)continue;
            uint8_t data[512]={0};
            assert(a->offset>=a->prefix_size && a->offset+a->width<=sizeof data);
            memcpy(data,a->prefix,a->prefix_size);
            unsigned x=(unsigned)round(((a->signal?85:2000)-a->add)/a->scale);
            for(unsigned k=0;k<a->width;k++)
                data[a->offset+(a->little?k:a->width-1-k)]=x>>(8*k);
            double v;
            assert(!n57_decode(a,data,a->offset+a->width,&v));
            assert(fabs(v-(a->signal?85:2000))<=fabs(a->scale)+0.01);
            assert(n57_decode(a,data,a->offset+a->width-1,&v));
            data[0]^=1;assert(n57_decode(a,data,sizeof data,&v));
            Sample got=snap.item[channels[a->signal]];
            if(!got.valid)fprintf(stderr,"Missing %u from %s\n",a->signal,e->name);
            assert(got.valid && fabs(got.value-v)<0.01);
            ++values;
        }
    }
    printf("%u identity mappings and %u reading fixtures passed\n",count,values);
    assert(count==182 && values==460);
    fixture=NULL;
}
static void expect(Signal id,double v){
    if (!snap.item[id].valid || fabs(snap.item[id].value-v)>=0.01) fprintf(stderr,"signal %d expected %g got %g (valid %d)\n",id,v,snap.item[id].value,snap.item[id].valid);
    assert(snap.item[id].valid && fabs(snap.item[id].value-v)<0.01);
}
int main(void){
    profiles();
    now=0xffffff00u;live_visible(1);run(35);
    expect(RPM,6270);expect(OIL,102);expect(CLT,89);expect(VOLT,14.2);expect(FUEL,38.5);
    assert(!snap.item[GEAR].valid && slots[0]>4);
    live_data(231,(const unsigned char *)"\0\0\0\0\0\x7c",6);
    live_data(236,(const unsigned char *)"\0\0\x01\x9a",4);
    run(1);expect(SPEED,124);expect(RANGE,410);
    live_data(231,(const unsigned char *)"\0\4\0\0\0\x34",6);
    run(1);expect(SPEED,52);
    fault=1;run(45);assert(!snap.item[RPM].valid && !snap.item[SPEED].valid);
    run(500);assert(!snap.item[OIL].valid && !snap.item[RANGE].valid);
    live_visible(0);unsigned before=calls;run(40);assert(before==calls);
    fault=0;car=1;live_visible(1);run(80);expect(OIL,102);assert(!snap.item[CLT].valid);
    live_visible(1);live_snapshot(&snap);live_poll();finish();live_snapshot(&snap);live_poll();assert(job);
    live_visible(0);live_visible(1);finish();car=2;run(1);assert(!snap.item[RPM].valid);
    run(70);expect(RPM,3100);expect(CLT,87);
    car=3;
    for(fault=0;fault<=4;fault++){
        live_visible(1);before=calls;id_calls=aux_calls=0;run(300);
        assert(id_calls<=12 && aux_calls<=7 && calls-before==id_calls+aux_calls);
        assert(!snap.item[RPM].valid && !snap.item[OIL].valid);
    }
    puts("MSS60, MEVD172, cancellation, expiry, wrap, failures and retry passed");
}
