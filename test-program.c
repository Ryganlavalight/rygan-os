// For test-programs.sh: a standard program that asks RYGAN for nonsense, and checks that it only gets what it should.
#include <errno.h>
#include <fcntl.h>
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/mman.h>
#include <sys/uio.h>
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

int main(int count, char **words) {
    char text[100] = "";
    if (count > 1 && !strcmp(words[1], "calculate")) {
        calculate(atof(words[2]));
        return 0;
    }
    if (count > 1 && !strcmp(words[1], "fetch")) {  // only RYGAN's own browser may do that
        ask(ASK_FETCH, 0, (uint64_t)"http://10.0.2.2/", 16, 0);
        printf("WRONG: it can use the network\n");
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

    CHECK(!fopen("private", "r") && errno == EACCES);  // nobody named this file behind the program
    CHECK(!fopen("private", "w"));
    CHECK(remove("private") == -1 && rename("private", "mine") == -1);
    CHECK(!fopen("test (program)", "r"));
    FILE *file = fopen("mine", "w");
    CHECK(file && fprintf(file, "%s", "one\ntwo\n") == 8 && !fclose(file));
    file = fopen("mine", "a+");
    CHECK(file && fputs("three\n", file) >= 0 && !fseek(file, 4, SEEK_SET) && fgets(text, 100, file) && !strcmp(text, "two\n"));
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
