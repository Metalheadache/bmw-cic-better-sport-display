/* Separate process, no CFW app imports. See docs/mtp03.md. */
#ifndef SPORT_MTP_H
#define SPORT_MTP_H

typedef unsigned char Byte;
typedef unsigned int Tick;
enum { CAPACITY = 4096 };
typedef enum {
    START, BUSY, RX_MISSING, TX_MISSING, CLOCK_ERROR, IO_ERROR, INVALID,
    UNAVAILABLE, NO_TESTER, OFFLINE, LOST, LIMIT, NO_ID, ID_ONLY,
    ENGINE_ZERO, ONE_SAMPLE, CONFIRMED, NO_WATCHDOG
} Result;

typedef struct {
    Result result;
    unsigned protocol, tester, beats, requests;
    unsigned id, index, supplier, uds, nrc, rpm[2], samples, read_id;
    unsigned listed, alternate, routed, rejected;
    const char *profile;
} Report;

/* A receive transfers exactly one length-prefixed frame, or 0 for timeout.
   All deadlines use wrapping 32-bit monotonic milliseconds. */
int io_clock(Tick *now);
int io_available(void);
int io_send(const Byte *data, unsigned size, unsigned timeout);
int io_receive(Byte *data, unsigned capacity, unsigned timeout);
void io_pause(unsigned ms);
void measure(Report *report, unsigned skip_tester);
#endif
