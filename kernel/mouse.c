// The mouse. QEMU has a port that tells where your pointer is, which VMware made up for its own VMs. A normal mouse only
// tells how far it moved, so RYGAN's pointer would drift away from yours.
// shortcut: works only in VMs that have this port, add the PS/2 mouse if RYGAN ever runs elsewhere
#include "kernel.h"

#define PORT      0x5658
#define PASSWORD  0x564d5868  // nobody answers without it

// What to ask the port for. It keeps what happened in a queue of numbers.
#define TAKE      39          // some numbers from the queue
#define WAITING   40          // how many there are
#define SWITCH    41          // one of these:
#define ON        0x45414552
#define PLACES    0x53424152  // from now on it tells places instead of distances
#define OFF       0xf5

#define QUEUE     1024        // the most numbers that can be waiting
#define HELLO     0x3442554a  // the first one after ON
#define DISTANCE  0x10000     // marks the distances
#define LEFT      0x20        // the left button is down

struct answer {
    uint32_t a, b, c, d;
};

static struct answer ask(uint32_t what, uint32_t detail) {
    struct answer answer = { PASSWORD, detail, what, PORT };
    asm volatile("inl %%dx, %%eax" : "+a"(answer.a), "+b"(answer.b), "+c"(answer.c), "+d"(answer.d)
                 : : "rsi", "rdi");  // some versions of QEMU cut these two in half
    return answer;
}

int mouse_start(void) {
    uint32_t left = ask(WAITING, 0).a & 0xffff;
    if (left > QUEUE)
        return 0;  // if nobody is there, all the bits are set
    while (left--)
        ask(TAKE, 1);  // these are from the last time
    ask(SWITCH, ON);
    if (ask(TAKE, 1).a != HELLO)
        return 0;
    ask(SWITCH, PLACES);
    return 1;
}

void mouse_stop(void) {
    ask(SWITCH, OFF);
}

// Skips all but the last of several moves, but stops where the button changed, so that no click gets lost.
int mouse_read(uint32_t *x, uint32_t *y, int *button) {
    int news = 0, before = *button;
    for (uint32_t left = ask(WAITING, 0).a; left >= 4 && left <= QUEUE && *button == before; left -= 4) {
        struct answer event = ask(TAKE, 4);
        if (event.a & DISTANCE)
            continue;
        *x = event.b;
        *y = event.c;
        *button = !!(event.a & LEFT);
        news = 1;
    }
    return news;
}
