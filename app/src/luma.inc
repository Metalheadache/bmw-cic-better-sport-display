/* Opaque destination, four-byte-aligned RGBA words. SH-4 byte loads
   sign-extend. Bias the exact table by 128 so a single addition restores
   the three channels after all signed contributions have been added. */
#if defined(__sh__) && defined(__GNUC__) && __BYTE_ORDER__ == __ORDER_LITTLE_ENDIAN__
#include "luma_scale.inc"
static __attribute__((noinline)) void film_image(unsigned *dst,int n,const unsigned *src){
    if(n<=0)return;
    unsigned c,row,b,g,r;
    __asm__ volatile(
        "1:\n\t"
        "mov.l @%[s]+,%[c]\n\t"
        "mov.b @%[d],r0\n\t"
        "swap.w %[c],%[row]\n\t"
        "and %[high],%[row]\n\t"
        "extu.b r0,r0\n\t"
        "add %[lut],%[row]\n\t"
        "mov.b @(r0,%[row]),%[b]\n\t"
        "mov.b @(1,%[d]),r0\n\t"
        "and %[rgb],%[c]\n\t"
        "extu.b r0,r0\n\t"
        "mov.b @(r0,%[row]),%[g]\n\t"
        "mov.b @(2,%[d]),r0\n\t"
        "add %[bias],%[c]\n\t"
        "extu.b r0,r0\n\t"
        "mov.b @(r0,%[row]),%[r]\n\t"
        "shll8 %[g]\n\t"
        "add %[b],%[c]\n\t"
        "shll16 %[r]\n\t"
        "add %[g],%[c]\n\t"
        "add %[r],%[c]\n\t"
        "mov.l %[c],@%[d]\n\t"
        "dt %[left]\n\t"
        "bf/s 1b\n\t"
        "add #4,%[d]"
        :[d]"+&r"(dst),[s]"+&r"(src),[left]"+&r"(n),
         [c]"=&r"(c),[row]"=&r"(row),[b]"=&r"(b),[g]"=&r"(g),[r]"=&r"(r)
        :[high]"r"(0xff00u),[rgb]"r"(0xffffffu),[bias]"r"(0xff808080u),[lut]"r"(luma_scale)
        :"memory","r0","t");
}
/* Each index is at most FILM_MAX-1. */
#if FILM_MAX>32768
#error "Unsigned film index no longer fits a signed word"
#endif
static __attribute__((noinline)) void film_index(unsigned *dst,int n,const unsigned short *src,const unsigned *pal){
    if(n<=0)return;
    unsigned c,row,b,g,r;
    __asm__ volatile(
        "1:\n\t"
        "mov.w @%[s]+,r0\n\tshll2 r0\n\tmov.l @(r0,%[pal]),%[c]\n\t"
        "mov.b @%[d],r0\n\t"
        "swap.w %[c],%[row]\n\t"
        "and %[high],%[row]\n\t"
        "extu.b r0,r0\n\t"
        "add %[lut],%[row]\n\t"
        "mov.b @(r0,%[row]),%[b]\n\t"
        "mov.b @(1,%[d]),r0\n\t"
        "and %[rgb],%[c]\n\t"
        "extu.b r0,r0\n\t"
        "mov.b @(r0,%[row]),%[g]\n\t"
        "mov.b @(2,%[d]),r0\n\t"
        "add %[bias],%[c]\n\t"
        "extu.b r0,r0\n\t"
        "mov.b @(r0,%[row]),%[r]\n\t"
        "shll8 %[g]\n\t"
        "add %[b],%[c]\n\t"
        "shll16 %[r]\n\t"
        "add %[g],%[c]\n\t"
        "add %[r],%[c]\n\t"
        "mov.l %[c],@%[d]\n\t"
        "dt %[left]\n\t"
        "bf/s 1b\n\t"
        "add #4,%[d]"
        :[d]"+&r"(dst),[s]"+&r"(src),[left]"+&r"(n),
         [c]"=&r"(c),[row]"=&r"(row),[b]"=&r"(b),[g]"=&r"(g),[r]"=&r"(r)
        :[pal]"r"(pal),[high]"r"(0xff00u),[rgb]"r"(0xffffffu),[bias]"r"(0xff808080u),[lut]"r"(luma_scale)
        :"memory","r0","t");
}
#else
static __attribute__((noinline)) void film_image(unsigned *dst,int n,const unsigned *src){
    while(n--){unsigned v=*src++;*dst=film_over(v,*dst);dst++;}
}
static __attribute__((noinline)) void film_index(unsigned *dst,int n,const unsigned short *src,const unsigned *pal){
    while(n--){unsigned v=pal[*src++];*dst=film_over(v,*dst);dst++;}
}
#endif
