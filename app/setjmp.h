#ifndef APP_JUMP
#define APP_JUMP
/* The two uses always return the constant one. GCC saves its local frame. */
#if defined(__APPLE__) && defined(__clang__)
/* Clang on Apple Silicon has no __builtin_setjmp. Use the native ABI for
   host-only, freestanding compatibility tests. */
typedef int jmp_buf[128] __attribute__((aligned(16)));
extern int _setjmp(int *) __attribute__((returns_twice));
extern void _longjmp(int *,int) __attribute__((noreturn));
#define setjmp _setjmp
#define longjmp _longjmp
#else
typedef void *jmp_buf[5];
#define setjmp(x) __builtin_setjmp(x)
static __attribute__((noinline,noreturn)) void app_jump(jmp_buf ctx){
    __builtin_longjmp(ctx,1);
}
#define longjmp(x,n) app_jump(x)
#endif
#endif
