// What the parts of the kernel offer each other.
#pragma once
#include <stdatomic.h>           // RYGAN's own compiler keeps __atomic_compare_exchange_n() in here
#include <stddef.h>
#include <stdint.h>
#include "../programs/address.h"
#include "../programs/calls.h"
#include "../programs/colors.h"

#define PAGE 4096                // the processor manages memory in pieces of this many bytes
#define SECTOR 512               // and the disk works in these
#define CD_SECTOR 2048           // or these, if it's a CD
#define LINE_SIZE 200            // the longest line that you can type, which is a few rows, with a 0 at the end
#define VERSION "5.0"
#define WHATS_NEW "A Linux window, an AI, a lock for the disk and our own language. Try: learn"  // up to 75 letters fit in one line
#ifdef BASE                      // the version from a CD that this one is made from. When RYGAN builds one, it says which
#define IS_YOURS 1
#else
#define IS_YOURS 0
#define BASE VERSION
#endif

struct text;                     // see screen.c below
struct connection;               // see tcp.c below
struct program;                  // see program.h
struct secure;                   // see secure.c below

// ai.c: for the app with the AI, which is the program AI
#define AI "ai"
struct ai_made;
void ai_start(void);             // puts the app on disks from before there was one
void ai_problem(const char *file, size_t line, const char *what);  // remembers what went wrong, so that the AI can explain it. The line
                                 // is 0 if nobody knows it, and the file may be empty
void ai_crash(const char *program, const char *what);  // the same for a program. Its code may be on the disk
uint64_t ai_asks(struct program *p, int number, uint64_t what, uint64_t a, uint64_t b, uint64_t c);

// background.c
void background_start(void);     // from now on, programs start at the times in the list
void background_run(const char *line);  // starts this one right now, without a window
void background_schedule(const char *when, const char *line);  // puts it into the list. Without a time, it shows the list

// calc.c
void calc_print(const char *question);  // the answer to something like 3 * (4 + 5.5)

// card.c
#define PACKET 1514              // the longest one there can be, in bytes
int card_start(uint8_t mac[6]);  // finds out the card's own address. 0 if there is no card
int card_send(const uint8_t *packet, size_t length);  // 0 if the card is too busy
size_t card_receive(uint8_t packet[PACKET]);  // returns how long the next packet is, or 0 if there is none

// clock.c
uint32_t clock_date(uint32_t *seconds);  // how many days it is since the year 0, and how many seconds since midnight, in UTC
void clock_start(void);          // finds out which time zone you have picked
const char *clock_time(char text[9]);  // writes something like "2:35 PM" and returns where it starts
void clock_print(void);          // with the date
void clock_print_calendar(const char *month, int year);  // the month is a name or a number, or empty for the current one
void clock_set_zone(const char *name);  // prints them all if the name is empty
const char *clock_zone(size_t number);  // the name of this time zone, or NULL after the last one
int clock_is_zone(size_t number);  // whether it's yours
const char *clock_zone_time(size_t number, char text[9]);  // like clock_time(), but there
const char *clock_use_zone(size_t number);  // makes it yours. Returns why RYGAN can't remember that, or NULL
uint64_t clock_now(void);        // how many seconds it is since 1970 in UTC, like Linux counts them
uint64_t time_now(void);         // the same in billionths of a second
int64_t clock_minutes(void);     // since the year 0, where you are
uint64_t clock_of(int year, int month, int day);  // the same for the start of any day from then on
#define CLOCK_DAY 20
void clock_say(char text[CLOCK_DAY], uint64_t when);  // writes something like "Jan 2, 5:08 AM", or "Jan 2, 2026" for other years
uint32_t clock_for_zip(uint64_t when);  // how ZIP files have it
#define CLOCK_SETTING 24
void clock_setting(char text[CLOCK_SETTING], int is_browser);  // the time zone, for standard programs

// compiler.c
size_t compiler_ending(const char *name);  // how long the .c or .ry at its end is, or 0 if this isn't code that can run
void compiler_learn(const char *number);   // opens this lesson about Ry in the editor
void compiler_run(const char *files);  // turns C code or Ry into a program
void compiler_try(const char *file, const char *typed);  // and starts it, too. If there's a mistake, the editor shows it
int compiler_make(const char *file, struct ai_made *made);  // the same for the AI. Returns what ASK_MAKE does
extern volatile int compiler_is_quiet;  // what it prints is only for the AI
void compiler_says(char c);      // for everything that the compiler prints
int compiler_may_write(const char *name);  // whether it may put this file into the folder with your own RYGAN
#define CODES "code/"            // the folder with your own copy of RYGAN's code. Each version has a folder in there, too
#define CODE CODES BASE "/"
void compiler_build(const char *what);  // turns that into a RYGAN, which starts from then on. "all" makes everything new, and
                                 // otherwise it's only the kernel. "cd" makes a CD of it, and "undo" goes back to the last CD's

// desktop.c
const char *desktop_start(void); // from now on print() writes in a window. Returns why there is no desktop, or NULL

