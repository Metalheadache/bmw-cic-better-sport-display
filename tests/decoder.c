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
static unsigned extra_jobs;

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
        int regular=0;
        for(unsigned k=0;k<p.count;++k){
            const N57Read *a=p.reads+k;
            if(a->job!=j)continue;
            double goal;
            if(a->signal<=N57_OIL){goal=a->signal?85:2000;regular=1;}
            else if(a->signal==N57_MAP)goal=1150;
            else if(a->signal==N57_BARO)goal=1000;
            else if(a->signal==N57_IAT)goal=30;
            else continue;
            memcpy(reply->bytes,a->prefix,a->prefix_size);
            unsigned raw=(unsigned)round((goal-a->add)/a->scale);
            for(unsigned b=0;b<a->width;++b)
                reply->bytes[a->offset+(a->little?b:a->width-1-b)]=raw>>(8*b);
            if(reply->size<a->offset+a->width)reply->size=a->offset+a->width;
        }
        if(reply->size && !strcmp(p.name,"MEVD1724") && !memcmp(reply->bytes,"\x62\x40\0",3))
            reply->size=31; /* complete Bosch UDS measurement block */
        if(reply->size){if(!regular)++extra_jobs;return 0;}
    }
    return 2;
}
static void profiles(void){
    fixture=answer;
    unsigned count=0, values=0, pressure=0, intake=0;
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
        extra_jobs=0;
        run(100);
        assert(!extra_jobs && !snap.item[BOOST].valid && !snap.item[IAT].valid);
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
        /* Run every mapping with optional reads enabled too. Keep IAT
           independent when the ECU has no measured pressure pair. */
        int map=0, baro=0, iat=0;
        for(unsigned n=0;n<p.count;n++){
            map|=p.reads[n].signal==N57_MAP;
            baro|=p.reads[n].signal==N57_BARO;
            iat|=p.reads[n].signal==N57_IAT;
        }
        live_turbo(1);run(150);
        assert(snap.item[BOOST].valid==(map && baro));
        assert(snap.item[PEAK_BOOST].valid==(map && baro));
        assert(snap.item[IAT].valid==iat);
        if(map && baro){
            assert(fabs(snap.item[BOOST].value-.15)<.01);
            assert(snap.item[PEAK_BOOST].value==snap.item[BOOST].value);
            ++pressure;
        }
        if(iat){
            assert(fabs(snap.item[IAT].value-30)<1.1);
            ++intake;
        }
        live_turbo(0);
    }
    printf("%u identity mappings and %u reading fixtures passed\n",count,values);
    printf("%u mappings with measured boost and %u with intake temperature passed\n",pressure,intake);
    assert(count==182 && values==460 && pressure==129 && intake==179);
    fixture=NULL;
}
static void expect(Signal id,double v){
    if (!snap.item[id].valid || fabs(snap.item[id].value-v)>=0.01) fprintf(stderr,"signal %d expected %g got %g (valid %d)\n",id,v,snap.item[id].value,snap.item[id].valid);
    assert(snap.item[id].valid && fabs(snap.item[id].value-v)<0.01);
}
/* Model the F11 report using an N47 UDS profile and the normal job loop.
   The connection stays open but the two preferred meter requests fail. */
