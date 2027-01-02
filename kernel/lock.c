// The lock for the disk. Everything on it is encrypted, except for what the PC has to read before anyone can type a password: the
// first sector and RYGAN itself (files.c says where those are). The disk has a key that nobody ever sees, which is made of random
// numbers. That key is on the disk, too, encrypted with your password. So a new password doesn't change anything else.
// The encryption is AES-256 in the mode XTS, the usual one for disks. Each sector stays as big as it was, and the same text looks
// different in each sector. BearSSL does AES itself.
// shortcut: no AES instructions of the processor, because the kernel leaves the registers for those alone. About 100 MB per second is
// enough for an IDE disk, use them once there are quicker ones
#include "kernel.h"
#include <bearssl.h>

// These are inside of BearSSL. They work on 4 blocks of 16 bytes at the same time.
void br_aes_ct64_ortho(uint64_t *q);
void br_aes_ct64_interleave_in(uint64_t *q0, uint64_t *q1, const uint32_t *w);
void br_aes_ct64_interleave_out(uint32_t *w, uint64_t q0, uint64_t q1);
unsigned br_aes_ct64_keysched(uint64_t *small, const void *key, size_t size);
void br_aes_ct64_skey_expand(uint64_t *large, unsigned rounds, const uint64_t *small);
void br_aes_ct64_bitslice_encrypt(unsigned rounds, const uint64_t *key, uint64_t *q);
void br_aes_ct64_bitslice_decrypt(unsigned rounds, const uint64_t *key, uint64_t *q);
#define ROUNDS 14             // of AES, for a key of 256 bits
#define KEY    32             // bytes
#define BLOCKS 64

struct cipher {
    uint64_t data[8 * (ROUNDS + 1)], place[8 * (ROUNDS + 1)];  // one key for the data, and one for what makes each place different
};

// The lock has a few sectors of its own. The first one has the key, and the second one says how much of the disk is done.
struct key_sector {
    uint8_t salt[16];         // so that the same password leads to something else on every disk
    uint32_t tries;           // how often the password goes through the mill. That makes guessing slow
    uint32_t unused;
    struct secret {
        uint8_t key[2 * KEY], sum[32], zeros[32];  // the sum shows whether the password was right
    } secret;
    uint8_t rest[SECTOR - 24 - sizeof(struct secret)];
};
struct progress {
    uint64_t done;            // all sectors before this one are done
    uint32_t count;           // so many after that are in the sectors behind this one, and may be half written at their own place
    uint32_t opens;           // 1 if the lock is on its way out
    uint8_t rest[SECTOR - 16];
};
#define PIECE  (LOCK_SECTORS - 2)
#ifndef TRIES                 // test-safe.c hasn't got the time
#define TRIES  300000
#endif
#define MOST_TRIES 100000000
#define LEAST  8              // letters in a password
#define ROOM   100
_Static_assert(sizeof(struct key_sector) == SECTOR && sizeof(struct progress) == SECTOR, "These have to be sectors");

static uint64_t at;           // where the lock's sectors are, or 0 if the disk isn't locked
static struct cipher cipher;
static struct secret secret;
static struct key_sector key_sector;
static struct progress progress;
static uint8_t *piece;        // room for so many sectors

static void set_key(struct cipher *to, const uint8_t key[2 * KEY]) {
    uint64_t small[2 * (ROUNDS + 1)];
    br_aes_ct64_keysched(small, key, KEY);
    br_aes_ct64_skey_expand(to->data, ROUNDS, small);
    br_aes_ct64_keysched(small, key + KEY, KEY);
    br_aes_ct64_skey_expand(to->place, ROUNDS, small);
}

static void aes(const uint64_t *key, uint64_t blocks[BLOCKS / 8], int decrypts) {
    uint32_t words[BLOCKS / 4];
    uint64_t q[8];
    memcpy(words, blocks, BLOCKS);
    for (int i = 0; i < 4; i++)
        br_aes_ct64_interleave_in(&q[i], &q[i + 4], words + 4 * i);
    br_aes_ct64_ortho(q);
    (decrypts ? br_aes_ct64_bitslice_decrypt : br_aes_ct64_bitslice_encrypt)(ROUNDS, key, q);
    br_aes_ct64_ortho(q);
    for (int i = 0; i < 4; i++)
        br_aes_ct64_interleave_out(words + 4 * i, q[i], q[i + 4]);
    memcpy(blocks, words, BLOCKS);
}

static void crypt(const struct cipher *with, uint64_t sector, void *data, size_t size, int decrypts) {
    uint64_t start[BLOCKS / 8] = { sector }, blocks[BLOCKS / 8], masks[BLOCKS / 8];
    aes(with->place, start, 0);
    uint64_t low = start[0], high = start[1];
    for (uint8_t *to = data; size; to += BLOCKS, size -= BLOCKS) {
        memcpy(blocks, to, BLOCKS);
        for (int i = 0; i < BLOCKS / 8; i += 2) {
            masks[i] = low;
            masks[i + 1] = high;
            const uint64_t top = high >> 63;
            high = high << 1 | low >> 63;
            low = low << 1 ^ top * 0x87;
        }
        for (int i = 0; i < BLOCKS / 8; i++)
            blocks[i] ^= masks[i];
        aes(with->data, blocks, decrypts);
        for (int i = 0; i < BLOCKS / 8; i++)
            blocks[i] ^= masks[i];
        memcpy(to, blocks, BLOCKS);
    }
}