// The next one opens a window for a program and returns what it can write on, or NULL if there isn't enough memory. Without a
// desktop, that's the terminal. If `fills` is 1, the window fills the screen until someone wants it to be this small.
struct text *desktop_open(int number, const char *name, size_t columns, size_t rows, int fills);
void desktop_size(int number, size_t columns, size_t rows);  // gives the window of the current job's program another size
#define DESKTOP_TEXT(rows) ((rows) * 81)  // 80 characters and the end of the line
size_t desktop_text(char *to, size_t rows);  // what the terminal's last rows say, with room for that many of 80 characters. Returns how long it is
int desktop_is_front(int number);  // whether the window of this program is the one at the front
void desktop_edit(void);         // brings the editor to the front
void desktop_terminal(void);     // or the terminal
void desktop_files(void);        // or the Files app
struct look {                    // colors for the desktop:
    uint32_t panel, name, lit;   // the dark dots of the wallpaper, those of RYGAN's name on it, and the icons
};
void desktop_colors(const struct look *look, uint32_t window);  // that one is for the window at the front, the taskbar and the menu
void desktop_background(uint32_t *dots);  // a picture as big as the screen, in a block of memory that belongs to the desktop from
                                 // then on. NULL is RYGAN's name

void desktop_ready(void);        // the colors and the background are there, so RYGAN can show how it starts

// disk.c
extern uint32_t disk_sectors;    // how many there are
int disk_start(void);            // 0 if there is no hard disk
void disk_in_memory(uint32_t sector);  // takes the disk that starts with this sector of the CD in the memory
int disk_read_plain(uint32_t sector, void *to, uint32_t count);  // as it is on the disk. 0 if the disk failed, like the next one
int disk_write_plain(uint32_t sector, const void *from, uint32_t count);  // it's safely on the disk afterwards
int cd_read(uint32_t sector, void *to, uint32_t count);  // 0 if there is no CD in the drive, or it can't be read

// editor.c
extern struct text *editor_page;  // where the text is shown, or NULL if there is no desktop
extern char clipboard[];         // what was copied last
extern size_t clipboard_length;
void clipboard_set(const char *from, size_t size);
void editor_start(void);
void editor_key(char key);
void editor_click(size_t column, size_t row, int selects);  // selects is 1 if the button was already down
void editor_scroll(int rows);
void editor_show(void);          // if something changed
void editor_save(void);          // right now, if there is something that isn't saved yet
void editor_open(const char *file);
void editor_follow(const char *old, const char *new);  // for when a file or folder got a new name
const char *editor_name(void);   // of the file that's open
void editor_mistake(const char *file, size_t line, const char *what);  // goes there. The line is 0 if nobody knows it
void editor_done(void);          // for when the terminal has done what someone wanted from it

// filer.c
extern struct text *filer_page;
enum { FILER_STAYS, FILER_EDITOR, FILER_TERMINAL, FILER_PROGRAM };  // which app should come to the front now. The last one, with a number
                                 // added to it, is that program
int filer_click(size_t column, size_t row);  // returns one of these, like the next one
int filer_key(char key);
void filer_scroll(int rows);
void filer_show(void);
void filer_ask(int program);     // lets someone choose a file for this program, or for none any more if it's -1. Or for this app:
#define FOR_SETTINGS PROGRAMS
const char *filer_title(void);   // of its window

// files.c
#define FILES     4096           // the most there can be
#define NAME_ROOM 104            // for the name of a file with all its folders, and a 0 at the end
#define SETTINGS  "settings/"    // the folder with what RYGAN remembers for itself
#define OWN       "rygan/"       // the folder with RYGAN itself. Only an update or compiler_build() changes something in there
#define NOT_YOURS "That's a part of RYGAN itself, so it has to stay as it is.\n"
#define HOME      OWN BASE "/"   // each version has a folder of its own, with what starts it, its browser, compiler and code
#define YOURS     " (yours)"     // comes after the name of a version if it's one that you have built
#define YOUR_HOME OWN BASE YOURS "/"  // the folder of that one. What isn't in there comes from HOME
struct item {                    // in a folder
    char name[NAME_ROOM];        // with a / at the end if it's a folder itself
    uint64_t size;
    uint64_t when;               // it went into the trash, or something else took its place. Only for the lists of those
};
void files_start(void);          // also prints what it found
void files_update(void);         // copies RYGAN to the disk if there's another CD than the last time
void files_print(const char *folder);  // the outermost one if the name is empty
size_t folder_list(const char *folder, struct item items[FILES]);  // returns how many there are. The folder ends with a /
int files_next(size_t *place, char name[NAME_ROOM]);  // goes through all files, from place 0 on. 0 after the last one
int file_exists(const char *name);
const char *files_lock(void);    // puts what lock_make() made on the disk, and encrypts everything if the disk had no lock
const char *files_unlock(void);
const char *files_problem(void);  // why there are no files, or NULL
int files_stay(void);            // 0 if they're only in the memory, or nowhere
const char *file_add(const char *name, const char *text, size_t length);  // these return what went wrong, or NULL
const char *file_save(const char *name, const char *text, size_t length);  // in place of what was in the file
const char *file_replace(const char *name, const char *text, size_t length);  // the same, but what was in there always stays as an
                                 // older version, and not only once every few minutes
