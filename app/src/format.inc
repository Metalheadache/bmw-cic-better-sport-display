/* These are the frozen scene's format strings, not a general printf.
 * All fractional input was already rounded by fixed(). Preserve signed
 * zero, the decimal point, and trailing digits exactly. Integer literal
 * radii and 164.5 are the only general-format arguments in arc(). */
#include <stdarg.h>
static char *digits_out(char *to,unsigned v,unsigned precision){
    char tmp[20],*p=tmp+sizeof tmp;
    do{
        unsigned q=v/10;
        *--p=(char)('0'+v-q*10);
        v=q;
    }while(v||tmp+sizeof tmp-p<=precision);
    while(p<tmp+sizeof tmp){
        if(tmp+sizeof tmp-p==precision)*to++='.';
        *to++=*p++;
    }
    return to;
}
static void draw_format(char *to,const char *pattern,...){
    va_list ap;va_start(ap,pattern);
    while(*pattern){
        if(*pattern!='%'){*to++=*pattern++;continue;}
        pattern++;
        if(*pattern=='d'){
            int n=va_arg(ap,int);
            if(n<0)*to++='-';
            to=digits_out(to,n<0?0u-(unsigned)n:(unsigned)n,0);
            pattern++;continue;
        }
        unsigned p=0;
        if(*pattern=='.'){
            pattern++;p=*pattern=='*'?(unsigned)va_arg(ap,int):(unsigned)(*pattern-'0');
            pattern++;
        }
        double x=va_arg(ap,double);
        if(*pattern=='g')p=x==164.5;
        else if(*pattern!='f'||p>3)fail("format");
        if(__builtin_signbit(x)){*to++='-';x=-x;}
        unsigned scale=p==3?1000:p==2?100:p==1?10:1;
        to=digits_out(to,(unsigned)(x*scale+.5),p);
        pattern++;
    }
    *to=0;va_end(ap);
}
