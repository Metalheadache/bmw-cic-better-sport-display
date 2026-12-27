#ifndef PORT_COMPAT
#define PORT_COMPAT
#ifdef __sh__

#endif
/* The public isolated-app ABI supplies double precision libm. */
#include <math.h>
#include <stdint.h>
#include <stdlib.h>
#include <string.h>
#include <stdio.h>
#define PLUTOVG_DISABLE_FONT_FACE_CACHE_LOAD
#define PLUTOVG_DISABLE_IMAGE_WRITE
#ifdef __sh__
#define sqrt __builtin_sqrt
#endif
static inline double fmin(double x,double y){return x<y?x:y;}
static inline double fmax(double x,double y){return x>y?x:y;}
static inline double round(double x){
    double a=fabs(x),b=floor(a);
    b+=a-b>=.5;return x<0?-b:b;
}
static inline double hypot(double x,double y){return sqrt(x*x+y*y);}
#define F1(name) static inline float name##f(float v){return (float)name(v);}
F1(sqrt) F1(fabs) F1(floor) F1(ceil) F1(round) F1(cos) F1(sin) F1(tan) F1(acos)
#undef F1
static inline float hypotf(float a,float b){return (float)hypot(a,b);}
static inline float fmodf(float a,float b){return (float)fmod(a,b);}
static inline float atan2f(float a,float b){return (float)atan2(a,b);}
static inline long lroundf(float x){return (long)round(x);}
#ifndef NAN
#define NAN __builtin_nan("")
#endif
static inline double atof(const char *s){return strtod(s,NULL);}
static inline float powf(float x,float y){return (float)pow(x,y);}
static inline void *bsearch(const void *key,const void *base,size_t n,size_t stride,int (*cmp)(const void*,const void*)){
    size_t lo=0;
    while(lo<n){
        size_t mid=lo+(n-lo)/2;
        const char *p=(const char *)base+mid*stride;
        int c=cmp(key,p);
        if(!c)return (void *)p;
        if(c<0)n=mid;else lo=mid+1;
    }
    return NULL;
}
/* Only for fixed()'s exact tie test. At the call site x*scale rounded
   to half, scale is a small integer. Split x to recover the residual. */
static inline double tie_residual(double x,double scale,double neg_half){
    double s=134217729.0*x;
    double high=s-(s-x);
    return (high*scale+neg_half)+(x-high)*scale;
}
#define fma tie_residual
#endif