const char *file_print(const char *name);
const char *file_new(const char *name);  // an empty one
const char *file_delete(const char *name, int with_contents);  // for good. Or a folder, and everything in it if that's 1
const char *file_trash(const char *name, int with_contents);  // the same, but it can come back if it's one of your own files
int file_is_yours(const char *name);  // and not one that RYGAN or a program from Linux works with
size_t trash_list(struct item items[FILES]);  // what has been deleted, with the newest first. Returns how many there are
const char *trash_restore(uint64_t when);  // brings back what was deleted then. There's only one thing for each time
const char *trash_delete(uint64_t when);  // deletes it for good, or everything in the trash if that's 0
size_t older_list(const char *name, struct item items[FILES]);  // what was in this file before, also with the newest first
const char *older_restore(const char *name, uint64_t when);  // what's in the file now becomes an older version
uint64_t file_changed(const char *name);  // when, like clock_now(). 0 if nobody knows
const char *file_move(const char *from, const char *to, int keep);  // gives it a new name, or makes a copy if keep is 1
const char *folder_add(const char *name);
const char *folder_from_cd(const char *folder);  // makes it the same as on RYGAN's CD
const char *file_update(uint8_t *cd, size_t size);  // copies a newer RYGAN to the disk. Its whole CD is in the memory
const char *file_of_rygan(const char *name, uint8_t **to, size_t *size);  // from the disk, or from the CD if it isn't there. It
                                 // goes straight into a block of memory
const char *file_load(const char *name, void *to, size_t room, size_t *size);  // a file that isn't there counts as empty
const char *file_build(const char *name, const char *data, size_t size);  // saves a part of the RYGAN that you build. The last
                                 // one is the file that starts it. From then on, the one from the CD is number 2 in the menu
const char *file_unbuild(void);  // deletes all of that again
extern volatile uint64_t file_changes;  // how many there have been
const char *file_room(const char *name, uint64_t size);  // a new file of this size. What's in there is left over from older ones
int file_piece(const char *name, uint64_t at, void *data, size_t size, int writes);  // reads or writes whole sectors of a file, without
                                 // making a new one. 0 if that didn't work
uint64_t files_left(void);       // how many bytes of the disk nobody uses
int files_are_busy(void);        // whether you'd have to wait for them right now
uint64_t files_size(uint64_t *count);  // how many bytes all the files have together
char small(char c);              // if it's a capital, this is the small letter
int begins(const char *text, const char *start);  // whether it does. Capitals don't matter
int ends_with(const char *text, const char *end);  // here they do, like in the next one
int same(const char *a, const char *b);
void shorten(char *name);        // a folder with /.. behind it leads back to where that folder is, so this takes out both

// friends.c
void friends_start(void);        // finds out this RYGAN's name
void friends_name(const char *name);  // gives it another one, or shows it if that's empty
void friends_print(void);        // the other RYGANs on this network
const char *friends_news(void);  // who wrote something that no program has read yet, or nothing
#define FRIENDS_PORT 7469        // where they listen. The next two are for network.c, which holds network_lock
void friends_receive(uint32_t from, const uint8_t *data, size_t length);
void friends_tick(void);
void friends_answer(struct connection *c, const char *request);  // to another RYGAN
uint64_t friends_asks(struct program *p, int number, uint64_t what, uint64_t a, uint64_t b, uint64_t c);
void friends_get_file(int program, const char *name);  // what someone has chosen for it, or NULL if it's nothing
void friends_end(int program);   // it has ended

// interrupts.c
extern volatile uint64_t ticks;  // timer ticks since the kernel started
void interrupts_start(void);
void timer_start(void);          // the keyboard works from then on, too
const char *uptime(char text[32]);  // writes something like "0:01:23" and returns where it starts
#define NOT_ITS_MEMORY "It used memory that doesn't belong to it."
#define UNKNOWN_WISH   "It asked RYGAN for something that doesn't exist."
struct regs {                    // what the processor was working with when it left a program. The last five are where it goes on
    uint64_t r15, r14, r13, r12, rbp, rbx, r11, r10, r9, r8, rdi, rsi, rdx, rcx, rax, number, error, code, segment, flags, stack, stack_segment;
};
void regs_start(struct regs *regs, uint64_t code, uint64_t stack);  // for a program that starts there
const char *program_enter(const struct regs *regs);  // runs a program, and returns why it crashed or NULL
_Noreturn void program_end(const char *problem);           // makes program_enter() return this
uint64_t interrupts_swap_stack(uint64_t stack);  // sets where the processor goes when it interrupts a program
void set_register(uint32_t number, uint64_t value);  // one of the processor's special ones

// intro.c
int intro_show(uint32_t *canvas, const uint32_t *desktop, const struct look *look, int age);  // what belongs on the screen so many ticks
                                 // after the start. Both pictures are as big as the screen, and the first one is empty before the first
                                 // call. Returns 0 if it's over
int intro_is_name(uint32_t column, uint32_t row, uint32_t rows);  // whether this dot of the wallpaper is a part of RYGAN's name. There
                                 // are so many rows

// jobs.c
int job_start(void (*work)(void), struct program *program);  // work() runs next to the other jobs from now on, and must never
                                 // return. 0 if there isn't enough memory
struct program *job_program(void);  // the one that the current job was started for
_Noreturn void job_end(void);
void job_sleep(uint64_t count);  // lets the other jobs run for this many ticks
void job_tick(void);             // for the timer: gives the next job its turn
int job_stay(int stays);         // if it's 1, the timer doesn't do that to the current job. Returns what it was before
void job_wait(void);             // lets the other jobs run until one of them calls job_wake(), or for a tick
void job_wake(void);
extern uint64_t idle_cycles;     // how long the processor had nothing to do
char *job_hold(char *lock);      // waits until no other job has it
void job_let_go(char **lock);
#define HOLD(lock) char *held __attribute__((cleanup(job_let_go))) = job_hold(&lock)  // up to the end of this { }

