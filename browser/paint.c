// Paints the page: backgrounds, borders, text, pictures and all that, in the right order.
#include "paint.h"
#include "picture.h"

// What "transform" does with a box. The matrix is for places on the page.
static struct matrix turned(struct matrix m, const struct turn *t, float w, float h) {
    struct matrix step = same_place;
    switch (t->kind) {
    case W_translate:
        step.e = length_of(t->x, w), step.f = length_of(t->y, h);
        break;
    case W_scale:
        step.a = t->a, step.d = t->b;
        break;
    case W_rotate:
        step = (struct matrix){ cosf(t->a), sinf(t->a), -sinf(t->a), cosf(t->a), 0, 0 };
        break;
    case W_skew:
        step.c = tanf(t->a), step.b = tanf(t->b);
        break;
    case W_matrix:
        step = (struct matrix){ t->a, t->b, t->c, t->d, length_of(t->x, w), length_of(t->y, h) };
        break;
    }
    return matrix_then(step, m);
}

int box_turns(const struct box *b, struct matrix *matrix) {
    const struct style *s = b->style;
    if ((!s->turn_count && !s->own_translate && !s->own_rotate && !s->own_scale) || b->kind == INLINE_BOX || b->kind == TEXT_BOX)
        return 0;
    const float x = b->page_x + length_of(s->turn_origin.x, b->w), y = b->page_y + length_of(s->turn_origin.y, b->h);
    struct matrix m = { 1, 0, 0, 1, x, y };
    const struct turn *first[] = { s->own_translate, s->own_rotate, s->own_scale };
    for (int i = 0; i < 3; i++)
        if (first[i])
            m = turned(m, first[i], b->w, b->h);
    for (int i = 0; i < s->turn_count; i++)
        m = turned(m, &s->turns[i], b->w, b->h);
    *matrix = matrix_then((struct matrix){ 1, 0, 0, 1, -x, -y }, m);
    return 1;
}
