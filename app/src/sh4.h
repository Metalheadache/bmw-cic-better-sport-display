#ifndef DISPLAY_SH4_H
#define DISPLAY_SH4_H
/* Little-endian SH-4, register arguments, aligned normal RAM only.
   Link sh4.S and opt in after checking the target ABI and endianness. */
#if defined(__sh__) && defined(DISPLAY_SH4_SPANS)
#define DISPLAY_NATIVE_SPANS 1
void relay_fill(unsigned *dst,unsigned groups,unsigned color);
int relay_equal64(const unsigned *a,const unsigned *b);
void relay_over(unsigned *dst,unsigned count,unsigned premultiplied,unsigned inv_alpha);
#endif
#endif