// keyboard.c
#define KEY_F(n) ((char)((' ' + (n)) | KEY_SHIFT))  // F1 to F12, but not F5 and F6. No other key gives these numbers
enum { FOR_TERMINAL, FOR_DESKTOP };  // who a key is for
extern volatile int keyboard_for;     // who gets those that are typed from now on
void keyboard_code(uint8_t code);  // for one press or release, with interrupts off. This is a byte that an old keyboard sends then
char keyboard_read(int whose);   // the next character or arrow key, or 0 if there is none
void keyboard_type(const char *text);  // as if someone typed this in the terminal
int keyboard_held(uint8_t key);  // whether it's down, or was since the last time that someone asked
extern volatile int keyboard_used;    // 1 after the first key
extern volatile int keyboard_escape;  // 1 after someone pressed Esc in the terminal

// line.c
void line_start(void);           // finds out what you typed the last time
int line_secret(const char *question, char *to, size_t room);  // lets you type a password. 0 if you pressed Esc
char *line_read(void);           // lets you type a line and change it, until you press Enter
void line_print_history(void);
void line_suggest(const char *word);  // for shell_suggest(): this may be the whole word

// lists.c
#define LIST_ROOM (9 * SECTOR)
const char *list_load(const char *file, char text[LIST_ROOM]);  // these return what went wrong, or NULL. An empty list is fine
const char *list_add(const char *file, const char *first, const char *rest);  // one more line, made of these two
const char *list_remove(const char *file, int number);  // the first one is 1
int list_next(const char **at, char line[LINE_SIZE]);  // the next line in that text. 0 after the last one
void list_print(const char *file, const char *if_empty);

// lock.c. Only files.c uses most of this, and it has to hold its own lock for that
int disk_read(uint32_t sector, void *to, uint32_t count);  // like those in disk.c, but encrypted if the disk has a lock. Everything
int disk_write(uint32_t sector, const void *from, uint32_t count);  // goes through these, except for what the bootloader reads
#ifndef LOCK_SECTORS             // test-safe.c takes fewer
#define LOCK_SECTORS 2050        // what the lock needs for itself
#endif
const char *lock_open(uint64_t place);  // asks for the password until it's right. Returns what's wrong with the disk, or NULL
int lock_make(const char *password);  // makes the key for a disk, or encrypts the one it has with a new password. 0 if there isn't
                                 // enough memory. It isn't on the disk yet
int lock_put(uint64_t place);    // puts it there. These return 0 if the disk failed
int lock_take_away(void);        // from now on, lock_go_on() decrypts
int lock_go_on(uint64_t end);    // encrypts the next sectors, but none from `end` on
int lock_skip(uint64_t end);     // leaves those before this one as they are
uint64_t lock_place(void);       // up to where it's done
int lock_opens(void);            // whether the lock is on its way out
void lock_forget(void);          // once it's gone
void lock_command(const char *word);

// main.c
extern uint8_t stack[];          // the kernel's. Nothing is in its first page, and a full stack crashes RYGAN there

// memory.c
extern uint8_t *memory_window;   // the kernel sees all of the VM's memory from this address on
extern size_t memory_total, memory_left;  // in bytes
extern struct cd_response *memory_cd;  // RYGAN's CD if the bootloader has loaded it, see cd.h. NULL once that has been given back
int memory_start(void);          // 0 if the bootloader didn't say where the memory is
int memory_test(void);           // 1 if it passes
void memory_print(void);         // how much there is and how much is free
void *memory_take(size_t bytes); // a block filled with zeros, or NULL if there isn't enough left
void memory_give_back(void *block);
int memory_share(void *page);    // now someone else uses this block of one page, too, and has to give it back. 0 if there are too many
int memory_users(const void *page);  // how many that are
void *memory_take_small(size_t bytes);  // these two are for blocks that are smaller than a page, but bigger ones work, too
void memory_give_back_small(void *block);  // or NULL
void *memory_device(uint64_t place, size_t bytes);  // makes a device's memory visible, or returns NULL
void memory_hide(void *page);    // from now on, RYGAN crashes if it uses this page of its own
void *memset(void *to, int value, size_t count);
void *memcpy(void *to, const void *from, size_t count);
void *memmove(void *to, const void *from, size_t count);  // the two may overlap
int memcmp(const void *a, const void *b, size_t count);
size_t strlen(const char *text);

// monitor.c
void monitor_show(struct text *page);  // writes everything anew. Has to be called once a second

// mouse.c
int mouse_start(void);           // 0 if there is no mouse, and there won't be one
void mouse_moved(int x, int y, int button, int wheel);  // for drivers: so many dots to the right and down
void mouse_placed(uint32_t x, uint32_t y, int button, int wheel);  // or to this place, counted like in the next one
int mouse_read(uint32_t *x, uint32_t *y, int *button, int *wheel);  // 1 if there is news. The right and bottom edges are at
                                 // 65536, and the wheel's steps are negative when it turns up

