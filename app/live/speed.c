/* Adapted from josemalm32/cic-live-monitor, see licenses/Live-Monitor-NOTICE.txt. */
#include <stdio.h>
/* The text of a string Parcel: UTF-16 after a type and perhaps a length, which are never one of these characters. */
static int text_of(const unsigned char *b,unsigned size,char out[40])
{
 unsigned high,i,n=0;
 for(high=0;high<2 && !n;high++)for(i=0;i+1<size;i+=2){
  unsigned char c=b[i+1-high];
  if(b[i+high] || !((c>='0' && c<='9') || c==',' || c=='.' || c=='-')){if(n)break;continue;}
  if(n==39)return -1;
  out[n++]=(char)c;
 }
 out[n]=0;return n?0:-1;
}
int n57_place_speed(const unsigned char *b,unsigned size,double *kmh)
{
 char text[40];double v;int used=0;
 if(!text_of(b,size,text)){if(sscanf(text,"%lf%n",&v,&used)!=1 || text[used])return -1;}
 else if(size==6)v=(double)((unsigned long)b[2]<<24|(unsigned long)b[3]<<16|(unsigned long)b[4]<<8|b[5]); /* as mmi.language */
 else return -1;
 if(!(v>=0 && v<=400))return -1;
 *kmh=v;return 0;
}
