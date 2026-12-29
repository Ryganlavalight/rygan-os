// A calculator with buttons. You can also use the keyboard.
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "rygan.h"

static double calculate(double a, char what, double b) {
    switch (what) {
    case '+': return a + b;
    case '-': return a - b;
    case '*': return a * b;
    case '/': return a / b;
    default:  return b;
    }
}

int main(void) {
    const char keys[] = "789/456*123-0.=+";
    char shown[24] = "0";  // the number at the top
    double result = 0;     // of everything before that
    char what = '=';       // what to do with these two
    int is_done = 1;       // 1 if the next digit starts a new number

    window("Calculator", 31, 23);
    button(0, 4, 15, 3, "Clear", 'c', 0x883333);
    button(16, 4, 15, 3, "Back", '\b', DARK);
    for (int i = 0; i < 16; i++) {
        char text[2] = { keys[i] };
        button(i % 4 * 8, 8 + i / 4 * 4, 7, 3, text, keys[i], keys[i] == '=' || i % 4 == 3 ? GREEN : DARK);
    }

    for (;;) {
        fill(0, 0, 31, 3, 0x222222);
        put_text(30 - strlen(shown), 1, shown, WHITE, 0x222222);

        char key = wait_key();
        size_t length = strlen(shown);
        if ((key >= '0' && key <= '9') || key == '.') {
            if (is_done || (key != '.' && !strcmp(shown, "0")))
                length = is_done = 0;
            if (length < 15 && !(key == '.' && length && strchr(shown, '.'))) {
                shown[length] = key;
                shown[length + 1] = 0;
            }
        } else if (strchr("+-*/=\n", key)) {
            if (!is_done)
                result = calculate(result, what, atof(shown));
            what = key;
            is_done = 1;
            snprintf(shown, sizeof shown, isfinite(result) ? "%.12g" : "not possible", result);
        } else if (key == '\b' && !is_done) {
            is_done = length == 1;
            strcpy(shown + length - 1, is_done ? "0" : "");
        } else if (key == 'c') {
            strcpy(shown, "0");
            result = 0;
            what = '=';
            is_done = 1;
        }
    }
}
