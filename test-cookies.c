// Checks which cookies RYGAN keeps, and which website gets them. Run test-cookies.sh.
#include "kernel/cookies.c"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>

static char file[MOST + 1];
static size_t file_size;
static int is_there, failed;
static uint64_t now = 1798761600;  // January 1, 2027

char small(char c) { return c >= 'A' && c <= 'Z' ? c + 32 : c; }
char *digits(char *end, uint64_t number, int base) {
    do
        *--end = '0' + number % base;
    while (number /= base);
    return end;
}
char *job_hold(char *at) { return at; }
void job_let_go(char **at) { (void)at; }
void *memory_take(size_t bytes) { return calloc(1, bytes); }
void memory_give_back(void *block) { free(block); }
uint64_t clock_now(void) { return now; }
uint64_t clock_of(int year, int month, int day) {
    struct tm date = { .tm_year = year - 1900, .tm_mon = month - 1, .tm_mday = day };
    return timegm(&date);
}
int file_exists(const char *name) { return name && is_there; }
const char *file_load(const char *name, void *to, size_t room, size_t *length) {
    *length = file_exists(name) && file_size <= room ? file_size : 0;
    memcpy(to, file, *length);
    return NULL;
}
const char *file_save(const char *name, const char *text, size_t length) {
    is_there = name != NULL;
    memcpy(file, text, file_size = length);
    return NULL;
}

static struct wanted want(const char *from, int is_page) {
    struct wanted wanted = { .is_page = is_page };
    memcpy(wanted.from, from, strlen(from));
    return wanted;
}

// This address answers with these cookies. There's a page that asked for it, or only you.
static void answer_to(const char *from, int is_page, const char *address, const char *cookies) {
    const struct wanted wanted = want(from, is_page);
    static char answer[1 << 20];
    snprintf(answer, sizeof answer, "HTTP/1.1 200 OK\r\nServer: x\r\n%s\r\n\r\nset-cookie: no=1\r\n", cookies);
    cookies_take(answer, address, &wanted);
}

static void answer(const char *address, const char *cookies) {
    answer_to("", 1, address, cookies);
}

enum { A_PART, A_PAGE, A_FORM };

static void expect_from(const char *from, int kind, const char *address, const char *right) {
    const struct wanted wanted = want(from, kind != A_PART);
    char sent[MOST_SITE + 100] = "";
    *cookies_send(sent, address, &wanted, kind == A_FORM) = 0;
    char *text = *sent ? sent + sizeof "Cookie: " - 1 : sent;
    if (*sent)
        text[strlen(text) - 2] = 0;
    if (strlen(text) == strlen(right) && !memcmp(text, right, strlen(right)))
        return;
    printf("%s from \"%s\" gets \"%s\", but should get \"%s\"\n", address, from, text, right);
    failed = 1;
}

static void expect(const char *address, const char *right) {
    expect_from("", A_PAGE, address, right);
}

static void forget(void) {
    file_save("", "", 0);
    is_there = 0;
    has_file = 1;
}

static void test_websites(void) {
    answer("http://a.com/", "Set-Cookie: one=1");
    answer("http://www.a.com/", "set-cookie:two=2; Domain=a.com\r\nX: y\r\nSet-Cookie: three=3; domain=.A.com ; path=/");
    expect("http://a.com/", "one=1; two=2; three=3");
    expect("http://a.com:8000?x", "one=1; two=2; three=3");
    expect("http://A.com./", "one=1; two=2; three=3");
    expect("http://www.a.com/", "two=2; three=3");
    expect("http://x.y.a.com/", "two=2; three=3");
    expect("http://ba.com/", "");
    expect("http://a.com.b.com/", "");
    answer("http://www.b.co.uk/", "Set-Cookie: a=1; Domain=co.uk\r\nSet-Cookie: b=1; Domain=c.co.uk\r\nSet-Cookie: c=1; Domain=x.www.b.co.uk\r\n"
                                  "Set-Cookie: d=1; Domain=b.co.uk\r\nSet-Cookie: e=1; Domain=uk\r\nSet-Cookie: f=1; Domain=");
    expect("http://www.b.co.uk/", "d=1; f=1");
    expect("http://c.co.uk/", "");
    answer("http://me.github.io/", "Set-Cookie: a=1; Domain=github.io\r\nSet-Cookie: b=1; Domain=me.github.io");
    expect("http://me.github.io/", "b=1");
    expect("http://you.github.io/", "");
    answer("http://github.io/", "Set-Cookie: c=1; Domain=github.io");
    expect("http://github.io/", "c=1");
    expect("http://you.github.io/", "");
    answer("http://192.168.1.10:8000/", "Set-Cookie: a=1; Domain=168.1.10\r\nSet-Cookie: b=1; Domain=192.168.1.10");
    expect("http://192.168.1.10/", "b=1");
    expect("http://1.192.168.1.10/", "");
    answer("http://server/", "Set-Cookie: a=1; Domain=server");
    expect("http://server/", "a=1");
}

