// Find the number that RYGAN is thinking of.
#include "rygan.h"

// Lets you type a number, until you press Enter. Returns 0 if you didn't.
static int read_number(void) {
    int number = 0;
    print("> ");
    for (char k; (k = key()) != '\n';) {
        if (k >= '0' && k <= '9' && number < 100) {
            number = number * 10 + k - '0';
            print((char[]){ k, 0 });
        }
        if (k == '\b' && number) {
            number = 0;
            print("\n> ");
        }
        if (!k)
            sleep(1);
    }
    print("\n");
    return number;
}

void main(void) {
    const int number = ticks() % 100 + 1;
    print("I'm thinking of a number from 1 to 100. Type your guess. Esc stops the game.\n");
    for (int guesses = 1;; guesses++) {
        int guess = read_number();
        if (guess == number) {
            print("That's it! You needed ");
            print_number(guesses);
            print(guesses == 1 ? " guess.\n" : " guesses.\n");
            return;
        }
        print(guess < number ? "It's higher.\n" : "It's lower.\n");
    }
}
