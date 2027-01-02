// What the files about standard programs know of each other. Those programs take RYGAN for Linux, so all numbers here are Linux's.
#pragma once
#include "program.h"

// What can go wrong.
enum {
    EPERM = -1, ENOENT = -2, ESRCH = -3, EINTR = -4, EIO = -5, ENXIO = -6, E2BIG = -7, ENOEXEC = -8, EBADF = -9, ECHILD = -10,
    EAGAIN = -11, ENOMEM = -12, EACCES = -13, EFAULT = -14, EBUSY = -16, EEXIST = -17, EXDEV = -18, ENODEV = -19, ENOTDIR = -20,
    EISDIR = -21, EINVAL = -22, EMFILE = -24, ENOTTY = -25, EFBIG = -27, ENOSPC = -28, ESPIPE = -29, EROFS = -30, EPIPE = -32,
    ERANGE = -34, ENAMETOOLONG = -36, ENOSYS = -38, ENOTEMPTY = -39, ELOOP = -40, ENOTSOCK = -88, EDESTADDRREQ = -89,
    EPROTOTYPE = -91, ENOPROTOOPT = -92, EOPNOTSUPP = -95, EAFNOSUPPORT = -97, EADDRINUSE = -98, ENETUNREACH = -101,
    ECONNRESET = -104, ENOBUFS = -105, EISCONN = -106, ENOTCONN = -107, ETIMEDOUT = -110, ECONNREFUSED = -111, EHOSTUNREACH = -113,
    EALREADY = -114, EINPROGRESS = -115,
};
#define FOREVER   ((uint64_t)-1)
#define PATH_ROOM 4096
#define NAME_MOST 255                 // letters of a name in a folder

// space.c: the memory of a program. It's a list of areas, and a page of them only takes up real memory once the program uses it.
enum { MAY_READ = 1, MAY_WRITE = 2, MAY_RUN = 4 };
struct area {
    struct area *next;                // they are in order
    uint64_t start, end;
    struct node *node;                // the file that's shown there, or NULL
    uint64_t at;                      // from this byte of it on
    int rights, is_shared;            // if it's shared, everyone sees what the program writes, and it gets into the file
};
struct space {
    int users;                        // so many threads
    uint64_t tables;                  // tell the processor where its memory is
    size_t pages, most;               // how many it has, with those for the tables, and how many it can have
    struct area *areas, *last;        // the last one that someone looked for
    uint64_t heap_start, heap_end;
};
struct space *space_new(size_t most);
struct space *space_copy(struct space *from);  // for a program that starts another one. NULL if there isn't enough memory
void space_drop(struct space *space);          // one user less
void space_use(const struct space *space);     // from now on, the processor sees this one, or only the kernel's if it's NULL
int64_t space_map(struct space *space, uint64_t address, uint64_t size, int rights, int is_shared, struct node *node, uint64_t at);
                                      // at a free place if the address is 0. Returns where it is, or what went wrong
int64_t space_unmap(struct space *space, uint64_t address, uint64_t size);
int64_t space_protect(struct space *space, uint64_t address, uint64_t size, int rights);
int64_t space_move(struct space *space, uint64_t address, uint64_t size, uint64_t new_size, int may_move);
int64_t space_heap(struct space *space, uint64_t end);
void space_empty(struct space *space, uint64_t address, uint64_t size);  // these pages are as new
int space_fault(struct space *space, uint64_t address, int writes);      // the program used an address that isn't ready. Returns 1 if it is now,
                                      // 0 if it isn't the program's, or -1 if there isn't enough memory
int space_ready(struct space *space, uint64_t address, uint64_t size, int writes);  // whether the kernel can use all of this now. If `writes`
                                      // is -1, it only has to be writable where the program may do that, too
uint64_t space_place(struct space *space, uint64_t address);  // where that really is in the memory, or 0
int space_patch(struct space *space, uint64_t address);