// Whether what's in this sector is encrypted right now.
static int is_locked(uint64_t sector) {
    return at && (sector < progress.done) != (progress.opens != 0);
}

int disk_read(uint32_t sector, void *to, uint32_t count) {
    if (!disk_read_plain(sector, to, count))
        return 0;
    for (uint32_t i = 0; at && i < count; i++)
        if (is_locked(sector + i))
            crypt(&cipher, sector + i, (uint8_t *)to + (size_t)i * SECTOR, SECTOR, 1);
    return 1;
}

int disk_write(uint32_t sector, const void *from, uint32_t count) {
    if (!at)
        return disk_write_plain(sector, from, count);
    for (uint32_t some; count; count -= some) {
        some = count < PIECE ? count : PIECE;
        memcpy(piece, from, (size_t)some * SECTOR);
        for (uint32_t i = 0; i < some; i++)
            if (is_locked(sector + i))
                crypt(&cipher, sector + i, piece + (size_t)i * SECTOR, SECTOR, 0);
        if (!disk_write_plain(sector, piece, some))
            return 0;
        sector += some;
        from = (const uint8_t *)from + (size_t)some * SECTOR;
    }
    return 1;
}

// The mill for passwords, PBKDF2. It makes a key out of one.
static void key_from(struct cipher *to, const char *password, const struct key_sector *sector) {
    br_hmac_key_context start;
    br_hmac_context now;
    uint8_t key[2 * KEY], sum[KEY];
    br_hmac_key_init(&start, &br_sha256_vtable, password, strlen(password));
    for (int half = 0; half < 2; half++) {
        br_hmac_init(&now, &start, 0);
        br_hmac_update(&now, sector->salt, sizeof sector->salt);
        br_hmac_update(&now, (const uint8_t[4]){ 0, 0, 0, half + 1 }, 4);
        br_hmac_out(&now, sum);
        memcpy(key + half * KEY, sum, KEY);
        for (uint32_t i = 1; i < sector->tries; i++) {
            br_hmac_init(&now, &start, 0);
            br_hmac_update(&now, sum, KEY);
            br_hmac_out(&now, sum);
            for (int j = 0; j < KEY; j++)
                key[half * KEY + j] ^= sum[j];
        }
    }
    set_key(to, key);
}

static void sum_of(const struct secret *from, uint8_t sum[32]) {
    br_sha256_context hash;
    br_sha256_init(&hash);
    br_sha256_update(&hash, from->key, sizeof from->key);
    br_sha256_out(&hash, sum);
}

// Returns 1 if this is the right password, and then `to` has the disk's key.
static int is_right(const char *password, struct secret *to) {
    static struct cipher outer;
    uint8_t sum[32];
    key_from(&outer, password, &key_sector);
    *to = key_sector.secret;
    crypt(&outer, 0, to, sizeof *to, 1);
    sum_of(to, sum);
    return !memcmp(sum, to->sum, sizeof sum);
}

int lock_make(const char *password) {
    static struct cipher outer;
    struct key_sector new = { .tries = TRIES };
    if (!at) {
        piece = piece ? piece : memory_take(PIECE * SECTOR);
        if (!piece)
            return 0;
        secret = (struct secret){ 0 };
        secure_fill(secret.key, sizeof secret.key);
        sum_of(&secret, secret.sum);
        set_key(&cipher, secret.key);
    }
    secure_fill(new.salt, sizeof new.salt);
    key_from(&outer, password, &new);
    new.secret = secret;
    crypt(&outer, 0, &new.secret, sizeof new.secret, 0);
    key_sector = new;
    return 1;
}

static int save_progress(void) {
    return disk_write_plain(at + 1, &progress, 1);
}

int lock_put(uint64_t place) {
    if (!disk_write_plain(place, &key_sector, 1))
        return 0;
    if (at)
        return 1;
    at = place;
    progress = (struct progress){ 0 };
    return save_progress();
}

int lock_take_away(void) {
    progress = (struct progress){ .opens = 1 };
    return save_progress();
}

void lock_forget(void) {
    at = 0;
    memset(&secret, 0, sizeof secret);
    memset(&cipher, 0, sizeof cipher);
}

uint64_t lock_place(void) {
    return progress.done;
}

int lock_opens(void) {
    return at && progress.opens;
}

