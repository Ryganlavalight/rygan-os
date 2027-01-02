// For test-programs.sh and test-console.sh: a standard program that asks RYGAN for nonsense, and checks that it only gets what it
// should. It can also show what it makes of keys and of the codes that move the cursor.
#include <errno.h>
#include <fcntl.h>
#include <math.h>
#include <poll.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/ioctl.h>
#include <sys/mman.h>
#include <sys/syscall.h>
#include <sys/uio.h>
#include <termios.h>
#include <time.h>
#include <unistd.h>
#include "programs/ask.h"

#define KERNEL ((char *)0xffffffff80000000)
#define CHECK(what) do if (!(what)) printf("WRONG: %s\n", #what); while (0)

// Calculates for a few seconds. Someone else's numbers would get mixed in if RYGAN didn't keep them apart.
static void calculate(double start) {
    double sum = 0, again = 0;
    for (time_t end = time(NULL) + 8; time(NULL) < end;) {
        sum = again = 0;
        for (int i = 1; i < 20000; i++)
            sum += sqrt(start * i);
        for (int i = 1; i < 20000; i++)
            again += sqrt(start * i);
        if (sum != again)
            break;
    }
    printf("%s with %g\n", sum == again ? "calculated right" : "WRONG", start);
}

// Shows every key as the numbers that it gets, up to a q.
static void show_keys(void) {
    struct pollfd keys = { .fd = 0, .events = POLLIN };
    for (unsigned char key = 0; key != 'q' && poll(&keys, 1, -1) == 1 && read(0, &key, 1) == 1;)
        dprintf(1, "%d ", key);
    CHECK(poll(&keys, 1, 50) == 0);
    fcntl(0, F_SETFL, O_NONBLOCK);
    char key;
    CHECK(read(0, &key, 1) == -1 && errno == EAGAIN);
    fcntl(0, F_SETFL, 0);
}

// Draws a picture with all kinds of codes, and after a key, the same one with text that only needs to be in the right places.
static void draw(void) {
    static const char colors[] = "\33[8H\33[1;31mred\33[m \33[7mswapped\33[27m \33[38;5;208;44mmixed\33[m \xe2\x94\x80";
    char key;
    dprintf(1, "\33[H\33[Jone\r\ntwo\r\nthree\r\nfour\r\nfive\r\nsix");
    dprintf(1, "\33[2;5r\33[5H\n\33[2H\33Mnew\33[3H\33[2M\33[L\33[r");  // rows that move: up, down, two away, and a new one
    dprintf(1, "\33[6;2H\33[2@\r\33[P\33[6;4H\33[X%s", colors);               // and the same for characters
    dprintf(1, "\33[10;80Hab\33[12;5H\0337\33[H\0338here\33[14Habcdefgh\33[14;3H\33[1K\33[3C\33[K\33[15Ha\tb");
    dprintf(1, "\33[25Hlast\33[25;80Hx\33[?25l\33[?1;2c\33]R\33(B");
    read(0, &key, 1);
    dprintf(1, "\33[2J\33[Hone\33[2Hnew\33[4Hfive\33[6;3Hi%s\33[10;80Ha\33[11Hb\33[12;5Hhere\33[14;4Hde", colors);
    dprintf(1, "\33[15Ha       b\33[25Hlast\33[25;80Hx");
    read(0, &key, 1);
}

// The same in a window of another size: the last rows have to scroll there, too, and nothing may be drawn below it.
static void draw_small(void) {
    char key;
    ask(ASK_WINDOW, (uint64_t)"small", 5, 20, 5);
    for (int i = 1; i <= 9; i++)
        dprintf(1, "%d\n", i);
    dprintf(1, "ready\33[2H\33[20M\33[20Lsecond\33[5Hlasty");
    read(0, &key, 1);
    dprintf(1, "\33[2J\33[H6\33[2Hsecond\33[5Hlasty");
    read(0, &key, 1);
}

