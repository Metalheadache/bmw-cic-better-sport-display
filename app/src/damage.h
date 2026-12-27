#ifndef SPORT_DAMAGE_H
#define SPORT_DAMAGE_H
#include <stdint.h>
/* 1280x480 opaque direct buffers, one active renderer. Exclusive upper bounds.
   At most 30 dirty rectangles in total. A missing changed pixel
   would break the image, so only byte-identical tiles may be excluded. */
typedef struct { int x, y, right, bottom; } Damage;
enum { DAMAGE_MAX = 30 };
int display_damage(Damage *out, const uint32_t *next, const uint32_t *old);
/* Use hints only when old is the previously presented frame. NULL is safe
   on first draw or after any dropped presentation or surface change. */
const unsigned *display_damage_mask(void);
int display_damage_retained(Damage *,const uint32_t *,const uint32_t *,const unsigned *);
/* The first submission follows a full opaque-black clear. Do not read
   the direct surface while CFW initializes alpha in its first flush. */
static inline int display_initial_damage(Damage *out,const uint32_t *next){
    for(int i=0;i<1280*480;i++){
        if(next[i]!=0xff000000u){
            out[0]=(Damage){0,0,1280,480};
            return 1;
        }
    }
    return 0;
}
#endif
