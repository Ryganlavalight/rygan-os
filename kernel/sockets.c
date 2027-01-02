// The internet for Linux programs.
#include "linux.h"

int64_t sockets_ask(struct program *p, uint64_t what, const uint64_t *a) {
    (void)p, (void)what, (void)a;
    return ENOSYS;
}
