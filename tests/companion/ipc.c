/* Substitute only the QNX message channel with a private loopback peer. */
#include <arpa/inet.h>
#include <poll.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>
#include <signal.h>
#include <assert.h>
static int channel=-1, timeout_ms;
int name_open(const char *name,int flags) {
    assert(!flags && !timeout_ms);
    if(!strcmp(name,"mtp03-in")) { assert(channel>=0); return 31; }
    assert(!strcmp(name,"mtp03-out") && channel<0);
    if(getenv("MOCK_STALL")) sleep(30);
    if(atoi(getenv("MOCK_MTP"))==0) return -1;
    signal(SIGPIPE,SIG_IGN);
    struct sockaddr_in addr={0};
    addr.sin_family=AF_INET;
    addr.sin_port=htons(atoi(getenv("MOCK_MTP")));
    addr.sin_addr.s_addr=htonl(INADDR_LOOPBACK);
    channel=socket(AF_INET,SOCK_STREAM,0);
    assert(channel>=0);
    if(connect(channel,(void*)&addr,sizeof addr)) {
        close(channel);
        channel=-1;
        return -1;
    }
    return 30;
}
int name_close(int fd) {
    if(fd==30) { close(channel); channel=-1; }
    else assert(fd==31);
    return 0;
}
int TimerTimeout(int id,int flags,const void *ev,const unsigned long long *ns,
                 unsigned long long *old) {
    assert(id==2 && flags==0x50 && !ev && !old && !timeout_ms);
    timeout_ms=*ns/1000000;
    assert(timeout_ms>0 && timeout_ms<=2500);
    return 0;
}
int MsgSend_r(int fd,const void *req,unsigned size,void *reply,unsigned cap) {
    int ms=timeout_ms;
    assert(ms);
    timeout_ms=0;
    if(fd==31) {
        assert(cap==sizeof size);
        if(send(channel,req,size,0)!=size) return -1;
        memcpy(reply,&size,cap);
        return 0;
    }
    assert(fd==30 && size==sizeof cap);
    struct pollfd p={channel,POLLIN,0};
    if(poll(&p,1,ms)==0) return -260;
    unsigned char *b=reply;
    if(recv(channel,b,2,MSG_WAITALL)!=2) return -1;
    unsigned n=b[0]*256+b[1];
    assert(n>=2 && n<=cap);
    return recv(channel,b+2,n-2,MSG_WAITALL)==n-2 ? 0 : -1;
}
