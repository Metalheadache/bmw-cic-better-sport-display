/* Host-only export from the same retained renderer as the USB app. */
#include "render.h"
#include <assert.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <zlib.h>

uint32_t cfw_time_ms(void){return 0;}

static void word(FILE *fp, unsigned n){
    unsigned char b[]={n>>24,n>>16,n>>8,n};
    assert(fwrite(b,1,sizeof b,fp)==sizeof b);
}
static void chunk(FILE *fp,const char *id,const unsigned char *data,unsigned len){
    word(fp,len);
    assert(fwrite(id,1,4,fp)==4);
    uLong sum=crc32(0,(const Bytef *)id,4);
    if(len){
        assert(fwrite(data,1,len,fp)==len);
        sum=crc32(sum,data,len);
    }
    word(fp,sum);
}
static void png(const char *folder,int k,const char *name){
    if(!folder)return;
    char path[2048];
    int n=snprintf(path,sizeof path,"%s/%s-%s.png",folder,designs[k],name);
    assert(n>0 && n<sizeof path);
    FILE *f=fopen(path,"wb");assert(f);
    assert(fwrite("\211PNG\r\n\032\n",1,8,f)==8);
    unsigned char header[]={0,0,WIDTH>>8,WIDTH&255,0,0,HEIGHT>>8,HEIGHT&255,8,2,0,0,0};
    chunk(f,"IHDR",header,sizeof header);
    static unsigned char bytes[(WIDTH*3+1)*HEIGHT];
    unsigned char *at=bytes;
    const uint32_t *px=pixels();
    for(int y=0;y<HEIGHT;y++){
        *at++=0;
        for(int x=0;x<WIDTH;x++){
            unsigned c=*px++;
            *at++=c>>16;*at++=c>>8;*at++=c;
        }
    }
    uLongf count=compressBound(sizeof bytes);
    unsigned char *out=malloc(count);
    assert(out && compress2(out,&count,bytes,sizeof bytes,6)==Z_OK);
    chunk(f,"IDAT",out,count);
    free(out);
    chunk(f,"IEND",NULL,0);
    assert(!fclose(f));
}
static Snapshot sample(void){
    Snapshot s={0};
    publish(&s,RPM,6270,0);
    publish(&s,CLT,89,0);publish(&s,OIL,102,0);
    publish(&s,FUEL,38.5,0);publish(&s,VOLT,14.2,0);
    publish(&s,RANGE,410,0);publish(&s,SPEED,124,0);
    publish(&s,BOOST,1.22,0);publish(&s,PEAK_BOOST,1.36,0);publish(&s,IAT,38,0);
    return s;
}
extern const char *port_readout(int);
extern int port_physics(void);
extern void port_repaint(void);
static void expect(int slot,const char *expected){
    assert(!strcmp(port_readout(slot),expected));
}
static void conversions(int k){
    const int live=k==1 ? BOOST : k==5 ? FUEL : VOLT;
    const int peak=k==5 ? VOLT : k==6 ? RANGE : FUEL;
    const int intake=k==1 ? VOLT : k==6 ? FUEL : RANGE;
    for(int flags=0;flags<= (UNIT_US|VIEW_TURBO);flags++){
        Snapshot s=sample();
        display_options(flags);
        assert(begin_display(k,"still"));
        assert(frame_snapshot(&s,0,1,0,1,0));
        assert(port_physics());
        expect(OIL,flags&UNIT_F ? "216" : "102");
        expect(CLT,flags&UNIT_F ? "192" : "89");
        expect(SPEED,flags&UNIT_MPH ? "77" : "124");
        expect(RPM,"6270");
        if(!(flags&VIEW_TURBO)||k==1)expect(RANGE,flags&UNIT_MILES ? "255" : "410");
        if(flags&VIEW_TURBO){
            expect(live,flags&UNIT_PSI ? "17.7" : "1.22");
            expect(peak,flags&UNIT_PSI ? "19.7" : "1.36");
            expect(intake,flags&UNIT_F ? "100" : "38");
            publish(&s,BOOST,-.3,100);publish(&s,IAT,-20,100);
            assert(frame_snapshot(&s,.4,1,0,0,0));
            expect(live,flags&UNIT_PSI ? "-4.4" : k==2||k==5 ? "-.30" : "-0.30");
            expect(intake,flags&UNIT_F ? "-4" : "-20");
            publish(&s,BOOST,-1,500);
            assert(frame_snapshot(&s,.4,1,0,0,0));
            if(k==2||k==5)expect(live,flags&UNIT_PSI ? "-15" : "-1");
            s.item[BOOST].valid=s.item[IAT].valid=0;
            assert(frame_snapshot(&s,.02,1,0,0,0));
            expect(live,"--");expect(intake,"--");
            expect(peak,flags&UNIT_PSI ? "19.7" : "1.36");
            s.item[PEAK_BOOST].valid=0;
            assert(frame_snapshot(&s,.02,1,0,0,0));
            expect(peak,"--");
        }else{
            expect(VOLT,"14.2");
            expect(FUEL,flags&UNIT_GAL ? "10.2" : "38.5");
        }
        end_display();
    }
}
static void animate(int k){
    Snapshot s=sample();
    assert(begin_display(k,"live"));
    for(int f=0;f<=110;f++){
        double in=f<38 ? f/38. : 1.,out=f>78 ? (f-78)/32. : 0.;
        publish(&s,RPM,f<50 ? 800+151*f : f==50 ? 8240 : 5400-80*(f-50),50*f);
        publish(&s,BOOST,f<45 ? -.3 : f<60 ? 1.36 : -.91,50*f);
        publish(&s,IAT,30+f/5,50*f);
        if(f==68)s.item[BOOST].valid=0;
        if(f==74)s.item[PEAK_BOOST].valid=0;
        assert(frame_snapshot(&s,.05,in,out,f==0,1));
        /* Check the cached digits, scale paths and rolling labels through both fades. */
        if(k==1 || k==2 || k==3 || k==6){
            static uint32_t retained[WIDTH*HEIGHT];
            memcpy(retained,pixels(),sizeof retained);
            port_repaint();
            if(memcmp(retained,pixels(),sizeof retained)){
                fprintf(stderr,"Cache mismatch for %s at frame %d\n",designs[k],f);
                abort();
            }
        }
    }
    end_display();
}
int main(void){
    static const int faces[]={0,1,2,3,5,6};
    static const char *const names[]={"standard-metric","standard-us","turbo-metric","turbo-us"};
    const char *dir=getenv("PREVIEWS");
    for(unsigned i=0;i<6;i++){
        int k=faces[i];
        conversions(k);
        for(unsigned j=0;j<4;j++){
            Snapshot s=sample();
            display_options((j&1?UNIT_US:0)|(j&2?VIEW_TURBO:0));
            assert(begin_display(k,"still"));
            assert(frame_snapshot(&s,0.,1,0,1,1));
            png(dir,k,names[j]);
            end_display();
            animate(k);
        }
    }
    puts("384 view and unit combinations, 24 animated runs and native previews passed.");
}