// tree.c: the files of the Linux folder, and everything else that has a name in there.
enum { KIND = 0170000, PIPE = 0010000, LETTERS = 0020000, FOLDER = 0040000, BLOCKS = 0060000, PLAIN_FILE = 0100000, LINK = 0120000, SOCKET = 0140000 };
#define DEVICE(major, minor) ((major) << 8 | (minor))
#define TTY     DEVICE(5, 0)          // the window of whoever opens it
#define CONSOLE DEVICE(4, 1)          // that's what it's called for programs that ask
struct piece {                        // a page of a file
    uint8_t *data;                    // NULL if it's only on the disk
    uint32_t block;                   // where it is there, or 0
    uint8_t is_dirty, was_used;       // the disk doesn't know it yet; someone needed it recently
};
struct entry {
    struct entry *next;
    struct node *node;
    uint64_t number;                  // later ones have higher numbers, so that a program can go on where it was
    uint8_t length;
    char name[];
};
struct node {
    struct node *next, *before;       // all of them that are on the disk
    uint32_t number, mode, owner, group, links, device;
    int users;                        // so many open files, areas and the like need it. Without any and without links, it's gone
    int is_temporary;                 // it never gets to the disk
    uint64_t size, read_at, written_at, changed_at;  // in billionths of a second since 1970
    struct piece *pieces;
    size_t room;                      // for so many
    size_t dirty;                     // so many of them are
    struct entry *first, *last;       // of a folder
    struct node *parent;
    uint64_t entries;                 // how many it ever had
    char *text;                       // where a link leads. For a file of RYGAN's that a program has opened by its name, that name
    int has_changed;                  // and whether it needs to be saved
    struct pipe *pipe;                // while someone has it open
    int pid, what;                    // for /proc
};
struct place {                        // what a path leads to. Both are NULL or have a user more, until place_end()
    struct node *folder, *node;
    char name[NAME_MOST + 1];
    int wants_folder;                 // there was a / at the end
};
enum { TO_THE_LINK = 1, NEEDS_PARENT = 2 };  // don't follow the last part if it's a link; it's fine if only the folder exists
extern struct node *tree_root;
const char *tree_start(void);         // reads the list of files, or makes a new one from Alpine's. Returns what went wrong, or NULL
int64_t tree_find(struct node *from, const char *path, int how, struct place *to);
void place_end(struct place *place);
struct node *node_new(uint32_t mode, int is_temporary);  // with one user, or NULL
void node_drop(struct node *node);    // one user less. NULL is fine
int64_t node_link(struct node *folder, const char *name, struct node *node);
int64_t node_unlink(struct node *folder, const char *name);  // whatever it is
int64_t node_make(struct place *place, uint32_t mode, struct node **made);  // in a place that's still free
struct entry *node_entry(const struct node *folder, const char *name);
uint8_t *node_page(struct node *node, uint64_t number, int writes);  // NULL if that didn't work
int64_t node_read(struct node *node, uint64_t at, void *to, size_t size);
int64_t node_write(struct node *node, uint64_t at, const void *from, size_t size);
int64_t node_size(struct node *node, uint64_t size);
void node_touch(struct node *node, int is_written);
void node_dirty(struct node *node, uint64_t number);  // someone wrote into this page
int tree_make_room(void);             // forgets files that are on the disk, too. 0 if that didn't bring any memory
int64_t tree_save(void);              // everything is on the disk afterwards
void tree_space(uint64_t *all, uint64_t *left);  // in pages

// proc.c: the folder /proc, where programs find out what's running.
enum { PROC_ROOT = 1 };                // the one that's in the tree, and others come after it
struct node *proc_find(struct node *folder, const char *name);  // with one user, or NULL
struct node *proc_behind(const struct node *link);  // what an open file is, if it's a link to one, with one user more. Or NULL
size_t proc_list(struct node *folder, size_t number, char *name, uint32_t *mode);  // 0 after the last one

// handles.c: what programs have open.
#define HANDLES 256
enum { O_WRITE = 1, O_BOTH = 2, O_CREATE = 0100, O_NEW = 0200, O_NO_TTY = 0400, O_EMPTY = 01000, O_APPEND = 02000, O_NO_WAIT = 04000,
       O_FOLDER = 0200000, O_NO_LINK = 0400000, O_CLOSES = 02000000, O_PATH = 010000000 };
enum { CAN_READ = 1, CAN_WRITE = 4, HAS_ERROR = 8, HAS_ENDED = 0x10, IS_CLOSED = 0x20, OTHER_LEFT = 0x2000 };  // for poll()
struct handle;
struct kind {                         // of an open thing. Any of these can be NULL
    int64_t (*read)(struct program *p, struct handle *h, void *to, size_t size, int waits);
    int64_t (*write)(struct program *p, struct handle *h, const void *from, size_t size, int waits);
    int (*ready)(struct program *p, struct handle *h);
    void (*close)(struct handle *h);
};
struct handle {
    const struct kind *kind;
    int users, flags;
    uint64_t at;                      // where it goes on reading or writing
    struct node *node;
    char *path;                       // of a folder or a file
    void *thing;                      // for everything that isn't a file
    int may_read, may_write;
};
struct table {                        // what a process has open
    int users;
    struct handle *at[HANDLES];
    uint8_t closes[HANDLES];          // when it turns into another program
};
struct handle *handle_new(const struct kind *kind, int flags);
struct handle *handle_of(struct program *p, uint64_t number);  // or NULL
int64_t handle_add(struct program *p, struct handle *h, int from, int closes);  // gives it a number. If there is none left, it closes it
void handle_drop(struct handle *h);
struct table *table_copy(struct table *from);  // or a new one with the window, if it's NULL
void table_drop(struct table *table);
void table_close(struct table *table, int is_new_program);
int64_t linux_open(struct program *p, int folder, uint64_t path, int how, uint32_t mode);
int64_t handles_ask(struct program *p, uint64_t what, const uint64_t *a);  // ENOSYS if the question isn't about these
int64_t start_from(struct program *p, int folder, struct node **node);  // where a path starts
int64_t find_path(struct program *p, int folder, uint64_t path, int how, struct place *to);
int64_t wait_step(struct program *p, uint64_t until);  // waits for a moment. Not 0 if that should end now
struct handle *window_handle(void);
char *path_of(const struct node *folder, char *start, char *end);  // writes the path of a folder, which ends at `end`, and returns where
                                      // it starts
