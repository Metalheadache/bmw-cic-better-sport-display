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
 if(best || !kwp)return best;
 if(diag==0xffffu)return NULL; /* No fallback for an unset index. */
 /* KWP: like the EDIABAS group file, a newer diagnosis index of a known variant
    keeps the SGBD of the nearest lower index (e.g. MSD80/MSD81 list only 0000). */
 {
  unsigned near=0,found=0,pass;
  for(pass=0;pass<2;pass++)for(i=0;i<sizeof engines/sizeof engines[0];i++){
   const EngineDef *e=engines+i;unsigned n=(unsigned)strlen(e->variant);
   if(e->address!=address || !e->kwp || e->diag>diag || !strcmp(e->variant,"*") || strncmp(variant,e->variant,n))continue;
   if(!pass){if(!found || e->diag>near)near=e->diag;found=1;continue;}
   if(e->diag!=near)continue;
   if(best && strcmp(best->name,e->name))return NULL;
   best=e;
  }
 }
 return best;
}

/* Classify the result returned by engine_lookup for this reply. */
static inline int engine_used_fallback(const EngineDef *e,const N57Response *r)
{
 return e && e->kwp && r->size>=14 && r->bytes[0]==0x5a && r->bytes[1]==0x80 &&
        e->diag<r->bytes[10]*256u+r->bytes[11];
}
