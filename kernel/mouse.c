// The mouse. QEMU has a port that tells where your pointer is, which VMware made up for its own VMs. A normal mouse only
// tells how far it moved, so in a VM, RYGAN's pointer would drift away from yours. On a real PC, that's all there is.
#include "kernel.h"

#define PORT      0x5658
#define PASSWORD  0x564d5868  // nobody answers without it

// What to ask the port for. It keeps what happened in a queue of numbers.
#define TAKE      39          // some numbers from the queue
#define WAITING   40          // how many there are
#define SWITCH    41          // one of these:
#define ON        0x45414552
#define PLACES    0x53424152  // from now on it tells places instead of distances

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

// What the drivers for other mice have to say. Those may be interrupts, or jobs of their own.
static struct event {
    uint32_t x, y;
    int button, wheel;
} events[64];
static volatile uint8_t added, taken;
static int has_port;

void mouse_placed(uint32_t x, uint32_t y, int button, int wheel) {
    const uint64_t flags = interrupts_off();
    if ((uint8_t)(added - taken) < sizeof events / sizeof *events)
        events[added++ % (sizeof events / sizeof *events)] = (struct event){ x, y, button, wheel };
    interrupts_restore(flags);
}

// The pointer goes as many dots as the mouse says, and twice as many if it's fast. So it's exact, and it still gets everywhere.
// Some mice tell ten times in a tick how far they've gone.
void mouse_moved(int x, int y, int button, int wheel) {
    static int at_x = -1, at_y, far;
    static uint64_t since;
    uint32_t width, height;
    screen_size(&width, &height);
    if (at_x < 0) {
        at_x = width / 2;
        at_y = height / 2;
    }
    far = (ticks == since ? far : 0) + (x < 0 ? -x : x) + (y < 0 ? -y : y);
    since = ticks;
    const int times = far > 4 ? 2 : 1;
    at_x += x * times;
    at_y += y * times;
    at_x = at_x < 0 ? 0 : at_x >= (int)width ? (int)width - 1 : at_x;
    at_y = at_y < 0 ? 0 : at_y >= (int)height ? (int)height - 1 : at_y;
    mouse_placed((((uint32_t)at_x << 16) + width - 1) / width, (((uint32_t)at_y << 16) + height - 1) / height, button, wheel);
}

static int port_start(void) {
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

int mouse_start(void) {
    has_port = port_start();
    if (!uefi_is_here())
        return has_port;
    ps2_start(!has_port);  // with that port, QEMU would tell everything twice
    return 1;  // on a real PC, someone may plug in a mouse later
}

// Skips all but the last of several moves, but stops where the button changed, so that no click gets lost.
int mouse_read(uint32_t *x, uint32_t *y, int *button, int *wheel) {
    *wheel = 0;
    int news = 0, before = *button;
    for (; taken != added && *button == before; news = 1) {
        const struct event event = events[taken++ % (sizeof events / sizeof *events)];
        *x = event.x;
        *y = event.y;
        *button = event.button;
        *wheel += event.wheel;
    }
    for (uint32_t left = has_port ? ask(WAITING, 0).a : 0; left >= 4 && left <= QUEUE && *button == before; left -= 4) {
        struct answer event = ask(TAKE, 4);
        if (event.a & DISTANCE)
            continue;
        *x = event.b;
        *y = event.c;
        *button = !!(event.a & LEFT);
        *wheel += (int)event.d;
        news = 1;
    }
    return news;
}
