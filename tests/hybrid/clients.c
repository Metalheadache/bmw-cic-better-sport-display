/* A second app on the shared stock CFW diagnostics service. Exercise dynamic
 * block ownership and cache sharing before the foreground app starts. */
#include <assert.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>
#include <cicfw/diagc.h>

static const unsigned char clear_block[] = {0x2c,0xf0,4};
static const unsigned char read_block[] = {0x21,0xf0};
static CicFwDiagStep read_f0 = {read_block,sizeof read_block};

static void connect_client(CicFwDiagClient *c,unsigned port,int bg) {
    CicFwDiagReply reply;
    cicfw_diagc_init(c);
    c->path=NULL;
    c->port=port;
    c->limit_ms=30000;
    c->background=bg;
    assert(!cicfw_diagc_ready(c,&reply));
}

static void block(CicFwDiagClient *c,unsigned char word,unsigned expected) {
    CicFwDiagReply reply;
    unsigned char define[]={0x2c,0xf0,2,1,2,0x58,word,1};
    CicFwDiagStep steps[]={{clear_block,sizeof clear_block},{define,sizeof define},read_f0};
    assert(!cicfw_diagc_query(c,0x12,steps,3,0,950,&reply));
    assert(reply.size==4 && !reply.cached && !memcmp(reply.bytes,"\x61\xf0",2));
    assert(reply.bytes[2]*256u+reply.bytes[3]==expected);
}

static void denied(CicFwDiagClient *c) {
    CicFwDiagReply reply;
    assert(cicfw_diagc_query(c,0x12,&read_f0,1,0,950,&reply)==1 && reply.nrc==0x31);
}

int main(int argc,char **argv) {
    CicFwDiagClient a,b;
    CicFwDiagReply reply;
    const unsigned char voltage[]={0x21,0x21};
    CicFwDiagStep request={voltage,sizeof voltage};
    assert(argc==3 && atoi(argv[1])>1024 && atoi(argv[1])<=65535);
    unsigned port=atoi(argv[1]),duration=atoi(argv[2]);
    connect_client(&a,port,0);
    connect_client(&b,port,1);
    block(&a,0x1c,3682);
    denied(&b);
    block(&b,0x03,138);
    denied(&a);
    assert(!cicfw_diagc_query(&a,0x60,&request,1,0,950,&reply) && !reply.cached);
    assert(!cicfw_diagc_query(&b,0x60,&request,1,5000,950,&reply) && reply.cached);
    assert(reply.size==4 && !memcmp(reply.bytes,"\x61\x21\x38\xba",4));
    cicfw_diagc_close(&a);
    puts("ready");
    fflush(stdout);
    unsigned count=0,start=cicfw_clock_ms();
    while (cicfw_clock_ms()-start<duration) {
        block(&b,0x03,138);
        ++count;
        usleep(140000);
    }
    cicfw_diagc_close(&b);
    printf("%u\n",count);
    return 0;
}