// network.c
#define TCP_PACKET 6
extern char network_lock;        // hold it for everything up to network_send(), and for all of tcp.c
extern uint8_t *const network_out;  // where to put what network_send() sends
uint16_t get16(const uint8_t *at);  // numbers in packets start with their biggest part
uint32_t get32(const uint8_t *at);
void put16(uint8_t *at, uint16_t number);
void put32(uint8_t *at, uint32_t number);
uint16_t network_checksum(uint32_t other, int kind, const uint8_t *data, size_t length);  // 0 if it's right already
int network_send(uint32_t to, int kind, size_t length);  // 0 if it isn't on its way, so write it again soon
uint32_t network_name_server(void);
int network_tell(uint32_t to, int kind, uint16_t from_port, uint16_t to_port, const void *data, size_t length);  // sends a packet of
                                 // one of these two kinds. Only UDP has ports. 0 is like for network_send()
enum { PING_PACKET = 1, UDP_PACKET = 17 };
void sockets_receive(int kind, uint32_t from, uint16_t from_port, uint16_t port, const uint8_t *data, size_t length);  // in sockets.c
#define NAME_PORT 53
#define LOCAL     0x7f000001     // the address of everyone's own PC. There, NAME_PORT leads to the name server
void network_shout(uint16_t port, const void *data, size_t length);  // to everyone on this network
uint32_t network_number(void);  // the end of the card's own address, which hardly any other one at home has
uint32_t network_address(void);  // RYGAN's own, or 0
int network_is_near(uint32_t other);  // whether that's another computer on this network
void network_start(void);        // also prints whether there is a network card
void network_print(void);
void network_print_address(uint32_t number);
void network_print_website(void);  // its address
const char *network_problem(void);  // why there is no network, or NULL
const char *network_find(const char *name, uint32_t *found, const volatile int *stop);  // looks up an address. Returns what
                                 // went wrong, or NULL. If *stop turns 1, it gives up
void network_ping(const char *name);

// pc.c
void pc_open(void);              // shows the code for the page where your PC gets at your files
void pc_close(void);
void pc_answer(struct connection *c, const char *request);

// pci.c
#define PCI_COMMAND 4            // this register says what a device may do:
#define PCI_PORTS   1            // answer at its ports,
#define PCI_MEMORY  2            // answer at its place in memory,
#define PCI_MASTER  4            // and use the PC's memory by itself
#define PCI_KIND    8            // this one says what it is
#define PCI_PLACE   16           // and from this one on, where it answers
#define PCI_MOST    128
extern uint32_t pci_list[PCI_MOST];  // the devices. A chip can be up to 8, and those have numbers next to each other
extern int pci_count;
void pci_start(void);            // finds them
int pci_find(uint32_t what, uint32_t mask, uint32_t value, int from);  // the next one in the list where this register has that
                                 // value. Only the bits in the mask count. -1 if there is none
uint32_t pci(uint32_t device, uint32_t what);  // reads a register
void pci_set(uint32_t device, uint32_t what, uint32_t value);
void pci_allow(uint32_t device, uint32_t what);
uint64_t pci_place(uint32_t device, uint32_t what);  // the place in such a register, without the bits that say what kind it is
void pci_print(void);            // what's in the list
void print_numbers(uint16_t maker, uint16_t product);  // those that every device has, like 8086:100e

// programs.c
#define PROGRAM_ENDING " (program)"  // of the names of their files
void programs_start(const char *only);  // copies the programs from the ISO to a new disk, or only this one if it isn't NULL
const char *program_save(const char *file, const char *data, size_t size);  // like file_save()
#define PROGRAMS 4               // how many can run at the same time
int program_run(const char *name, const char *typed);  // starts it, in a window of its own. Returns 0 if there is none, and -1
                                 // if that didn't work and it printed why
int program_is_there(const char *line);  // whether it starts with the name of a program on the disk
#define NO_PROGRAM "There is no program with that name. Type files to see them all.\n"
void programs_end(void);         // stops those without a window, and waits until their files are on the disk
int program_open(const char *name);  // the same for a file that RYGAN has a program of its own for, like a song. 0 if it's another kind
void programs_print(void);       // those that are running
void program_stop(const char *name);
int program_close_all(const char *name);  // with this name. Returns how many there were
#define WORDS_ROOM (3 * LINE_SIZE)  // for a list of the words that a program gets, with a 0 after each and one more at the end
size_t program_words(char *to, const char *typed);  // makes a list like that where there are only zeros. Returns its length
int program_compiler(const char *file, const char words[WORDS_ROOM]);  // runs RYGAN's compiler, which is in this file, in the
                                 // terminal. Returns its result, or -1 if it didn't get to its end
const char *program_browse(const char *address);  // opens a window of the web browser. Returns why that didn't work, or NULL
const char *program_linux(void);  // the same for a window where Linux runs
const char *program_picture(const char *file, uint32_t width, uint32_t height, int *number);  // lets a program without a window turn
                                 // a picture into dots, for settings_get_picture(). Returns why that didn't work, or NULL
void program_key(int number, char key);
void program_point(int number, int key, uint32_t x, uint32_t y);  // for the browser and for apps, see calls.h. The key is
                                 // KEY_CLICK, KEY_DRAG, KEY_MOVE, KEY_WHEEL_UP or KEY_WHEEL_DOWN
