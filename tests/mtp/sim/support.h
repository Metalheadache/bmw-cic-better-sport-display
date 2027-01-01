#ifndef __ASSEMBLER__
/* Minimal freestanding test runtime, never part of a USB package.
   The same mock driver is compiled on the Mac with normal C headers. */
#define NULL ((void *)0)
#define fprintf(...) ((void)0)
#define printf(...) ((void)0)
#define abort() sim_fail(__LINE__)
#define assert(x) ((x) ? (void)0 : sim_fail(__LINE__))
extern void sim_fail(unsigned);
void *memset(void *p, int v, unsigned n) {
    unsigned char *a=p;
    while (n--) *a++=(unsigned char)v;
    return p;
}
void *memcpy(void *p, const void *s, unsigned n) {
    unsigned char *a=p;
    const unsigned char *b=s;
    while (n--) *a++=*b++;
    return p;
}
int memcmp(const void *p, const void *s, unsigned n) {
    const unsigned char *a=p, *b=s;
    while (n--) { if (*a!=*b) return *a-*b; ++a; ++b; }
    return 0;
}
unsigned strlen(const char *s) { unsigned n=0; while (s[n]) ++n; return n; }
int strncmp(const char *s, const char *t, unsigned n) {
    while (n && *s && *s==*t) { ++s; ++t; --n; }
    return n ? *s-*t : 0;
}
int strcmp(const char *s, const char *t) { return strncmp(s,t,~0u); }
const char *strstr(const char *s, const char *t) {
    unsigned n=strlen(t);
    while (*s) { if (!strncmp(s,t,n)) return s; ++s; }
    return n ? NULL : s;
}
#endif