static unsigned failures, alternatives, speed_reads, failure_reason;
static int reject_speed;
static int f11_answer(unsigned target,const CfwCarStep *s,unsigned n,CfwCarReply *r){
    const uint8_t *q=s[0].bytes;
    if(n==1 && s->size==3){
        if((target==0x12 && !memcmp(q,"\x22\xf4\x42",3)) ||
           (target==0x60 && !memcmp(q,"\x22\xd1\x0d",3))){
            ++failures;
            r->nrc=failure_reason;return -1;
        }
        if(target==0x63 && !memcmp(q,"\x22\x17\x0c",3)){
            *r=(CfwCarReply){.size=5,.bytes={0x62,0x17,0x0c,0x37,0x78}};
            ++alternatives;return 0;
        }
        if(target==0x60 && !memcmp(q,"\x22\x20\x10",3)){
            *r=(CfwCarReply){.size=5,.bytes={0x62,0x20,0x10,0x01,0x81}};
            ++alternatives;return 0;
        }
        if(target==0x12 && !memcmp(q,"\x22\xf4\x0d",3)){
            ++speed_reads;
            if(reject_speed){r->nrc=0x31;return 1;}
            *r=(CfwCarReply){.size=4,.bytes={0x62,0xf4,0x0d,67}};
            return 0;
        }
        assert(memcmp(q,"\x22\x5a\xb1",3));
    }
    assert(n!=3 || s[0].bytes[0]!=0x2c || s[0].bytes[1]!=0xf0);
    return answer(target,s,n,r);
}
static void f11_start(unsigned id,unsigned reason){
    fixture=f11_answer;
    identity=(N57Response){.size=6,.bytes={0x62,0xf1,0x50,id>>16,id>>8,id}};
    const EngineDef *e=engine_lookup(&identity,0x12);
    assert(e && !n57_profile_builtin(e->definition,&p));
    failures=alternatives=speed_reads=reject_speed=0;
    failure_reason=reason;
    live_visible(1);
}
static void f11(void){
    const uint8_t moving[]={0,0,0,231,0,0,0,50}, idle[]={0,0,0,231,0,0,0,0};
    const uint8_t range[]={0,0,0,236,0,0,1,154};
    now=0xfffffe00u;
    f11_start(0x0f17b4,CFW_CAR_MOST);
    for(unsigned i=0;i<60;++i){
        live_data(231,moving,8);
        if(!(i%5))live_data(236,range,8);
        if(!i){live_snapshot(&snap);assert(!snap.item[SPEED].valid);}
        run(50);expect(SPEED,50);expect(RANGE,410);
    }
    assert(failures==2 && alternatives>40 && speed_reads==0);
    expect(RPM,2000);expect(VOLT,14.2);expect(FUEL,38.5);
    assert(snap.item[OIL].valid && snap.item[CLT].valid);
    run(20);expect(SPEED,50);
    run(50);expect(SPEED,67);assert(speed_reads>0 && speed_reads<=5);
    /* A new HMI packet overrides an in-flight speed read. */
    unsigned count=speed_reads;
    for(unsigned i=0; i<50 && speed_reads==count; ++i){
        live_poll();
        if(job){
            pending=1;job(arg);pending=0;
            if(speed_reads!=count)live_data(231,idle,8);
            job=NULL;done(arg);
        }
        now+=20;
    }
    assert(speed_reads==count+1);
    run(50);expect(SPEED,0);assert(speed_reads==count+1);
    f11_start(0x0f17b4,CFW_CAR_MOST);
    reject_speed=1;
    run(1500);assert(!snap.item[SPEED].valid && speed_reads==1);
    expect(RPM,2000);expect(VOLT,14.2);expect(FUEL,38.5);
    reject_speed=0;
    run(150);expect(SPEED,67);
    const unsigned errors[]={CFW_CAR_NO_SERVICE,CFW_CAR_LOST,CFW_CAR_OPEN+1};
    for(unsigned i=0;i<sizeof errors/sizeof errors[0];++i){
        f11_start(0x0f17b4,errors[i]);run(600);
        assert(failures && !alternatives && !snap.item[VOLT].valid && !snap.item[FUEL].valid);
    }
    /* Same profile name, different family. Never infer N47 from D73N57E0. */
    f11_start(0x0f17b0,CFW_CAR_MOST);
    live_data(231,moving,8);run(200);
    assert(!snap.item[SPEED].valid && !speed_reads);
    fixture=NULL;
    puts("N47 request-specific meter fallback, tagged HMI, speed expiry and OBD backoff passed");
}
int main(void){
    f11();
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
