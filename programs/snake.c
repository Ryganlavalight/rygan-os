// Snake: eat the apples, and don't run into the wall or yourself.
#include "rygan.h"

// The field, in squares that are two characters wide.
#define WIDTH   40
#define HEIGHT  22
#define SQUARES (WIDTH * HEIGHT)
#define TOP     2  // there are two rows of text above it

enum { NOTHING, WALL, SNAKE, APPLE };

static uint8_t field[SQUARES];
static int path[SQUARES];  // where the snake's head has been, over and over from the start

static void set(int square, int thing) {
    static const char looks[][3] = { "  ", "\xb1\xb1", "\xdb\xdb", "\x11\x10" };  // see kernel/font.h
    static const uint32_t colors[] = { 0, 0x888888, 0x44cc44, 0xff5555 };
    field[square] = thing;
    for (int i = 0; i < 2; i++)
        put(square % WIDTH * 2 + i, TOP + square / WIDTH, looks[thing][i], colors[thing]);
}

// shortcut: never finds a place when the snake fills the whole field, end the game there if anyone gets close to 750 apples
static void place_apple(void) {
    static uint32_t random;
    int square;
    do {
        random = (random + ticks()) * 1664525 + 1013904223;
        square = (random >> 16) % SQUARES;
    } while (field[square] != NOTHING);
    set(square, APPLE);
}

// Returns how many apples the snake got.
static int play(void) {
    clear();
    print("Steer the snake to the apples with the arrow keys. Esc stops the game.");
    for (int square = 0; square < SQUARES; square++) {
        int x = square % WIDTH, y = square / WIDTH;
        set(square, !x || !y || x == WIDTH - 1 || y == HEIGHT - 1 ? WALL : NOTHING);
    }
    place_apple();

    int head = SQUARES / 2 + WIDTH / 4, step = 1, apples = 0, growing = 4, tail = 0;
    for (int moves = 0;; moves++) {
        sleep(apples < 45 ? 15 - apples / 5 : 6);  // it gets faster
        for (char k; (k = key());) {
            int turn = k == KEY_UP ? -WIDTH : k == KEY_DOWN ? WIDTH : k == KEY_LEFT ? -1 : k == KEY_RIGHT ? 1 : step;
            if (turn != step && turn != -step) {
                step = turn;
                break;  // the next key has to wait for the next move
            }
        }
        head += step;
        if (field[head] == APPLE) {
            apples++;
            growing++;
            place_apple();
        }
        if (growing)
            growing--;
        else
            set(path[tail++ % SQUARES], NOTHING);
        if (field[head] == WALL || field[head] == SNAKE)
            return apples;
        path[moves % SQUARES] = head;
        set(head, SNAKE);
    }
}

void main(void) {
    if (columns() < 2 * WIDTH || rows() < TOP + HEIGHT) {
        print("Snake needs a bigger screen.\n");
        return;
    }
    for (;;) {
        int apples = play();
        print("\nGame over. You got ");
        print_number(apples);
        print(apples == 1 ? " apple" : " apples");
        print(". Press Enter to play again.");
        while (key() != '\n')
            sleep(1);
    }
}
