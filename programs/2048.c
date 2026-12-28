// Push equal numbers together. Can you get to 2048?
#include "rygan.h"

#define SIZE   4   // numbers in a row
#define WIDE   12  // the size of one, in characters
#define HIGH   5
#define LEFT   ((80 - SIZE * WIDE) / 2)
#define TOP    2

static int board[SIZE][SIZE];  // 0 if nothing is there, or how often 2 got doubled, from 1 on
static uint32_t points;

static void draw_number(int column, int row, uint32_t number, uint32_t color) {
    do
        put(column--, row, '0' + number % 10, color);
    while (number /= 10);
}

static void draw(void) {
    static const uint32_t colors[] = { 0x333333, 0x999999, 0xdddddd, 0x5588ff, 0x44cccc, 0x44cc44, 0xaacc44, 0xcccc44,
                                       0xffaa33, 0xff7733, 0xff5555, 0xff55cc };
    for (int row = 0; row < SIZE * HIGH; row++)
        for (int column = 0; column < SIZE * WIDE; column++) {
            const int value = board[row / HIGH][column / WIDE], x = column % WIDE, y = row % HIGH;
            const int is_edge = (x < 2 || x > WIDE - 5 || !y || y == HIGH - 2) && x < WIDE - 2 && y < HIGH - 1;
            put(LEFT + column, TOP + row, is_edge ? '\xdb' : ' ', colors[value < 11 ? value : 11]);
        }
    for (int i = 0; i < SIZE * SIZE; i++) {
        const int value = board[i / SIZE][i % SIZE], digits = 1 + (value > 3) + (value > 6) + (value > 9) + (value > 13);
        if (value)
            draw_number(LEFT + i % SIZE * WIDE + 4 + digits / 2, TOP + i / SIZE * HIGH + 2, 1u << value, 0xffffff);
    }
    draw_number(LEFT + SIZE * WIDE, 0, points, 0xffffff);
}

static uint32_t random(uint32_t below) {
    static uint32_t state;
    state = (state + ticks()) * 1664525 + 1013904223;
    return (state >> 16) % below;
}

static void add_one(void) {
    int place, value = random(10) ? 1 : 2;
    do
        place = random(SIZE * SIZE);
    while (board[place / SIZE][place % SIZE]);
    board[place / SIZE][place % SIZE] = value;
}

// Pushes one line together, from its first place on. Returns whether something moved.
static int push(int *line[SIZE]) {
    int moved = 0, to = 0;
    for (int from = 1; from < SIZE; from++) {
        const int value = *line[from];
        if (!value)
            continue;
        *line[from] = 0;
        if (*line[to] == value) {
            points += 2u << value;
            ++*line[to++];
        } else {
            to += *line[to] != 0;
            *line[to] = value;
        }
        moved |= !*line[from];
    }
    return moved;
}

// Pushes everything to one side: 0 is left, 1 is right, 2 is up and 3 is down.
static int push_all(int side) {
    int moved = 0;
    for (int i = 0; i < SIZE; i++) {
        int *line[SIZE];
        for (int j = 0; j < SIZE; j++) {
            const int place = side % 2 ? SIZE - 1 - j : j;
            line[j] = side < 2 ? &board[i][place] : &board[place][i];
        }
        moved |= push(line);
    }
    return moved;
}

static int can_move(void) {
    for (int i = 0; i < SIZE * SIZE; i++) {
        const int x = i % SIZE, y = i / SIZE, value = board[y][x];
        if (!value || (x && board[y][x - 1] == value) || (y && board[y - 1][x] == value))
            return 1;
    }
    return 0;
}

static void play(void) {
    clear();
    print("                The arrow keys push the numbers.  Points:");
    points = 0;
    for (int i = 0; i < SIZE * SIZE; i++)
        board[i / SIZE][i % SIZE] = 0;
    add_one();
    add_one();
    for (draw(); can_move();) {
        const char k = key();
        const int side = k == KEY_LEFT ? 0 : k == KEY_RIGHT ? 1 : k == KEY_UP ? 2 : k == KEY_DOWN ? 3 : -1;
        if (side < 0) {
            sleep(1);
        } else if (push_all(side)) {
            add_one();
            draw();
        }
    }
}

void main(void) {
    if (columns() < 80 || rows() < TOP + SIZE * HIGH + 2) {
        print("2048 needs a bigger window.\n");
        return;
    }
    for (;;) {
        play();
        const char *text = "Nothing can move any more. Press Enter to play again.";
        for (int i = 0; text[i]; i++)
            put(14 + i, TOP + SIZE * HIGH + 1, text[i], 0xaaaaaa);
        while (key() != '\n')
            sleep(1);
    }
}
