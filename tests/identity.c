/* Exercise the compiled lookup independently of the vehicle and CFW. */
#include <assert.h>
#include <stdio.h>
#include <string.h>
#include "live/n57/diag.h"
#include "live/engine.h"

static N57Response kwp(unsigned variant, unsigned index) {
    N57Response reply = {.bytes = {0x5a, 0x80}, .size = 14};
    reply.bytes[10] = index >> 8;
    reply.bytes[11] = index;
    reply.bytes[12] = variant >> 8;
    reply.bytes[13] = variant;
    return reply;
}

static void check(N57Response reply, unsigned address, const char *name,
                  unsigned index, int fallback) {
    const EngineDef *e = engine_lookup(&reply, address);
    assert(engine_used_fallback(e, &reply) == fallback);
    if (!name) {
        assert(!e);
        return;
    }
    assert(e && e->address == address && e->diag == index && !strcmp(name, e->name));
}

int main(void) {
    /* The S65 V8 and the S85 V10 have similarly named, distinct DMEs. */
    check(kwp(0x4a5a, 0), 0x12, "MSS60", 0, 0);
    check(kwp(0x4a5a, 2), 0x12, "MSS60", 0, 1);
    check(kwp(0x4a5a, 0), 0x13, NULL, 0, 0);
    check(kwp(0x4a59, 0), 0x12, "MS_S65", 0, 0);
    check(kwp(0x4a59, 1), 0x12, "MS_S65_2", 1, 0);
    check(kwp(0x4a59, 2), 0x12, "MS_S65_3", 2, 0);

    /* The two E84 N20 variants share an index. Older revisions must not
       select a future definition, and the fallback cannot cross banks. */
    const unsigned variants[] = {0x3233, 0x5a4a};
    for (unsigned i = 0; i < sizeof variants / sizeof variants[0]; ++i) {
        unsigned v = variants[i];
        check(kwp(v, 1), 0x12, "MEVD174K", 1, 0);
        check(kwp(v, 2), 0x12, "MEVD174K", 1, 1);
        check(kwp(v, 0xffff), 0x12, NULL, 0, 0);
        check(kwp(v, 0), 0x12, NULL, 0, 0);
        check(kwp(v, 2), 0x13, NULL, 0, 0);
    }

    /* Exact first, then the closest older index for the same variant. */
    check(kwp(0x4d56, 1), 0x12, "MEVD17KW", 1, 0);
    check(kwp(0x4d56, 2), 0x12, "MEVD176K", 2, 0);
    check(kwp(0x4d56, 3), 0x12, "MEVD176K", 2, 1);
    check(kwp(0x3541, 0x12), 0x12, "D51MM670", 0x11, 1);
    check(kwp(0x3541, 0x12), 0x13, "D51SM670", 0x11, 1);

    N57Response extended = kwp(0x3030, 0x1d);
    check(extended, 0x12, NULL, 0, 0);
    extended.size = 16;
    extended.bytes[14] = 0x35;
    extended.bytes[15] = 0x38;
    check(extended, 0x12, "DDE50K47", 0x14, 1);

    /* Wildcard definitions stay confined to their exact index. */
    check(kwp(0xffff, 0xba0), 0x12, "N73H_R0", 0xba0, 0);
    check(kwp(0xffff, 0xba1), 0x12, NULL, 0, 0);
    N57Response broken = kwp(0x3233, 2);
    broken.size = 13;
    check(broken, 0x12, NULL, 0, 0);
    broken.size = 14;
    broken.bytes[0] = 0x7f;
    check(broken, 0x12, NULL, 0, 0);

    N57Response uds = {.bytes = {0x62, 0xf1, 0x50, 0x0f, 0x18, 0x10}, .size = 6};
    check(uds, 0x12, "MEVD1724", 0x0f1810, 0);
    uds.bytes[5]++;
    check(uds, 0x12, NULL, 0, 0);
    puts("KWP exact and compatible indices, bank isolation and strict UDS passed");
    return 0;
}
