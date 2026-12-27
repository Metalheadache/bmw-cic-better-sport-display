/* Adapted from josemalm32/cic-live-monitor, see licenses/Live-Monitor-NOTICE.txt. */
typedef struct {
 unsigned address,kwp,diag;
 const char *variant,*name;
 unsigned diesel;
 const char *family,*definition;
} EngineDef;
#include "profiles/ef.inc"

static const EngineDef *engine_lookup(const N57Response *r,unsigned address)
{
 unsigned kwp,diag,i,rank=0;
 const EngineDef *best=NULL;
 const unsigned char *b=r->bytes;
 char variant[9]="";
 if(r->size>=14 && b[0]==0x5a && b[1]==0x80){
  kwp=1;diag=b[10]*256u+b[11];
  snprintf(variant,5,"%02X%02X",b[12],b[13]);
  if(r->size>=16)snprintf(variant+4,5,"%02X%02X",b[14],b[15]);
 }else if(r->size==6 && !memcmp(b,"\x62\xf1\x50",3)){
  kwp=0;diag=b[3]*65536u+b[4]*256u+b[5];
 }else return NULL;
 for(i=0;i<sizeof engines/sizeof engines[0];i++){
  const EngineDef *e=engines+i;
  unsigned n=(unsigned)strlen(e->variant);
  if(e->address!=address || e->kwp!=kwp || e->diag!=diag || n<rank)continue;
  if(strcmp(e->variant,"*") && strncmp(variant,e->variant,n))continue;
  if(rank==n && best && strcmp(best->name,e->name))return NULL;
  best=e;rank=n;
 }
 return best; /* Exact indices only. */
}
