#include "wings_map.inc"
static void decode_background(unsigned *out,int red);
static int wing_ready;
static unsigned wing_colors[WING_MAX];
/* Only in the completely illuminated state, before the moving glint.
   Replace the disjoint panel samples that differ from their drive
   opacity. Recompose translucent samples with both original roundings. */
static void wing_light(unsigned *dst){
    decode_background(dst,0);
    for(unsigned i=0;i<sizeof(wing_rim)/4;i+=2)
        dst[wing_rim[i]]=wing_rim[i+1];
    const unsigned short *code=wing_codes;
    for(int k=0;k<12;k++){
        float a=nodes[108+k].opacity;
        const unsigned *pal=wing_pal+4*wing_bounds[k];
        if(a==.34f){
            for(unsigned j=wing_parts[k];j<wing_parts[k+1];j++)code+=wing_spans[j]&255;
            continue;
        }
        if(a!=1){
            unsigned cover=film_alpha(a),n=wing_bounds[k+1]-wing_bounds[k];
            for(unsigned u=0;u<n;u++){
                const unsigned *v=pal+4*u;
                unsigned p=film_over(scale_pixel(v[0],cover),v[1]);
                wing_colors[u]=v[2]?film_over(v[2],p):p;
            }
        }
        for(unsigned j=wing_parts[k];j<wing_parts[k+1];j++){
            unsigned r=wing_spans[j],*p=dst+(r>>8);
            int n=r&255;
            if(a==1)while(n--)*p++=pal[4*(*code++)+3];
            else while(n--)*p++=wing_colors[*code++];
        }
    }
}
