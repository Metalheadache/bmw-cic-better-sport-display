/* Alternative legends for the frozen scene slots. Only modify the per-load
   copy. Every animation, clipping group and gauge pivot remains in place.
   Internally all values stay in °C, km/h, km, litres and gauge bar. */
static unsigned view;
void display_options(unsigned flags) { view = flags & (VIEW_TURBO | UNIT_US); }
static int turbo(void) { return (view & VIEW_TURBO) != 0; }
static double display_value(Signal signal, double v) {
    switch (signal) {
    case BOOST: case PEAK_BOOST: return view & UNIT_PSI ? v * 14.503773773 : v;
    case CLT: case OIL: case IAT: return view & UNIT_F ? v * 1.8 + 32 : v;
    case SPEED: return view & UNIT_MPH ? v / 1.609344 : v;
    case RANGE: return view & UNIT_MILES ? v / 1.609344 : v;
    case FUEL: return view & UNIT_GAL ? v / 3.785411784 : v;
    default: return v;
    }
}
/* A slot identifies where the original animation draws the string. The
   associated physical reading is independent of the slot's original name. */
static Signal slot_signal(int slot) {
    if (!turbo() || slot<VOLT || slot>RANGE) return (Signal)slot;
    if (layout==1) return slot==FUEL ? PEAK_BOOST : slot==VOLT ? IAT : RANGE;
    if (layout==5) return slot==FUEL ? BOOST : slot==VOLT ? PEAK_BOOST : IAT;
    if (layout==6) return slot==FUEL ? IAT : slot==VOLT ? BOOST : PEAK_BOOST;
    return slot==VOLT ? BOOST : slot==FUEL ? PEAK_BOOST : IAT;
}
static void reading(char *s, Signal id, double raw) {
    if (isnan(raw)) { strcpy(s,"--"); return; }
    double value=display_value(id,raw);
    int precision=id==VOLT || id==FUEL;
    if (id==BOOST || id==PEAK_BOOST) precision=view&UNIT_PSI ? 1 : 2;
    double shown=fixed(value,precision);
    /* Each LCD field has three digits. Never truncate a significant digit. */
    if ((layout==2 || layout==5) && ((id==RANGE && shown>999) || (id==FUEL && shown>99.9))) {
        strcpy(s,"--"); return;
    }
    if (id==BOOST && (layout==2 || layout==5) && shown<0) {
        if (precision==2 && shown<=-1) { precision=0; shown=fixed(value,0); }
        if (precision==1 && shown<=-10) { precision=0; shown=fixed(value,0); }
    }
    sprintf(s,"%.*f",precision,shown==0 ? 0. : shown);
    if ((layout==2 || layout==5) && id==BOOST && precision==2 && shown<0) {
        /* -.50 fits three digits. The dot is a separate segment. */
        s[1]='.';s[2]=s[3];s[3]=s[4];s[4]=0;
    }
}
static void legend(int i, const char *s) { nodes[i].textContent=s; }
static void legends(int first, const char *const *values, int count) {
    for(int i=0;i<count;i++)legend(first+i,values[i]);
}
/* Existing five-column Amber glyphs plus the outlines needed by new units. */
static const char *amber_glyph(unsigned c) {
    switch(c){
    case 'F':return "#####" "#...." "#...." "####." "#...." "#...." "#....";
    case 'B':return "####." "#...#" "#...#" "####." "#...#" "#...#" "####.";
    case 'S':return ".####" "#...." "#...." ".###." "....#" "....#" "####.";
    case 'G':return ".###." "#...#" "#...." "#.###" "#...#" "#...#" ".###.";
    default:return c<128 ? font_s[c] : NULL;
    }
}
static void dot_label(Node *n, int x, int y, int px, const char *s) {
    while(*s){
        const char *glyph=amber_glyph((unsigned char)*s++);
        if(glyph)for(int r=0;r<7;r++)for(int c=0;c<5;c++)
            if(glyph[5*r+c]=='#' && n->dot_count<512)
                dot_grid[n->dots-1][n->dot_count++]=(Dot){x+c*px,y+r*px,px-1};
        x+=6*px;
    }
}
static void amber_labels(void) {
    if(view&UNIT_F){
        Node *oil=Q(lo),*water=Q(lc);
        oil->dots=13;water->dots=14;
        dot_label(oil,424,394,5,"OIL F");
        dot_label(water,706,394,5,"WATER F");
    }
    if(!turbo() && !(view&(UNIT_GAL|UNIT_MILES)))return;
    Node *n=nodes+152;
    n->dots=15;
    if(turbo()){
        dot_label(n,190,363,4,"BST");
        dot_label(n,268,363,4,view&UNIT_PSI ? "PSI" : "BAR");
        dot_label(n,176,429,4,view&UNIT_F ? "IAT F" : "IAT C");
        dot_label(n,1162,363,4,"PEAK");
    }else{
        dot_label(n,190,363,4,view&UNIT_GAL ? "GAL" : "L");
        dot_label(n,176,429,4,view&UNIT_MILES ? "MI" : "KM");
        dot_label(n,1162,363,4,"V");
    }
    dot_label(n,1174,429,4,"RPM");
}
static void view_legends(void) {
    if(!view)return;
    int f=view&UNIT_F, gal=view&UNIT_GAL,mi=view&UNIT_MILES,psi=view&UNIT_PSI;
    const char *temp=f ? "°F" : "°C", *press=psi ? "PSI" : "bar";
    switch(layout){
    case 0:
        if(f){legend(67,temp);legend(71,temp);}
        if(gal)legend(79,"gal");
        if(mi)legend(83,"mi");
        if(turbo()){
            legend(73,"BOOST");legend(75,press);
            legend(61,"0");legend(62,psi ? "44 PSI" : "3 BAR");
            legend(77,"PEAK BOOST");legend(79,press);
            legend(81,"INTAKE AIR TEMP");legend(83,temp);
        }
        break;
    case 1:
        if(f){legend(46,"ENGINE OIL TEMP °F");legend(48,"WATER TEMP °F");}
        if(mi)legend(54,"RANGE MI");
        if(view&UNIT_MPH)legend(56,"SPEED MPH");
        if(gal)legend(50,"FUEL LEVEL GAL");
        if(turbo()){
            legend(50,psi ? "PEAK BOOST PSI":"PEAK BOOST BAR");
            legend(52,f ? "INTAKE AIR TEMP °F":"INTAKE AIR TEMP °C");
            /* The second gear glyph is dormant in the no-gear layout. */
            *Q(gear2)=nodes[46];
            Q(gear2)->x=640;Q(gear2)->y=356;
            Q(gear2)->text_anchor="middle";
            Q(gear2)->textContent=psi ? "BOOST PSI":"BOOST BAR";
        }
        break;
    case 2:
        if(f){legend(202,"OIL °F");legend(225,"COOLANT °F");}
        if(gal)legend(254,"GAL");
        if(mi)legend(255,"MILES");
        if(turbo()){
            legend(253,"BOOST");legend(254,psi ? "PK PSI":"PK BAR");
            nodes[253].x-=9;nodes[254].x-=9;
            legend(255,f ? "IAT °F":"IAT °C");
            if(!psi){
                /* Move the point one cell for hundredths of a bar. */
                G(dot,0)->d="M520 443.2h8.2v8.8h-8.2Z";
                G(dot,1)->d="M794 443.2h8.2v8.8h-8.2Z";
            }
        }
        break;
    case 3:
        if(f){
            legend(34,"COOLANT °F");legend(40,"OIL °F");
            /* Extra digits must clear the graduated marks at the sides. */
            for(int i=107;i<=116;i++)nodes[i].font_size=22;
            legends(107,(const char *[]){"122","158","194","230","266"},5);
            legends(112,(const char *[]){"122","167","212","257","302"},5);
        }
        if(mi)legend(55,"mi");
        if(gal && !turbo()){
            for(int i=104;i<=106;i++)nodes[i].font_size=20;
            legend(28,"FUEL GAL");
            legends(103,(const char *[]){"0","5.3","10.6","15.9"},4);
        }
        if(turbo()){
            legend(22,psi ? "BOOST PSI":"BOOST BAR");
            nodes[22].font_size=20;nodes[28].font_size=20;
            if(!psi)nodes[100].font_size=nodes[102].font_size=22;
            legend(28,psi ? "PEAK PSI":"PEAK BAR");
            legend(55,f ? "IAT °F":"IAT °C");
            legends(98,psi ? (const char *[]){"7","15","22","29","36"}
                           : (const char *[]){".5","1","1.5","2","2.5"},5);
            legends(103,psi ? (const char *[]){"0","15","29","44"}
                            : (const char *[]){"0","1","2","3"},4);
        }
        break;
    case 5: amber_labels();break;
    case 6:
        if(f){
            legends(75,(const char *[]){"104","140","176","212","248","284"},6);
            legend(173,"OIL °F");legend(165,"WATER °F");
        }
        if(gal)legend(167,"GAL");
        if(mi)legend(171,"MI");
        if(view&UNIT_MPH)legend(157,"mph");
        if(turbo()){
            legend(169,"BOOST");
            legend(171,psi ? "PEAK PSI":"PEAK BAR");
            legend(167,f ? "IAT °F":"IAT °C");
        }
        break;
    }
}
