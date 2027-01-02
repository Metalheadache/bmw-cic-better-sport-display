/* One native session at a time. The service worker alone owns these handles.
 * Framing and QNX IPC adapted from Sport Data. See NOTICE.md. */
#ifdef HYBRID_TEST
/* Only the host test binary has a loopback peer emulating mtp03. */
static int test_fd = -1;
static void channel_close(void)
{
    if (test_fd >= 0) close(test_fd);
    test_fd = -1;
}
static int channel_open(unsigned port, cicfw_u32 deadline)
{
    struct sockaddr_in addr;
    int err;
    socklen_t n = sizeof err;
    if (!port || port > 65535u || test_fd >= 0) return -1;
    test_fd = socket(AF_INET, SOCK_STREAM, 0);
    if (test_fd < 0) return -1;
    if (test_fd >= FD_SETSIZE || set_nonblock(test_fd)) goto fail;
    memset(&addr, 0, sizeof addr);
    addr.sin_family = AF_INET;
    addr.sin_addr.s_addr = htonl(0x7f000001UL);
    addr.sin_port = htons((unsigned short)port);
    if (connect(test_fd, (struct sockaddr *)&addr, sizeof addr) &&
        (!in_progress() || wait_sock(test_fd, 1, deadline) <= 0 ||
         getsockopt(test_fd, SOL_SOCKET, SO_ERROR, (char *)&err, &n) || err)) goto fail;
    return 0;
fail:
    channel_close();
    return -1;
}
static int channel_send(Byte *data, unsigned n, cicfw_u32 deadline)
{
    return xfer(test_fd, data, n, 1, deadline) == 1 ? 0 : -1;
}
static int channel_recv(Byte *data, unsigned cap, cicfw_u32 deadline)
{
    int r = wait_sock(test_fd, 0, deadline);
    unsigned n;
    if (r <= 0) return r;
    if (xfer(test_fd, data, 2, 0, deadline) != 1) return -1;
    n = data[0] * 256u + data[1];
    if (n < 4u || n > cap || xfer(test_fd, data + 2, n - 2u, 0, deadline) != 1) return -1;
    return (int)n;
}
#else
/* Local Neutrino names, never a TCP proxy on target. */
#if !defined(HYBRID_CHANNEL_TEST) && !defined(SPORT_MTP_COMPANION)
#include <sys/dispatch.h>
#include <sys/neutrino.h>
#endif
static int rx_id = -1, tx_id = -1, channel_fault;
static void channel_close(void)
{
    if (rx_id >= 0 && name_close(rx_id) < 0) channel_fault = 1;
    if (tx_id >= 0 && name_close(tx_id) < 0) channel_fault = 1;
    rx_id = tx_id = -1;
}
static int channel_open(unsigned port, cicfw_u32 deadline)
{
    (void)port;
    if (channel_fault || rx_id >= 0 || tx_id >= 0 || left_ms(deadline) <= 0) return -1;
#ifdef SPORT_MTP_COMPANION
    if (!mt_allowed()) return -1;
#endif
    rx_id = name_open("mtp03-out", 0);
    if (rx_id < 0) return -1;
#ifdef SPORT_MTP_COMPANION
    if (!mt_allowed()) { channel_close(); return -1; }
#endif
    if (left_ms(deadline) > 0) tx_id = name_open("mtp03-in", 0);
    if (tx_id >= 0 && left_ms(deadline) > 0) return 0;
    channel_close();
    return -1;
}
static int channel_exchange(int fd, const void *in, unsigned n, void *out, unsigned cap, long ms)
{
    unsigned long long ns;
    if (ms <= 0 || fd < 0) return -1;
    ns = (unsigned long long)ms * 1000000u;
    if (TimerTimeout(CLOCK_MONOTONIC, _NTO_TIMEOUT_SEND | _NTO_TIMEOUT_REPLY, 0, &ns, 0) < 0) return -1;
    return MsgSend_r(fd, in, n, out, cap);
}
static int channel_send(Byte *data, unsigned n, cicfw_u32 deadline)
{
    unsigned ack = 0;
    long ms = left_ms(deadline);
    int r = channel_exchange(tx_id, data, n, &ack, sizeof ack, ms > 500 ? 500 : ms);
    return r >= 0 && ack == n && left_ms(deadline) > 0 ? 0 : -1;
}
static int channel_recv(Byte *data, unsigned cap, cicfw_u32 deadline)
{
    int r;
    unsigned n;
    long ms = left_ms(deadline);
    if (!data || cap < 4) return -1;
    if (ms <= 0) return 0;
    memset(data, 0, cap);
    r = channel_exchange(rx_id, &cap, sizeof cap, data, cap, ms);
    if (r == -ETIMEDOUT) return 0;
    if (r < 0) return -1;
    if (left_ms(deadline) <= 0) return 0;
    n = data[0] * 256u + data[1];
    return n >= 4u && n <= cap ? (int)n : -1;
}
#endif