int program_is_browser(int number);  // whether it's one that still runs
int program_may_use_file(struct program *p);  // whether someone has clicked or pressed a key for that. It only counts once
int program_wants_all(int number);  // whether it gets every key, also those with Ctrl that do something in other programs
void program_close(int number);  // makes it stop
int program_is_over(int number); // 1 if it has ended and nobody wants to see what it wrote any more
void program_forget(int number);
void program_pause(struct program *p);  // when another job gets its turn
void program_go_on(struct program *p);
int program_stops(void);         // whether the current job's program should end
uint64_t program_stack_bottom(void);

// linux.c
int linux_trapped(struct regs *regs, uint64_t memory);  // 1 if the current program can go on. `memory` is the address that was wrong, or 0
void linux_returns(struct regs *regs, int64_t asked);  // before a program goes on: it may have to do something about a signal, or end. It
                                 // asked this question of Linux's, or the timer interrupted it if that's -1

// ps2.c
void ps2_start(int with_mouse);
int ps2_has_keyboard(void);      // asks it, and waits for a moment
int ps2_read(void);              // takes in the next byte from its keyboard or mouse, with interrupts off. 0 if there is none

// screen.c
#define CHAR_W 8                 // the size of the font's characters
#define CHAR_H 16
struct text {                    // something to write on: the whole screen, or a part of a window
    volatile uint32_t *at;       // its top left corner
    size_t width;                // of the picture that it's in, in pixels
    size_t columns, rows;        // how many characters fit
    size_t column, row;          // where the next one goes
    uint32_t ink, paper;         // the colours of the characters and of what's behind them
    size_t scale;                // how many times bigger than in the font the characters are
    int cursor;                  // 1 if it has a cursor
    size_t above, below;         // how many more rows there is memory for above and below it. Those above hold older text
    size_t back;                 // how many rows someone has scrolled back
    volatile int changed;        // for the desktop: 1 if there is something new, or 2 if that's only a part of a picture,
    size_t first, end;           // from this row of pixels up to the one before that
    char *goes_on;               // for each row, 1 if its line goes on in the next one. Only the terminal knows that, others have NULL
    char part[4];                // the first bytes of a character, until print_to() has the rest
    size_t parts;
    char lock;                   // whoever draws on it or gives it another size holds this
};
extern struct text *terminal;    // where print() writes. That's the whole screen until the desktop starts
int screen_start(void);          // 0 if there is no usable screen
void screen_fill(uint32_t color);  // the whole screen, and from now on print() writes there
void screen_size(uint32_t *width, uint32_t *height);  // in pixels
void screen_show(const uint32_t *picture, size_t left, size_t top, size_t wide, size_t high);  // this part of a picture as big as the screen
void draw_char(volatile uint32_t *at, size_t width, size_t scale, char c, uint32_t ink, uint32_t paper);  // in a picture of this width
size_t font_char(const char *at, size_t left, char *looks);  // finds the font's character for the one at this place in a text,
                                 // or something that looks like it. Returns how many of the bytes that are left it has
void text_scroll(struct text *text, int rows);  // shows older text, or newer text if it's negative
void text_clear(struct text *text);
void text_char(struct text *text, char c);
void text_print(struct text *text, const char *string);
void text_put(struct text *text, size_t column, size_t row, char c, uint32_t ink);
void text_write(struct text *text, size_t column, size_t row, const char *string, size_t length, uint32_t ink, uint32_t paper);
void text_picture(struct text *text, const uint32_t *picture, size_t wide, size_t high, size_t first, size_t rows);  // shows these rows
                                 // of it in place of the text, if it's just as big
void text_dots(struct text *text, int64_t x, int64_t y, const uint32_t *dots, int64_t wide, int64_t high);  // shows this picture with
                                 // its top left corner there, as much of it as fits
void text_move(struct text *text, int distance);  // moves the cursor this many characters, back if it's negative
void text_cursor(struct text *text, int shows);
void text_copy(struct text *text, size_t from_column, size_t from_row, size_t column, size_t row, size_t columns, size_t rows);  // a part
                                 // of it to another place. The two may overlap
void text_wipe(struct text *text, size_t column, size_t row, size_t columns, size_t rows, uint32_t color);
void text_resize(struct text *text, struct text *new, size_t most);  // writes what's in the first one into the other one, which is
                                 // empty and has another size, and memory for so many rows. Only for windows, by who holds the lock
int text_whole(struct text *text, char *c);  // 0 if this is only the first part of a character. After the last one, *c is how it looks
void print(const char *string);  // these also write to the log
void print_to(struct text *text, char c);  // also to the log, like the others
void print_log(const char *line);  // only to the log
void log_char(char c);
void print_char(char c);
void print_in(uint32_t ink, const char *string);  // in this colour
void print_wide(const char *string, size_t wide);  // with spaces behind it until it's this wide
void print_number(uint64_t number);
void print_hex(uint64_t number);
char *digits(char *end, uint64_t number, int base);  // writes a number just before `end` and returns where it starts

// secure.c
#define PROBLEM_ROOM 128         // for a sentence about what went wrong
// The next one makes sure that it's really this host, and sends the text. Returns what went wrong, or NULL. That may be in
// `problem`. *secure has to be given back afterwards, unless it's NULL.
const char *secure_start(struct secure **secure, struct connection *c, const char *host, const char *text, size_t length,
                         char problem[PROBLEM_ROOM]);