static void test_paths(void) {
    answer("http://a.com/shop/new?x=/y/z", "Set-Cookie: a=1\r\nSet-Cookie: b=2; Path=/\r\nSet-Cookie: c=3; Path=/shop/\r\nSet-Cookie: d=4; Path=shop");
    expect("http://a.com/shop/", "c=3; a=1; d=4; b=2");
    expect("http://a.com/shop", "a=1; d=4; b=2");
    expect("http://a.com/shop?x", "a=1; d=4; b=2");
    expect("http://a.com/shopping", "b=2");
    expect("http://a.com/Shop/", "b=2");
}

static void test_changes(void) {
    answer("http://a.com/", "Set-Cookie: a=1; Path=/x\r\nSet-Cookie: a=2; Path=/\r\nSet-Cookie: A=3; Path=/");
    answer("http://a.com/", "Set-Cookie: a=4; Path=/");
    expect("http://a.com/x", "a=1; A=3; a=4");
    answer("http://a.com/", "Set-Cookie: a=; Path=/; Max-Age=0\r\nSet-Cookie: A=; Path=/; Expires=Thu, 01 Jan 1970 00:00:00 GMT");
    expect("http://a.com/x", "a=1");
    answer("http://a.com/", "Set-Cookie: a=; Path=/x; Expires=Wed, 21 Oct 2099 07:28:00 GMT; Max-Age=-1");
    expect("http://a.com/x", "");
}

static void test_safety(void) {
    answer("http://a.com/", "Set-Cookie: a=1; Secure\r\nSet-Cookie: __Secure-b=1\r\nSet-Cookie: __Host-c=1; Path=/\r\nSet-Cookie: d=1; SameSite=None");
    expect("http://a.com/", "");
    answer("https://a.com/", "Set-Cookie: a=1; Secure; HttpOnly\r\nSet-Cookie: __Secure-b=1; secure\r\nSet-Cookie: __Host-c=1; Path=/; secure\r\n"
                             "Set-Cookie: __Host-d=1; Domain=a.com; Path=/; Secure\r\nSet-Cookie: __HOST-e=1; Path=/x; Secure\r\nSet-Cookie: f=1");
    expect("https://a.com/", "a=1; __Secure-b=1; __Host-c=1; f=1");
    expect("http://a.com/", "f=1");
    answer("http://a.com/", "Set-Cookie: a=2\r\nSet-Cookie: f=2");
    expect("https://a.com/", "a=1; __Secure-b=1; __Host-c=1; f=2");
}

static void test_strangers(void) {
    answer("https://a.com/", "Set-Cookie: s=1; SameSite=Strict\r\nSet-Cookie: l=1; SameSite=Lax\r\nSet-Cookie: n=1; SameSite=None; Secure");
    expect_from("https://www.a.com/x", A_PART, "https://a.com/", "s=1; l=1; n=1");
    expect_from("https://a.com/x", A_FORM, "https://a.com/", "s=1; l=1; n=1");
    expect_from("https://b.com/", A_PAGE, "https://a.com/", "l=1; n=1");
    expect_from("https://b.com/", A_FORM, "https://a.com/", "n=1");
    expect_from("https://b.com/", A_PART, "https://a.com/", "");
    answer_to("https://b.com/", 0, "https://a.com/", "Set-Cookie: x=1");
    answer_to("https://b.com/", 1, "https://a.com/", "Set-Cookie: y=1");
    expect("https://a.com/", "s=1; l=1; n=1; y=1");
}

static void test_dates(void) {
    static const char *const good[] = { "Fri, 01 Jan 2027 01:00:00 GMT", "Friday, 01-Jan-27 01:00:00 GMT", "Fri Jan  1 01:00:00 2027",
        "Fri, 1 january 2027 1:0:0 +0000", "Fri, 01-Jan-2027 01:00:00 UTC" };
    for (size_t i = 0; i < sizeof good / sizeof *good; i++) {
        const uint64_t date = read_date((struct part){ good[i], strlen(good[i]) });
        if (date != now + 3600) {
            printf("%s is %llu, not %llu\n", good[i], (unsigned long long)date, (unsigned long long)now + 3600);
            failed = 1;
        }
    }
    answer("http://a.com/", "Set-Cookie: a=1; Expires=Fri, 01 Jan 2027 01:00:00 GMT\r\nSet-Cookie: b=1; Expires=soon\r\nSet-Cookie: c=1; Max-Age=soon\r\n"
                            "Set-Cookie: d=1; Max-Age=7200\r\nSet-Cookie: e=1; Max-Age=99999999999999999999");
    expect("http://a.com/", "a=1; b=1; c=1; d=1; e=1");
    now += 3600;
    expect("http://a.com/", "b=1; c=1; d=1; e=1");
    now += MOST_TIME;
    expect("http://a.com/", "b=1; c=1");
    now = 1798761600;
}

static void test_file(void) {
    answer("http://a.com/", "Set-Cookie: a=1; Max-Age=3600\r\nSet-Cookie: b=1");
    cookies_save();
    const char right[] = "a.com\t---\t1798765200\t/\ta=1\n";
    if (file_size != sizeof right - 1 || memcmp(file, right, file_size)) {
        printf("The file has this in it:\n%.*s\n", (int)file_size, file);
        failed = 1;
    }
    cookies_end();
    expect("http://a.com/", "a=1");
    is_there = 0;  // you delete it
    expect("http://a.com/", "");
}

