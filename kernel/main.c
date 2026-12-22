// RYGAN's kernel. Limine loads it into memory and jumps to kmain().
#include <stddef.h>
#include <stdint.h>
#include "font.h"
#include "limine.h"

#define COM1   0x3f8  // the first serial port, where the log goes
#define SCALE  2      // screen pixels per font dot: fits 80x25 characters on the VM's 1280x800 screen
#define CHAR_W (8 * SCALE)
#define CHAR_H (16 * SCALE)
#define BLACK  0x000000
#define WHITE  0xffffff

// What we ask Limine for. It finds these in the kernel file by their magic
// numbers and fills in the answers before kmain() starts.
__attribute__((used, section(".limine_requests_start")))
static volatile uint64_t requests_start[] = LIMINE_REQUESTS_START_MARKER;

__attribute__((used, section(".limine_requests")))
static volatile uint64_t base_revision[] = LIMINE_BASE_REVISION(6);

__attribute__((used, section(".limine_requests")))
static volatile struct limine_framebuffer_request screen_request = {
    .id = LIMINE_FRAMEBUFFER_REQUEST_ID,
};

__attribute__((used, section(".limine_requests_end")))
static volatile uint64_t requests_end[] = LIMINE_REQUESTS_END_MARKER;

static struct limine_framebuffer *screen;
static size_t column, row;

static void outb(uint16_t port, uint8_t value) {
    asm volatile("outb %0, %1" : : "a"(value), "Nd"(port));
}

static uint8_t inb(uint16_t port) {
    uint8_t value;
    asm volatile("inb %1, %0" : "=a"(value) : "Nd"(port));
    return value;
}

_Noreturn static void halt(void) {
    for (;;)
        asm volatile("hlt");
}

static volatile uint32_t *pixels_at(size_t x, size_t y) {
    return (uint32_t *)((uint8_t *)screen->address + y * screen->pitch) + x;
}

// shortcut: no baud rate setup, add it if RYGAN ever talks to a serial port outside a VM
static void serial_char(char c) {
    while (!(inb(COM1 + 5) & 0x20))  // wait until the port can take another byte
        ;
    outb(COM1, c);
}

// shortcut: text past the edge of the screen is dropped, add wrapping and scrolling when typing arrives in milestone 3
static void screen_char(char c) {
    if (c == '\n') {
        column = 0;
        row++;
        return;
    }
    size_t left = column++ * CHAR_W, upper = row * CHAR_H;
    if (left + CHAR_W > screen->width || upper + CHAR_H > screen->height)
        return;
    const uint8_t *glyph = font[(uint8_t)c];
    for (size_t y = 0; y < CHAR_H; y++) {
        volatile uint32_t *pixels = pixels_at(left, upper + y);
        for (size_t x = 0; x < CHAR_W; x++)
            pixels[x] = glyph[y / SCALE] & (0x80 >> (x / SCALE)) ? WHITE : BLACK;
    }
}

static void print(const char *text) {
    for (; *text; text++) {
        serial_char(*text);
        if (screen)
            screen_char(*text);
    }
}

void kmain(void) {
    struct limine_framebuffer_response *answer = screen_request.response;
    if (!LIMINE_BASE_REVISION_SUPPORTED(base_revision) || !answer || !answer->framebuffer_count
        || answer->framebuffers[0]->bpp != 32) {
        print("RYGAN can't start: Limine is too old or found no 32-bit screen\n");
        halt();
    }

    screen = answer->framebuffers[0];
    for (size_t y = 0; y < screen->height; y++)
        for (size_t x = 0; x < screen->width; x++)
            pixels_at(0, y)[x] = BLACK;

    print("Hello from RYGAN\n");
    halt();
}