int secure_read(struct secure *secure, uint8_t *to, size_t room, size_t *size);  // like tcp_read()
int secure_write(struct secure *secure, const void *data, size_t length);  // and like tcp_write()
void secure_hash(const void *data, size_t size, char hex[64]);  // the SHA-256, without a 0 at the end
void secure_noise(void);         // for interrupts: nobody can guess exactly when they come
void secure_fill(void *to, size_t size);  // with random numbers that nobody can guess
uint64_t secure_random(void);    // one of them

// shell.c
_Noreturn void shell(void);
void reboot(void);               // only returns if that didn't work
void hardware(void);             // the command that shows what's in this PC
// Calls line_suggest() with everything that could be in this line from `part` on. The word starts at `start`, and what's
// between the two are folders.
void shell_suggest(const char *line, int start, int part);

// settings.c
extern struct text *settings_page;
void settings_start(void);       // gets the background and the colors from the disk
int settings_click(size_t column, size_t row);  // returns 1 if the Files app should come to the front, like the next one
int settings_key(char key);
void settings_show(void);
void settings_get_file(const char *name);  // the picture that someone has chosen, or NULL if it's none
void settings_get_picture(const uint32_t *dots, uint32_t wide, uint32_t high);

// tcp.c
#define WEB_PORT 80
void tcp_receive(uint32_t from, const uint8_t *tcp, size_t length);  // these two are for network.c
void tcp_tick(void);
struct connection *tcp_call(uint32_t address, uint16_t port, const volatile int *stop);  // NULL if there are too many already
uint32_t tcp_address(struct connection *c);  // of the other side
int tcp_stopped(struct connection *c);  // whether *stop has turned 1 since then
int tcp_write(struct connection *c, const uint8_t *data, size_t length);  // waits until it has arrived. 0 if it didn't
enum { TCP_GOES_ON, TCP_ENDED, TCP_FAILED };
enum { TCP_IS_CALLING = 1, TCP_HAS_FAILED = 2, TCP_WAS_REFUSED = 4, TCP_HAS_NEWS = 8, TCP_HAS_ENDED = 16, TCP_HAS_ROOM = 32 };
int tcp_look(struct connection *c);  // all of these that are so
int64_t tcp_add(struct connection *c, const uint8_t *data, size_t length);  // like tcp_write(), but without waiting: returns how much
                                 // of it RYGAN has taken, or -1 if there is no connection any more
uint16_t tcp_port(const struct connection *c);  // ours
void tcp_finish(struct connection *c);  // we won't send any more
void tcp_leave(struct connection *c);  // like tcp_close(), but after they got everything from tcp_add()
int tcp_read(struct connection *c, uint8_t *to, size_t room, size_t *size);  // what's there already. Returns one of these
void tcp_close(struct connection *c);
void tcp_keep(struct connection *c);  // nobody has to say anything for a long time. As long as the other side is there, it stays
struct connection *tcp_request(char *header, size_t room);  // the next request to our website, or NULL. What comes after its
                                 // header is for tcp_read()
void tcp_answer(struct connection *c, void *block, const uint8_t *data, size_t length);  // gives the block back later

// sound.c
int64_t sound_play(int number, const int16_t *samples, size_t count);  // see ASK_SOUND in calls.h. The number is the program's
size_t sound_waiting(int number);
void sound_end(int number);      // this program has ended
void sound_tick(void);           // for the timer: gives the card what it plays next
void sound_off(void);

// store.c
void store_print(void);
void store_install(const char *name);
void store_update(const char *from);  // gets the newest of all programs that are on the disk, and the newest RYGAN. That may come from
                                 // another address
void store_remove(const char *name);

// tree.c: what's in the Linux folder. files.c asks it about all of these names
#define LINUX "linux/"
int tree_has(const char *name);  // whether it's about something in there. Then these do what the functions in files.c do:
int tree_file_exists(const char *name);
size_t tree_list(const char *folder, struct item items[FILES]);
const char *tree_load(const char *name, void *to, size_t room, size_t *size);
const char *tree_put(const char *name, uint64_t kept, const char *text, size_t length, int must_be_new);
const char *tree_delete(const char *name, int with_contents);
const char *tree_folder(const char *name);
const char *tree_rename(const char *from, const char *to);
const char *tree_rest(void);     // saves it and forgets it until someone needs it again, so that a backup can read or replace its parts
const char *tree_forget(void);   // for when someone deletes all of it

// uefi.c
int uefi_is_here(void);          // whether this PC has started with UEFI, and not with a BIOS
void uefi_timer_start(int interrupt);  // from now on, the timer sends this interrupt
void uefi_beat(void);            // for that interrupt: counts the ticks
void uefi_done(void);            // and this tells that it's over
void uefi_leave(int off);        // turns the PC off, or restarts it. Only returns if that didn't work

// usb.c
void usb_start(void);            // from now on, keyboards and mice work as soon as someone plugs them in
void usb_print(void);            // what's plugged in

// cookies.c
char *cookies_send(char *to, const char *address, const struct wanted *wanted, int sends_form);  // adds the line with them to a
                                 // request, and returns its end