char *full_path(const struct place *place);  // the same for what this is, in memory of its own. Or NULL
int pipe_pair(struct handle **out, struct handle **in, int how);  // a new pipe, with what you read from and what you write to. Or 0

// signals.c
enum { SIGHUP = 1, SIGINT = 2, SIGQUIT = 3, SIGILL = 4, SIGTRAP = 5, SIGABRT = 6, SIGBUS = 7, SIGFPE = 8, SIGKILL = 9, SIGSEGV = 11,
       SIGPIPE = 13, SIGALRM = 14, SIGTERM = 15, SIGCHLD = 17, SIGCONT = 18, SIGSTOP = 19, SIGTSTP = 20, SIGTTIN = 21, SIGTTOU = 22, SIGURG = 23,
       SIGWINCH = 28, SIGNALS = 64 };
#define BIT(signal) (1ull << ((signal) - 1))
struct action {                       // what a process does about a signal
    uint64_t handler, flags, restorer, mask;
};
struct process {
    struct process *next;             // all of them
    struct program *window;           // the one that has the window where it runs, or NULL after that's gone
    struct process *parent;
    int pid, group, session, threads;
    int is_done, result;              // its parent can ask for the result in the way of wait4()
    int has_news;                     // for the parent: 1 if it stopped, or 2 if it goes on
    int is_stopped, ends;             // `ends` is 1 if all of its threads have to go
    int has_started;                  // it has turned into another program, or is gone. Until then, the parent waits after vfork()
    struct program *alone;            // all other threads have to go, because this one turns the process into another program
    struct space *space;
    struct table *table;
    struct node *folder, *file;       // where it is, and its program
    char *path;                       // of its program
    char *words;                      // what it was started with, with a 0 after each
    size_t words_size;
    char name[16];
    uint32_t mask;                    // the rights that new files don't get
    struct action actions[SIGNALS + 1];
    uint64_t signals;                 // for any of its threads
    uint64_t alarm, alarm_every;      // the tick when it gets SIGALRM, or 0
    uint64_t began, used, used_by_children;  // in ticks
};
extern struct process *processes;
int signal_send(struct process *to, int signal);      // 0 if it's over already
void signal_group(int group, int signal, const struct program *window);
void signal_thread(struct program *p, int signal);
uint64_t signal_waiting(struct program *p);           // those that it has to know about
int signals_deliver(struct program *p, struct regs *regs, int64_t before);  // before it goes on. `before` is the number of the question
                                      // that it asked, or -1
int64_t signals_return(struct program *p, struct regs *regs);
int64_t signals_ask(struct program *p, uint64_t what, const uint64_t *a);

// process.c
struct process *process_find(int pid);
int processes_in_tree(void);          // whether some program uses the Linux folder
int process_close(struct program *w);  // tells everything in this window that someone closes it. 0 if it just has to stop
int is_over(const struct program *p);  // whether this thread has to go
int must_stop(struct program *p);     // whether it has to leave what it's doing, because it's over or because of a signal
int64_t process_ask(struct program *p, uint64_t what, const uint64_t *a, struct regs *regs);
void process_end(struct process *c, int result);      // its threads go as soon as they can
void process_tick(struct program *p); // for what happens at some time
const char *linux_load(struct program *p, struct regs *regs);  // gets a new window's program ready. Returns what's wrong with the file, or NULL
void linux_end(struct program *p);    // the end of a thread

// linux.c
int copy_text(struct program *p, char *to, uint64_t from, size_t room);  // 0 if it doesn't fit, or isn't in its memory
int gets(struct program *p, uint64_t from, uint64_t size);               // whether the program can read all of this,
int sets(struct program *p, uint64_t to, uint64_t size);                 // or write there
int64_t give(struct program *p, uint64_t to, const void *from, size_t size);  // 0, or EFAULT

// sockets.c
int64_t sockets_ask(struct program *p, uint64_t what, const uint64_t *a);
