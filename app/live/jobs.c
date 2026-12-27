/* Adapted from josemalm32/cic-live-monitor, see licenses/Live-Monitor-NOTICE.txt. */
#include "n57/diag.h"
#include <string.h>
/* Reply size used by a direct read (22 <did>) of 1..4 data bytes, 0 for any other job. */
static unsigned direct_size(const N57Profile *p,unsigned job)
{
 const N57Job *j=&p->jobs[job];unsigned i,n=0;
 if(j->step_count || j->read.size!=3 || j->read.request[0]!=0x22 || j->read.request[1]==0xf3)return 0;
 for(i=0;i<p->count;i++)if(p->reads[i].job==job){
  unsigned end=p->reads[i].offset+p->reads[i].width;
  if(end>n)n=end;
 }
 return n<4 || n>7?0:n;
}
int n57_job_dynamic(N57Profile *p,unsigned job)
{
 N57Job *j;unsigned i,n;
 if(job>=p->job_count)return -1;
 j=&p->jobs[job];n=direct_size(p,job);
 if(!n)return -1; /* 62 <did> and 1..4 data bytes: the reply keeps the same offsets */
 memset(j->steps,0,sizeof j->steps);
 memcpy(j->steps[0].request,"\x2c\x03\xf3\x03",4);j->steps[0].size=4;
 memcpy(j->steps[0].prefix,"\x6c\x03\xf3\x03",4);j->steps[0].prefix_size=4;
 memcpy(j->steps[1].request,"\x2c\x01\xf3\x03",4);
 memcpy(j->steps[1].request+4,j->read.request+1,2);
 j->steps[1].request[6]=1;j->steps[1].request[7]=(unsigned char)(n-3u);j->steps[1].size=8;
 memcpy(j->steps[1].prefix,"\x6c\x01\xf3\x03",4);j->steps[1].prefix_size=4;
 j->step_count=2;
 memcpy(j->read.request+1,"\xf3\x03",2);memcpy(j->read.prefix+1,"\xf3\x03",2);
 for(i=0;i<p->count;i++)if(p->reads[i].job==job)memcpy(p->reads[i].prefix+1,"\xf3\x03",2); /* checked when decoding */
 return 0;
}
int n57_job_direct(N57Profile *p,unsigned job)
{
 N57Job *j;const N57Step *d;unsigned i;unsigned char did[2];
 if(job>=p->job_count)return -1;
 j=&p->jobs[job];d=&j->steps[1];
 /* One value from the start of one DID: 62 <did> carries it at the same offset as 62 F3 03. */
 if(j->step_count!=2 || j->read.size!=3 || memcmp(j->read.request,"\x22\xf3\x03",3) || d->size!=8 ||
    memcmp(d->request,"\x2c\x01\xf3\x03",4) || d->request[6]!=1)return -1;
 memcpy(did,d->request+4,2);
 memcpy(j->read.request+1,did,2);memcpy(j->read.prefix+1,did,2);
 for(i=0;i<p->count;i++)if(p->reads[i].job==job)memcpy(p->reads[i].prefix+1,did,2);
 memset(j->steps,0,sizeof j->steps);j->step_count=0;
 return 0;
}
