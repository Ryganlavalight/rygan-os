// What programs without a window read and print. background.c and pages.c start them.
#include "program.h"

#define FIRST_ROOM PAGE       // for what it prints. It gets more when that's full,
#define MOST_ROOM  (1 << 20)  // up to this much. After that, the older half goes away

int64_t hidden_read(struct program *p, uint8_t *to, size_t size) {
    struct hidden *h = &p->hidden;
    const size_t left = h->input_size - h->input_at;
    size = size < left ? size : left;
    memcpy(to, h->input + h->input_at, size);
    h->input_at += size;
    return size;
}

// Makes room for at least one more byte. Without enough memory, the older half makes room, too.
static int make_room(struct hidden *h) {
    if (h->size < h->room)
        return 1;
    const size_t room = h->room ? h->room * 2 : FIRST_ROOM;
    char *bigger = room <= MOST_ROOM ? memory_take(room) : NULL;
    if (bigger) {
        memcpy(bigger, h->output, h->size);
        if (h->output)
            memory_give_back(h->output);
        h->output = bigger;
        h->room = room;
        return 1;
    }
    memmove(h->output, h->output + h->size / 2, h->size - h->size / 2);
    h->size -= h->size / 2;
    h->was_cut = 1;
    return h->room != 0;
}

int64_t hidden_write(struct program *p, const char *from, size_t size) {
    struct hidden *h = &p->hidden;
    HOLD(h->lock);
    for (size_t at = 0, some; at < size && make_room(h); at += some) {
        some = size - at < h->room - h->size ? size - at : h->room - h->size;
        memcpy(h->output + h->size, from + at, some);
        h->size += some;
    }
    h->is_new = 1;
    return size;
}