// What's in the sectors up to there changes as a whole, or not at all: all of it is in the lock's own sectors first. If the power
// goes off while it's being written to its own place, lock_open() does that again.
int lock_go_on(uint64_t end) {
    const uint64_t from = progress.done, left = end - from;
    const uint32_t count = left < PIECE ? left : PIECE;
    if (!disk_read_plain(from, piece, count))
        return 0;
    for (uint32_t i = 0; i < count; i++)
        crypt(&cipher, from + i, piece + (size_t)i * SECTOR, SECTOR, progress.opens);
    if (!disk_write_plain(at + 2, piece, count))
        return 0;
    progress.count = count;
    if (!save_progress() || !disk_write_plain(from, piece, count))
        return 0;
    return lock_skip(from + count);
}

int lock_skip(uint64_t end) {
    progress.done = end;
    progress.count = 0;
    return save_progress();
}

// Lets someone type a password. Returns 0 if they pressed Esc.
static int ask(const char *question, char password[ROOM]) {
    size_t length = 0;
    print(question);
    for (;;) {
        const char key = keyboard_read(FOR_TERMINAL);
        if (!key) {
            job_sleep(1);
        } else if (key == '\n' || key == KEY_ESCAPE) {
            print("\n");
            password[length] = 0;
            return key == '\n';
        } else if (key == '\b' && length) {
            length--;
            text_move(terminal, -1);
            print(" ");
            text_move(terminal, -1);
        } else if (key >= ' ' && length < ROOM - 1) {
            password[length++] = key;
            print("*");
        }
    }
}

const char *lock_open(uint64_t place) {
    char password[ROOM];
    if (!disk_read_plain(place, &key_sector, 1) || !disk_read_plain(place + 1, &progress, 1))
        return "but it can't be read";
    piece = piece ? piece : memory_take(PIECE * SECTOR);
    if (!piece)
        return "but there isn't enough memory to open it";
    if (!key_sector.tries || key_sector.tries > MOST_TRIES || progress.count > PIECE || progress.done > disk_sectors
        || progress.count > disk_sectors - progress.done)
        return "but its lock is damaged, so RYGAN leaves it alone";
    desktop_terminal();
    while (!ask("Password: ", password) || !is_right(password, &secret))
        print("That isn't the password. Try again.\n");
    memset(password, 0, sizeof password);
    set_key(&cipher, secret.key);
    at = place;
    if (progress.count && (!disk_read_plain(at + 2, piece, progress.count) || !disk_write_plain(progress.done, piece, progress.count)
        || !lock_skip(progress.done + progress.count)))
        return "but it failed";
    return NULL;
}

// Asks for a new password twice, and makes its key. Returns 0 if that didn't work, after it printed why.
static int ask_new(void) {
    char password[ROOM], again[ROOM];
    const char *problem = NULL;
    if (!ask("New password: ", password))
        problem = "Nothing has changed.\n";
    else if (strlen(password) < LEAST)
        problem = "That's too short. It needs at least 8 letters, and a few words are better.\n";
    else if (!ask("Once more: ", again))
        problem = "Nothing has changed.\n";
    else if (!same(password, again))
        problem = "Those two weren't the same, so nothing has changed.\n";
    else if (!lock_make(password))
        problem = "There isn't enough memory for that.\n";
    memset(password, 0, sizeof password);
    memset(again, 0, sizeof again);
    print(problem ? problem : "");
    return !problem;
}

static void print_state(void) {
    print(lock_opens() ? "RYGAN is taking the lock away: " : "RYGAN is locking the disk: ");
    print_number(progress.done * 100 / disk_sectors);
    print("% is done.\nYou can go on with your work. If you turn RYGAN off, it goes on the next time.\n");
}

void lock_command(const char *word) {
    const int changes = same(word, "new"), opens = same(word, "off");
    const char *problem = files_problem();
    char password[ROOM];
    static struct secret found;
    if (!problem && !files_stay())
        problem = "RYGAN has no disk here that it could lock.\n";
    else if (!problem && *word && !changes && !opens)
        problem = "Type one of these: lock, lock new, lock off\n";
    else if (!problem && !at && *word)
        problem = "The disk isn't locked. To lock it, type: lock\n";
    if (problem) {
        print(problem);
        return;
    }
    if (!at) {
        print("RYGAN encrypts the disk and asks for a password each time it starts.\n"
              "If you forget the password, nobody can get your files back. So write it down,\n"
              "and save your files on your PC first, with: pc\n"
              "An older RYGAN can't open the disk then. Press Esc to stop.\n");
        problem = ask_new() ? files_lock() : "";
        print(problem ? problem : "The disk has a lock now.\n");
        if (!problem)
            print_state();
        return;
    }
    if (!*word || progress.done < disk_sectors) {
        if (progress.done < disk_sectors)
            print_state();
        else
            print("The disk is locked. lock new changes the password, and lock off takes the lock away.\n");
        return;
    }
    if (!ask("The password that you have now: ", password) || !is_right(password, &found)) {
        print("That isn't the password, so nothing has changed.\n");
    } else if (opens) {
        problem = files_unlock();
        print(problem ? problem : "");
        if (!problem)
            print_state();
    } else if (ask_new()) {
        problem = files_lock();
        print(problem ? problem : "The disk has a new password now.\n");
    }
    memset(password, 0, sizeof password);
    memset(&found, 0, sizeof found);
}
