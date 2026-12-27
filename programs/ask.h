// How a program asks RYGAN for something.
#pragma once
#include <stdint.h>
#include "calls.h"

// Interrupts the program, so that RYGAN takes over and answers.
static inline uint64_t ask(uint64_t what, uint64_t a, uint64_t b, uint64_t c, uint64_t d) {
    register uint64_t fourth asm("r8") = d;
    asm volatile("int %1" : "+a"(what) : "i"(ASK), "D"(a), "S"(b), "d"(c), "r"(fourth) : "memory");
    return what;
}