int main(int count, char **words) {
    char text[100] = "";
    if (count > 1 && (!strcmp(words[1], "keys") || !strcmp(words[1], "draw") || !strcmp(words[1], "small"))) {
        struct termios before, now;
        CHECK(!tcgetattr(0, &before) && before.c_lflag & ICANON);
        now = before;
        cfmakeraw(&now);
        now.c_oflag = before.c_oflag;
        tcsetattr(0, TCSANOW, &now);
        *words[1] == 'k' ? show_keys() : *words[1] == 'd' ? draw() : draw_small();
        tcsetattr(0, TCSAFLUSH, &before);
        return 0;
    }
    if (count > 2 && !strcmp(words[1], "close")) {  // all of its window, so the file gets the number 0
        for (int i = 0; i < 3; i++)
            close(i);
        return open(words[2], O_RDWR | O_CREAT, 0666) || write(0, "written\n", 8) != 8;
    }
    if (count > 1 && !strcmp(words[1], "calculate")) {
        calculate(atof(words[2]));
        return 0;
    }
    if (count > 1 && !strcmp(words[1], "fetch")) {  // only RYGAN's own browser may do that
        ask(ASK_FETCH, 0, (uint64_t)"http://10.0.2.2/", 16, 0);
        printf("WRONG: it can use the network\n");
        return 0;
    }

    if (count > 1 && !strcmp(words[1], "window")) {  // of an impossible size, and with a text that isn't its own
        static const int sizes[][2] = { { 0, 0 }, { -5, -5 }, { 1 << 30, 1 << 30 }, { 12, 3 } };
        for (int i = 0; i < 4; i++) {
            ask(ASK_WINDOW, (uint64_t)"test window", 11, sizes[i][0], sizes[i][1]);
            const uint64_t columns = ask(ASK_COLUMNS, 0, 0, 0, 0), rows = ask(ASK_ROWS, 0, 0, 0, 0);
            CHECK(columns >= 10 && columns <= 160 && rows >= 1 && rows <= 50);
        }
        ask(ASK_WRITE, (uint64_t)"\xe2\x82", 2, 11, 0);  // the first part of a character
        ask(ASK_WRITE, (uint64_t)"outside", 7, (uint64_t)-1, 0);
        ask(ASK_WRITE, (uint64_t)KERNEL, 7, 0, 0);
        printf("WRONG: it can show the kernel's memory\n");
        return 0;
    }

    CHECK(write(1, KERNEL, 10) == -1 && errno == EFAULT);
    CHECK(write(1, text, (size_t)-1) == -1 && errno == EFAULT);
    CHECK(read(0, KERNEL, 10) == -1 && errno == EFAULT);
    CHECK(clock_gettime(CLOCK_REALTIME, (void *)(KERNEL + 0x1000)) == -1);
    CHECK(getentropy(KERNEL, 8) == -1);
    CHECK(writev(1, (void *)KERNEL, 1) == -1);
    CHECK(open(KERNEL, O_RDONLY) == -1);
    CHECK(mmap(KERNEL, 4096, 3, MAP_PRIVATE | MAP_ANONYMOUS | MAP_FIXED, -1, 0) == MAP_FAILED);
    munmap(KERNEL, 4096);
    CHECK(close(99) == -1 && read(99, text, 1) == -1);
    struct pollfd many[100] = { { .fd = -1 } };
    CHECK(poll((struct pollfd *)KERNEL, 1, 0) == -1 && !poll(many, 100, 0) && !poll(many, 1, 20));
    CHECK(ioctl(0, TCGETS, KERNEL) == -1 && ioctl(0, TCSETS, KERNEL) == -1 && ioctl(0, TIOCGWINSZ, KERNEL) == -1);
    CHECK(syscall(SYS_rt_sigaction, 2, 0, KERNEL, 8) == -1 && access(KERNEL, R_OK) == -1);
    CHECK(dup2(1, 99) == 99 && !close(99) && dup2(99, 1) == -1 && dup2(1, 20) == 20 && write(20, "", 0) == 0 && !close(20));
    CHECK(fcntl(1, F_DUPFD, 50) == 50 && !close(50) && ftruncate(1, 5) == -1 && lseek(1, 0, SEEK_SET) == -1);

    CHECK(!fopen("private", "r") && errno == EACCES);  // nobody named this file behind the program
    CHECK(!fopen("private", "w"));
    CHECK(remove("private") == -1 && rename("private", "mine") == -1);
    CHECK(!fopen("test (program)", "r"));
    FILE *file = fopen("mine", "w");
    CHECK(file && fprintf(file, "%s", "one\ntwo\n") == 8 && !fclose(file));
    file = fopen("mine", "a+");
    CHECK(file && fputs("three\n", file) >= 0 && !fseek(file, 4, SEEK_SET) && fgets(text, 100, file) && !strcmp(text, "two\n"));
    CHECK(file && ftruncate(fileno(file), 1LL << 50) == -1);
    // It stays open, and RYGAN has to save it.

    size_t blocks = 0;
    while (blocks < 1000 && malloc(1 << 20))
        blocks++;
    CHECK(blocks > 50 && blocks < 200);

    file = file ? file : stdout;
    fflush(file);
    printf("\x1b[31mred\x1b[0m, and the test is done\n");
    fflush(stdout);
    *(volatile char *)KERNEL = 0;
    printf("WRONG: it changed the kernel\n");
}
