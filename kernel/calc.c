// The calculator. It keeps a number as a whole one, and how many of its digits are decimals: 12.5 is 125 with 1 decimal.
// shortcut: only the basics with 18 digits, for more there is Lua in the store
#include "kernel.h"

#define MOST          999999999999999999  // 18 digits
#define MOST_DECIMALS 18
#define SHOWN         12                  // how many decimals you get to see
#define DEPTH         30                  // how many ( can be open, or the kernel would run out of stack space

struct number {
    int64_t digits;
    int decimals;
};

static const char *at;       // what's left of the question
static const char *problem;  // what's wrong with it, or NULL
static int depth;
static const char too_big[] = "That's too big. This calculator can handle numbers with 18 digits.\n";

static struct number sum(void);

static int64_t size_of(int64_t number) {
    return number < 0 ? -number : number;
}

static int fits(int64_t a, int64_t b) {  // whether a times b isn't too big
    return !a || size_of(b) <= MOST / size_of(a);
}

static void drop_decimal(struct number *n) {
    n->digits /= 10;
    n->decimals--;
}

static struct number tidy(struct number n) {
    while (n.decimals > MOST_DECIMALS || (n.decimals && n.digits % 10 == 0))
        drop_decimal(&n);
    return n;
}

static struct number times(struct number a, struct number b) {
    // The result can have 36 digits, so this takes the upper and the lower 9 of each number on their own.
    const int64_t half = 1000000000, a1 = size_of(a.digits) / half, a0 = size_of(a.digits) % half;
    const int64_t b1 = size_of(b.digits) / half, b0 = size_of(b.digits) % half;
    const int64_t middle = a1 * b0 + a0 * b1 + a0 * b0 / half;
    int64_t high = a1 * b1 + middle / half, low = middle % half * half + a0 * b0 % half;
    int decimals = a.decimals + b.decimals;
    for (; high && decimals; high /= 10, decimals--)
        low = low / 10 + high % 10 * (MOST / 10 + 1);
    if (high)
        problem = too_big;
    return tidy((struct number){ (a.digits < 0) == (b.digits < 0) ? low : -low, decimals });
}

static struct number plus(struct number a, struct number b) {
    while (a.decimals != b.decimals) {
        struct number *less = a.decimals < b.decimals ? &a : &b, *more = less == &a ? &b : &a;
        if (fits(less->digits, 10)) {
            less->digits *= 10;
            less->decimals++;
        } else {
            drop_decimal(more);
        }
    }
    struct number n = { a.digits + b.digits, a.decimals };
    if (size_of(n.digits) > MOST && n.decimals)
        drop_decimal(&n);
    if (size_of(n.digits) > MOST)
        problem = too_big;
    return tidy(n);
}

// Works like on paper: one digit after the other, from what's left.
static struct number divide(struct number a, struct number b) {
    if (!b.digits) {
        problem = "Nothing can be divided by 0.\n";
        return a;
    }
    uint64_t left = size_of(a.digits), by = size_of(b.digits);
    struct number n = { left / by, a.decimals - b.decimals };
    for (left %= by; (left || n.decimals < 0) && n.decimals < MOST_DECIMALS && fits(n.digits, 10); n.decimals++) {
        left *= 10;
        n.digits = n.digits * 10 + left / by;
        left %= by;
    }
    if (n.decimals < 0)
        problem = too_big;
    if ((a.digits < 0) != (b.digits < 0))
        n.digits = -n.digits;
    return tidy(n);
}

static char next(void) {
    while (*at == ' ')
        at++;
    return *at;
}

// Moves on if this comes next.
static int takes(char c) {
    int is_there = next() == c;
    at += is_there;
    return is_there;
}

static struct number read_number(void) {
    struct number n = { 0 };
    int digits = 0, has_point = 0;
    for (; (*at >= '0' && *at <= '9') || (*at == '.' && !has_point); at++) {
        if (*at == '.') {
            has_point = 1;
            continue;
        }
        digits++;
        if (!fits(n.digits, 10) || size_of(n.digits * 10) > MOST - 9) {
            problem = too_big;
            return n;
        }
        n.digits = n.digits * 10 + *at - '0';
        n.decimals += has_point;
    }
    if (!digits)
        problem = "Type something to work out, like: calc 3 * (4 + 5.5)\n";
    return tidy(n);
}

static struct number raise(struct number n, struct number to) {
    struct number result = { 1, 0 };
    if (to.decimals || size_of(to.digits) > 10000)
        problem = "The number after ^ has to be a whole one, and not too big.\n";
    for (int64_t i = 0; !problem && i < size_of(to.digits); i++)
        result = times(result, n);
    return problem || to.digits >= 0 ? result : divide((struct number){ 1, 0 }, result);
}

// A number or something in ( ), with a - before it, and with % or a power behind it.
static struct number value(void) {
    struct number n = { 0 };
    if (++depth > DEPTH)
        problem = "That goes too deep. Work it out in two steps.\n";
    if (problem)
        return n;
    if (takes('-')) {
        n = value();
        n.digits = -n.digits;
        depth--;
        return n;
    }
    if (takes('(')) {
        n = sum();
        if (!takes(')') && !problem)
            problem = "There is a ) missing.\n";
    } else {
        next();
        n = read_number();
    }
    while (!problem && takes('%'))
        n = divide(n, (struct number){ 100, 0 });
    if (!problem && takes('^'))
        n = raise(n, value());
    depth--;
    return n;
}

static struct number product(void) {
    struct number n = value();
    while (!problem) {
        if (takes('*') || takes('x'))
            n = times(n, value());
        else if (takes('/'))
            n = divide(n, value());
        else
            break;
    }
    return n;
}

static struct number sum(void) {
    struct number n = product();
    while (!problem && (next() == '+' || next() == '-')) {
        const int sign = *at++ == '-' ? -1 : 1;
        struct number other = product();
        other.digits *= sign;
        if (!problem)
            n = plus(n, other);
    }
    return n;
}

void calc_print(const char *question) {
    at = question;
    problem = NULL;
    depth = 0;
    struct number n = sum();
    if (!problem && next())
        problem = "RYGAN only knows + - * / ^ % and ( ), like: calc 3 * (4 + 5.5)\n";
    if (problem) {
        print(problem);
        return;
    }
    while (n.decimals > SHOWN + 1)
        drop_decimal(&n);
    if (n.decimals > SHOWN) {  // round the last one
        n.digits += n.digits < 0 ? -5 : 5;
        drop_decimal(&n);
    }
    n = tidy(n);
    char text[32] = "", *start = text + sizeof text - 1;
    uint64_t left = size_of(n.digits);
    for (int i = 0; i <= n.decimals || left; i++, left /= 10) {
        if (i && i == n.decimals)
            *--start = '.';
        *--start = '0' + left % 10;
    }
    if (n.digits < 0)
        *--start = '-';
    print(start);
    print("\n");
}
