/* Two one-hour traces of the live provider with simulated CFW completions.
 * Six complete engine silences per trace, independent of the service soak. */
#define main original_recovery_suite
#include "../recovery.c"
#undef main

int main(void) {
    fixture=answer;
    for(int variant=0;variant<2;variant++){
        now=0xfffe0000u;
        int good=variant ? UDS : KWP;
        reset(good);
        unsigned drops=0, restored=0, after=0, worst=0;
        for(unsigned tick=0;tick<180000;tick++){
            unsigned phase=tick%30000;
            if(phase==15000) { mode=SILENT; drops++; }
            if(phase==15825) { mode=good; after=tick; }
            if(used>12000) { used=0; messages[0]=0; }
            run(20);
            if(phase==15824){missing();meters();}
            int complete=snap.item[RPM].valid && snap.item[CLT].valid && snap.item[OIL].valid;
            if(after && complete){
                unsigned wait=(tick+1-after)*20;
                if(wait>worst)worst=wait;
                restored++;after=0;
            }
            if(phase==13000 || phase==21000 || tick==179999){
                assert(complete);
                expect(RPM,689);meters();
            }
        }
        assert(drops==6 && restored==6 && !after);
        printf("E84 %s one virtual hour, 180000 ticks, 6/6 recoveries, worst wait to complete trio %u ms.\n",
               variant?"UDS":"KWP",worst);
    }
    return 0;
}