static void test_nonsense(void) {
    char text[MOST_ONE + 100] = "Set-Cookie: a=";
    memset(text + strlen(text), 'x', MOST_ONE);
    answer("http://a.com/", text);
    answer("http://a.com/", "Set-Cookie: a\tb=1\r\nSet-Cookie: a=\x01\r\nSet-Cookie: b\r\nSet-Cookie: =c\r\nSet-Cookie:\r\nSet-Cookie: d=1;\tPath=/\x7f\t; =; ;;");
    expect("http://a.com/", "");
    expect("http://a.com/\x7f", "d=1");
    for (int i = 0; i < 200; i++) {
        snprintf(text, sizeof text, "Set-Cookie: c%d=%01000d", i, i);
        answer("http://www.a.com/", text);
    }
    expect("http://a.com/", "");
    const struct wanted wanted = want("", 1);
    char sent[MOST_SITE + 100];
    const size_t length = cookies_send(sent, "http://www.a.com/", &wanted, 0) - sent;
    if (length > MOST_SITE || length < MOST_SITE - 2000) {
        printf("Too many cookies: %zu bytes\n", length);
        failed = 1;
    }
}

static void see(const char *address, const char *expected) {  // what the scripts of this page get to see
    char seen[1000];
    seen[cookies_show(seen, sizeof seen, address)] = 0;
    if (strcmp(seen, expected)) {
        printf("The scripts of %s see: %s\nbut they should see: %s\n", address, seen, expected);
        failed = 1;
    }
}

static void test_scripts(void) {
    answer("https://a.com/x/", "Set-Cookie: open=1\r\nSet-Cookie: hidden=1; HttpOnly\r\nSet-Cookie: other=1; Path=/y");
    see("https://a.com/x/page", "open=1");
    see("https://b.com/x/page", "");
    cookies_set("mine=2; path=/; max-age=60", "https://a.com/x/page");
    cookies_set("hidden=stolen", "https://a.com/x/page");
    cookies_set("secret=1; HttpOnly", "https://a.com/x/page");
    cookies_set("strange=1; domain=b.com", "https://a.com/x/page");
    see("https://a.com/x/page", "open=1; mine=2");
    see("https://b.com/", "");
    cookies_set("  open = 1 2 ; Max-Age = 5", "https://a.com/x/page");
    see("https://a.com/x/page", "open=1 2; mine=2");
    cookies_set("open=; expires=Thu, 01 Jan 1970 00:00:00 GMT", "https://a.com/x/page");
    see("https://a.com/x/page", "mine=2");
    see("https://a.com/", "mine=2");
    char little[8];              // there's only room for one of them
    cookies_set("more=3; path=/", "https://a.com/");
    if (cookies_show(little, sizeof little, "https://a.com/") != 0 || cookies_show(little, 0, "https://a.com/") != 0)
        printf("Cookies don't stay in their room\n"), failed = 1;
    now += 61;
    see("https://a.com/", "more=3");
}

// Many websites with random answers, for the memory checker.
static void test_random(void) {
    static const char *const words[] = { "Set-Cookie: ", "=", ";", "\r\n", "a", "b", " ", "\t", "Domain=", "Path=/", "/x", ".", "com", "a.com",
        "Max-Age=", "9", "-1", "Expires=", "1 Jan 2030 1:2:3", ":", "Secure", "__Host-", "SameSite=None", "Strict", "\n", "\xff", "xxxxxxxxxxxxxxxxxxxx" };
    static const char *const addresses[] = { "http://a.com/x/y?z", "https://b.a.com", "https://co.uk/", "http://.", "http://a.com.", "", "https://a:1/",
        "http://1.2.3.4/x" };
    srand(1);
    for (int i = 0; i < 10000; i++) {
        char text[1000] = "Set-Cookie: ";
        for (int words_left = rand() % 30; words_left; words_left--)
            strcat(text, words[rand() % (sizeof words / sizeof *words)]);
        const char *address = addresses[rand() % 8];
        answer_to(addresses[rand() % 8], rand() % 2, address, text);
        char sent[MOST_SITE + 100];
        const struct wanted wanted = want(addresses[rand() % 8], rand() % 2);
        cookies_send(sent, addresses[rand() % 8], &wanted, rand() % 2);
        cookies_set(text + 11, addresses[rand() % 8]);
        cookies_show(sent, rand() % MOST_SITE, addresses[rand() % 8]);
        now += rand() % 100;
        if (rand() % 100 == 0)
            cookies_save();
        if (strlen(jar) != size || size > MOST) {
            printf("The list is broken after %d answers\n", i);
            failed = 1;
            return;
        }
    }
}

int main(void) {
    static void (*const tests[])(void) = { test_websites, test_paths, test_changes, test_safety, test_strangers, test_dates, test_file,
        test_nonsense, test_scripts, test_random };
    for (size_t i = 0; i < sizeof tests / sizeof *tests; i++) {
        tests[i]();
        forget();
    }
    return failed;
}
