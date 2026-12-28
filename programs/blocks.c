// Falling blocks. Fill whole rows to make them go away.
#include "rygan.h"

#define WIDTH  10  // the field, in squares that are two characters wide
#define HEIGHT 21
#define LEFT   20  // the column where it starts
#define SHAPES 7

static const int8_t shapes[SHAPES][4][2] = {  // where the four squares are, from the one that everything turns around
    { { -1, 0 }, { 0, 0 }, { 1, 0 }, { 2, 0 } }, { { 0, 0 }, { 1, 0 }, { 0, 1 }, { 1, 1 } },
    { { -1, 0 }, { 0, 0 }, { 1, 0 }, { 0, 1 } }, { { -1, 0 }, { 0, 0 }, { 1, 0 }, { 1, 1 } },
    { { -1, 0 }, { 0, 0 }, { 1, 0 }, { -1, 1 } }, { { -1, 0 }, { 0, 0 }, { 0, 1 }, { 1, 1 } },
    { { 0, 0 }, { 1, 0 }, { -1, 1 }, { 0, 1 } },
};
static const uint32_t colors[SHAPES + 1] = { 0, 0x44cccc, 0xcccc44, 0xcc66cc, 0x5588ff, 0xffaa33, 0xff5555, 0x44cc44 };

static uint8_t field[HEIGHT][WIDTH];           // 0 if nothing is there, or else the number of a shape, from 1 on
static struct block { int shape, turns, x, y; } block, next;
static int rows_done;

static void find_square(const struct block *b, int i, int *x, int *y) {
    *x = shapes[b->shape][i][0];
    *y = shapes[b->shape][i][1];
    for (int turn = 0; turn < b->turns; turn++) {
        int old = *x;
        *x = -*y;
        *y = old;
    }
    *x += b->x;
    *y += b->y;
}

static int fits(struct block b) {
    for (int i = 0, x, y; i < 4; i++) {
        find_square(&b, i, &x, &y);
        if (x < 0 || x >= WIDTH || y >= HEIGHT || (y >= 0 && field[y][x]))
            return 0;
    }
    return 1;
}

static void draw_square(int x, int y, int shape) {
    put(LEFT + x * 2, y + 1, shape ? '\xdb' : '\xfa', shape ? colors[shape] : 0x444444);
    put(LEFT + x * 2 + 1, y + 1, shape ? '\xdb' : ' ', colors[shape]);
}

static void draw_block(const struct block *b, int shape) {
    for (int i = 0, x, y; i < 4; i++) {
        find_square(b, i, &x, &y);
        if (y >= 0)
            draw_square(x, y, shape);
    }
}

static void say(int column, int row, const char *text) {
    for (; *text; column++)
        put(column, row, *text++, 0xaaaaaa);
}

static void draw_field(void) {
    for (int y = 0; y < HEIGHT; y++) {
        for (int x = 0; x < WIDTH; x++)
            draw_square(x, y, field[y][x]);
        put(LEFT - 1, y + 1, '\xb3', 0x888888);
        put(LEFT + WIDTH * 2, y + 1, '\xb3', 0x888888);
    }
    for (int x = -1; x <= WIDTH * 2; x++)
        put(LEFT + x, HEIGHT + 1, x < 0 ? '\xc0' : x == WIDTH * 2 ? '\xd9' : '\xc4', 0x888888);
    char number[] = "Rows:    ";
    for (int i = 8, left = rows_done; i > 5 && (left || i == 8); i--, left /= 10)
        number[i] = '0' + left % 10;
    say(50, 8, number);
}

static struct block new_block(void) {
    static uint32_t random;
    random = (random + ticks()) * 1664525 + 1013904223;
    return (struct block){ .shape = (random >> 16) % SHAPES, .x = 17, .y = 3 };  // that's where the next one waits
}

static int take_next(void) {
    block = next;
    block.x = WIDTH / 2 - 1;
    block.y = 0;
    for (int x = 15; x < 20; x++)
        for (int y = 2; y < 6; y++)
            for (int i = 0; i < 2; i++)
                put(LEFT + x * 2 + i, y + 1, ' ', 0);
    next = new_block();
    draw_block(&next, next.shape + 1);
    return fits(block);
}

// The block has landed. This takes away the rows that are full now.
static void land(void) {
    for (int i = 0, x, y; i < 4; i++) {
        find_square(&block, i, &x, &y);
        if (y >= 0)
            field[y][x] = block.shape + 1;
    }
    for (int row = 0; row < HEIGHT; row++) {
        int count = 0;
        for (int x = 0; x < WIDTH; x++)
            count += field[row][x] != 0;
        for (int y = row; count == WIDTH && y >= 0; y--)
            for (int x = 0; x < WIDTH; x++)
                field[y][x] = y ? field[y - 1][x] : 0;
        rows_done += count == WIDTH;
    }
    draw_field();
}

// Moves the block if there is room. Returns 0 if there isn't.
static int try(struct block to) {
    if (!fits(to))
        return 0;
    draw_block(&block, 0);
    block = to;
    draw_block(&block, block.shape + 1);
    return 1;
}

static void play(void) {
    clear();
    for (int i = 0; i < WIDTH * HEIGHT; i++)
        field[i / WIDTH][i % WIDTH] = 0;
    rows_done = 0;
    say(50, 2, "Next:");
    say(50, 12, "Left, Right  move");
    say(50, 13, "Up           turn");
    say(50, 14, "Down         faster");
    say(50, 15, "Space        drop");
    say(50, 16, "Esc          stop");
    draw_field();
    next = new_block();
    while (take_next()) {
        draw_block(&block, block.shape + 1);
        for (int is_falling = 1, waited = 0; is_falling; waited++) {
            sleep(1);
            struct block to = block;
            for (char k; is_falling && (k = key()); to = block) {
                to.x += (k == KEY_RIGHT) - (k == KEY_LEFT);
                to.turns = k == KEY_UP && to.shape != 1 ? (to.turns + 1) % 4 : to.turns;  // 1 is the square one
                to.y += k == KEY_DOWN;
                for (; k == ' ' && try(to); to.y++)
                    is_falling = 0;
                if (is_falling)
                    try(to);
            }
            const int speed = rows_done < 80 ? 50 - rows_done / 2 : 10;  // it gets faster
            if (is_falling && waited >= speed) {
                waited = 0;
                to.y++;
                is_falling = try(to);
            }
        }
        land();
    }
}

void main(void) {
    if (columns() < 80 || rows() < HEIGHT + 3) {
        print("Blocks needs a bigger window.\n");
        return;
    }
    for (;;) {
        play();
        say(50, 19, "Game over.");
        say(50, 20, "Enter starts again.");
        while (key() != '\n')
            sleep(1);
    }
}