void cookies_take(const char *answer, const char *address, const struct wanted *wanted);  // remembers those in its header
size_t cookies_show(char *to, size_t room, const char *address);  // those that the scripts of a page may see. Returns how long they are
void cookies_set(const char *text, const char *address);  // a script wants to have this one
void cookies_save(void);
void cookies_end(void);          // the last window of the browser is closed

// websites.c: texts that websites keep. The address is that of any page there
size_t website_kept(const char *address, char *to, size_t room);  // returns how long it is, and only copies it if there's room
void website_keep(const char *address, const char *text, size_t length);  // in place of the one before

// web.c
void print_line(const char *text);  // up to the first line break
struct fetch {                   // something that RYGAN gets from the web
    char address[ADDRESS_ROOM];  // pages move, so afterwards that's where it really was
    const volatile int *stop;    // points to something that turns 1 once nobody wants it any more
    size_t most;                 // how many bytes it can have
    const struct wanted *wanted;  // what the browser ordered, or NULL if it's not for that. For the browser, the answer may come
                                 // compressed, as a gzip file, and cookies go with it
    uint8_t *data;               // the answer with a 0 after it. It has to be given back, even after a problem
    size_t body, size;           // where the page or the file starts in there, and where it ends
    const char *problem;         // what went wrong, or NULL
    char details[PROBLEM_ROOM];  // the problem may be in here
    // For what the browser wants to have in parts:
    char lock;                   // for `data`, because more comes in while someone takes it away
    volatile int is_open;        // the start of the answer is here
    size_t given;                // up to here, the browser has it already
    uint8_t *volatile out;       // what it sends through a socket. This is given back once it has arrived, and then the next part can come
    size_t out_size;
    size_t dots;                 // for commands: the terminal shows one for each MB, and this is the next one. Otherwise 0
    char file[NAME_ROOM];        // its name on the disk, if it goes there and not to the browser
    int only_home;               // it mustn't come from the internet
    int is_plain;                // the website mustn't compress it, because only the browser can read that
};
int web_fetch(struct fetch *f);  // 0 if there was a problem
const struct fetch *web_download(const char *address);  // for commands: prints what went wrong and returns NULL then
void web_get(const char *url, const char *name, int is_program);  // downloads a file. The name may be empty
void website_start(void);
const char *line_in(const char *header, const char *name);  // the value of this line, or NULL
// These answer a request to our website. The first one takes a block with room for a header before the data.
#define WEB_HEADER 256
void web_answer(struct connection *c, const char *request, const char *status, const char *type, uint8_t *block, size_t size);
void web_answer_text(struct connection *c, const char *request, const char *status, const char *type, const char *text);
void web_answer_file(struct connection *c, const char *request, const char *type, const char *name);

uint64_t web_number(const char *request, const char *name);  // the same for one with a number in it, or 0
char *web_body(struct connection *c, size_t size, uint64_t end);  // what comes after the header, with a 0 behind it. It has to be given
                                 // back. NULL if it isn't here by this tick, or if there isn't enough memory for it

// pages.c
void pages_start(void);
int pages_find(const char *name, char line[LINE_SIZE]);  // whether a program makes this page. Then it's in the line
void pages_answer(struct connection *c, const char *request, const char *line);  // does that soon
void pages_command(const char *name, const char *line);  // from now on, this program makes that page. Without a name, it shows them all

// phone.c
void phone_command(const char *what);  // opens the page, and asks for a password if there is none or if it's "new". "off" closes it
void phone_answer(struct connection *c, const char *request);

// browser.c, see also program.h
void browser_gets_file(int program, const char *name);  // what someone has chosen for it, or NULL if it's nothing

// downloads.c
int download_is(const char *header);  // whether an answer isn't something that the browser can show
int byte_in(const char *from);    // what something like %20 in an address stands for, or 0 if there's none
void download_name(char name[NAME_ROOM], const char *header, const char *address, const char *wish);  // what its file will be called
const char *download_save(char name[NAME_ROOM], const void *data, size_t size);  // never over another file, so the name may change

// No other job gets a turn between these two.
static inline uint64_t interrupts_off(void) {
    uint64_t flags;
    asm volatile("pushf\n pop %0\n cli" : "=r"(flags) : : "memory");
    return flags;
}

static inline void interrupts_restore(uint64_t flags) {
    asm volatile("push %0\n popf" : : "r"(flags) : "memory", "cc");
}

static inline uint64_t cycles(void) {  // the processor counts them all the time
    uint32_t low, high;
    asm volatile("rdtsc" : "=a"(low), "=d"(high));
    return (uint64_t)high << 32 | low;
}

static inline void outb(uint16_t port, uint8_t value) {
    asm volatile("outb %0, %1" : : "a"(value), "Nd"(port));
}

static inline void outw(uint16_t port, uint16_t value) {
    asm volatile("outw %0, %1" : : "a"(value), "Nd"(port));
}

static inline void outl(uint16_t port, uint32_t value) {
    asm volatile("outl %0, %1" : : "a"(value), "Nd"(port));
}

static inline uint32_t inl(uint16_t port) {
    uint32_t value;
    asm volatile("inl %1, %0" : "=a"(value) : "Nd"(port));
    return value;
}

static inline uint8_t inb(uint16_t port) {
    uint8_t value;
    asm volatile("inb %1, %0" : "=a"(value) : "Nd"(port));
    return value;
}
