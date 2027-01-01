#ifndef SPORT_MTP_QNX_MOCK_H
#define SPORT_MTP_QNX_MOCK_H

/* This header replaces only the OS boundary of the probe. Keep stdio, file,
   network and loader symbols private to the qnx.c translation unit. */
#include <string.h>
typedef struct { int sec, nsec; } Clock;
typedef struct MockFile File;

int probe_main(void);
int fake_clock(int, Clock *);
int fake_usleep(unsigned);
void *fake_dlopen(const char *, int);
void *fake_dlsym(void *, const char *);
int fake_open(const char *, int);
int fake_close(int);
int fake_timer(int, int, const void *, const unsigned long long *, unsigned long long *);
int fake_exchange(int, const void *, unsigned, void *, unsigned);
int fake_socket(int, int, int);
int fake_bind(int, const void *, unsigned);
int fake_release(int);
int fake_write(int, const void *, unsigned);
File *fake_fopen(const char *, const char *);
unsigned fake_fread(void *, unsigned, unsigned, File *);
unsigned fake_fwrite(const void *, unsigned, unsigned, File *);
int fake_fclose(File *);

#ifndef MTP_MOCK_IMPLEMENTATION
#define main probe_main
#define clock_gettime fake_clock
#define usleep fake_usleep
#define dlopen fake_dlopen
#define dlsym fake_dlsym
#define name_open fake_open
#define name_close fake_close
#define TimerTimeout fake_timer
#define MsgSend_r fake_exchange
#define socket fake_socket
#define bind fake_bind
#define close fake_release
#define write fake_write
#define fopen fake_fopen
#define fread fake_fread
#define fwrite fake_fwrite
#define fclose fake_fclose
#endif
#endif
