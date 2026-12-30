/* Host fixtures. No vehicle transport, recorded identifiers or real measurements. */
#include <cicfw/app.h>
#include <assert.h>
#include <string.h>
static CfwJobFn job, done, queued, queued_done;
static void *queued_arg;
static int reject_job;
static void *arg;
static unsigned now, calls, pending, slots[256];
static int car, fault, route_error;
static unsigned route_calls, id_calls, aux_calls, discovery_calls;
static int (*group_fixture)(unsigned, CfwCarIdent *);
int cfw_car_identify_all(unsigned target,const CfwCarStep *step,CfwCarIdent *out,
                         unsigned max,uint32_t response_ms,uint32_t idle_ms){
    assert(pending && max==CFW_CAR_IDENT_MAX && response_ms<=500 && idle_ms<=150);
    assert((target==0xef && step->size==2 && !memcmp(step->bytes,"\x1a\x80",2)) ||
           (target==0xdf && step->size==3 && !memcmp(step->bytes,"\x22\xf1\x50",3)));
    ++discovery_calls;
    return group_fixture ? group_fixture(target,out) : 0;
}
static const char *route_note="secret; FA reply=40; private";
int cfw_car_ready(CfwCarReply *r){
    assert(pending);
    ++route_calls;
    const char *note=route_note;
    r->size=(unsigned)strlen(note);
    memcpy(r->bytes,note,r->size);
    r->nrc=route_error;
    return route_error ? -1 : 0;
}
static int (*fixture)(unsigned,const CfwCarStep *,unsigned,CfwCarReply *);
uint32_t cfw_time_ms(void){return now;}
int cfw_job(CfwJobFn a,CfwJobFn b,void *c){
    if(reject_job)return -1;
    if(job){
        assert(!queued);queued=a;queued_done=b;queued_arg=c;
    }else{job=a;done=b;arg=c;}
    return 0;
}
int cfw_job_cancelled(void){return 0;}
static void deliver_one(void){
    CfwJobFn callback=done;
    void *data=arg;
    job=queued;done=queued_done;arg=queued_arg;
    queued=NULL;queued_done=NULL;queued_arg=NULL;
    callback(data);
}
static void finish_one(void){
    if(!job)return;
    pending=1;job(arg);pending=0;
    deliver_one();
}
static void finish(void){
    while(job)finish_one();
}
int cfw_car_query(unsigned target,const CfwCarStep *s,unsigned n,uint32_t age,uint32_t timeout,CfwCarReply *r){
    assert(pending && n>=1 && n<=3 && !age && timeout<=500);
    ++calls;
    if(s[0].bytes[0]==0x1a || (s[0].size==3 && !memcmp(s[0].bytes,"\x22\xf1\x50",3))) ++id_calls;
    if(target==0x60 || target==0x63 || (s[0].size==3 && !memcmp(s[0].bytes,"\x22\xf4\x42",3))) ++aux_calls;
    if(fault==1)return 2;
    if(fault==2){r->size=513;return 0;}
    if(fault==3){r->size=2;r->bytes[0]=0x7f;return 0;}
    if(fault==4){r->nrc=0x31;return 1;}
    memset(r,0,sizeof *r);
    const uint8_t *b=s[n-1].bytes;
    for(unsigned i=0;i<n;++i){
        unsigned sid=s[i].bytes[0];
        assert(sid==0x1a || sid==0x21 || sid==0x22 || sid==0x2c);
    }
    if(fixture)return fixture(target,s,n,r);
    if(target==0x12 && car==2 && s[n-1].size==3){
        if(!memcmp(b,"\x22\xf1\x50",3)){
            memcpy(r->bytes,"\x62\xf1\x50\x0f\x13\xf0",6);r->size=6;return 0;
        }
        if(!memcmp(b,"\x22\x40\x00",3)){
            memcpy(r->bytes,"\x62\x40\x00",3);
            r->bytes[13]=0x30;r->bytes[14]=0x70;r->bytes[22]=180;r->size=32;return 0;
        }
    }
    if(target==0x12 && car!=2 && car!=3){
        if(!memcmp(b,"\x1a\x80",2)){
            memcpy(r->bytes,"\x5a\x80\0\0\x07\x85\x43\x17",8);
            r->bytes[12]=0x4a;r->bytes[13]=0x5a;r->bytes[18]=car?0:0x56;r->size=31;return 0;
        }
        if(!memcmp(b,"\x21\xf0",2)){
            assert(n==3 && s[0].size==3 && s[1].size==8);
            assert(!memcmp(s[0].bytes,"\x2c\xf0\x04",3));
            assert(!memcmp(s[1].bytes,"\x2c\xf0\x02\x01\x02\x58",6));
            unsigned key=s[1].bytes[6];
            assert(key==0 || key==2 || key==28);
            unsigned raw=key==0?6270:key==2?3622:3752;
            ++slots[key];
            r->bytes[0]=0x61;r->bytes[1]=0xf0;r->bytes[2]=raw>>8;r->bytes[3]=raw;r->size=4;return 0;
        }
    }
    if(target==0x60 && b[0]==0x21){
        if(b[1]==0x21){memcpy(r->bytes,"\x61\x21\x37\x78",4);r->size=4;return 0;}
        if(b[1]==10){r->bytes[0]=0x61;r->bytes[1]=10;r->bytes[8]=19;r->bytes[9]=64;r->size=10;return 0;}
    }
    return 2;
}
