// Connects Doom to RYGAN: its picture, the keys, the sound and the files. The game itself is doomgeneric, and the music comes from
// Chocolate Doom. The Makefile puts them together, and programs/licenses.txt says who made them.
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <strings.h>
#include <time.h>
#include <unistd.h>
#include "rygan.h"

// RYGAN's name for each key, in the order of the list below. Both lists have to be here, because Doom's names are the same.
static const uint8_t keys[] = {
    KEY_UP, KEY_DOWN, KEY_LEFT, KEY_RIGHT, HELD_CONTROL, ' ', ' ', HELD_SHIFT, HELD_ALT, KEY_ESCAPE, '\n', '\b', '\t', KEY_F5,
};

#include "SDL.h"
#include "doomgeneric.h"
#include "doomkeys.h"
#include "d_iwad.h"
#include "i_sound.h"
#include "i_system.h"
#include "i_swap.h"
#include "m_argv.h"
#include "m_config.h"
#include "m_controls.h"
#include "m_misc.h"
#include "w_file.h"
#include "w_wad.h"
#include "z_zone.h"

// The space bar opens doors, but it's also a letter in the name of a saved game.
static const uint8_t doom_keys[] = {
    KEY_UPARROW, KEY_DOWNARROW, KEY_LEFTARROW, KEY_RIGHTARROW, KEY_FIRE, KEY_USE, ' ', KEY_RSHIFT, KEY_RALT, KEY_ESCAPE, KEY_ENTER,
    KEY_BACKSPACE, KEY_TAB, KEY_F5,
};
static const char letters[] = "abcdefghijklmnopqrstuvwxyz0123456789-=,./;'[]\\`";  // these are the same for both

enum { WIDE = 640, HIGH = 480, NAMED = sizeof keys, ALL_KEYS = NAMED + sizeof letters - 1, AHEAD = 2048, SOUNDS = 16, PART = 512 };
#define FOLDER "saves/doom/"  // linux.c lets the program doom use this one
#define LEVELS "freedoom1.wad"

extern char *savegamedir;
extern boolean menuactive;
extern uint8_t levels[], levels_end[];  // the file LEVELS, in levels.S

// --- The picture ---

static char title[60] = "Doom";

void DG_SetWindowTitle(const char *name) {
    snprintf(title, sizeof title, "%s", name);
}

static void leave(void) {
    exit(0);
}

void DG_Init(void) {
    I_AtExit(leave, 1);  // it's the first one in the list, so it runs after all others
}

// Doom draws 320x200 dots for a screen with 4:3, so they have to be higher than they're wide. A row of the window that's between two of
// Doom's gets a mix of both. That way, all of them look equally high.
static void show(void) {
    static uint32_t dots[HIGH][WIDE];
    static int is_open;
    for (int y = 0; y < HIGH; y++) {
        const int from = y * 5 / 12, to = (y * 5 + 4) / 12, second = to > from ? (y * 5 + 5) % 12 : 0;  // in parts of a fifth
        const uint32_t *one = DG_ScreenBuffer + from * 320, *two = DG_ScreenBuffer + to * 320;
        for (int x = 0; x < 320; x++) {
            uint32_t dot = one[x];
            for (int color = 0; second && color < 24; color += 8) {
                const int first_part = one[x] >> color & 0xff, second_part = two[x] >> color & 0xff;
                dot = (dot & ~(0xffu << color)) | (uint32_t)((first_part * (5 - second) + second_part * second) / 5) << color;
            }
            dots[y][2 * x] = dots[y][2 * x + 1] = dot;
        }
    }
    if (!is_open) {  // until now, the window has shown what Doom writes while it starts, like in 1993
        window(title, WIDE / 8, HIGH / 16);
        fflush(stdout);
        close(1);
    }
    is_open = 1;
    draw_dots(0, 0, dots[0], WIDE, HIGH);
}

// --- The keys ---

int DG_GetKey(int *pressed, unsigned char *key) {
    static uint8_t down[ALL_KEYS];
    static int next;
    for (; next < ALL_KEYS; next++) {
        const int is_down = is_held(next < NAMED ? keys[next] : letters[next - NAMED]);
        if (is_down == down[next])
            continue;
        *pressed = down[next] = is_down;
        *key = next < NAMED ? doom_keys[next] : letters[next - NAMED];
        next++;
        return 1;
    }
    next = 0;
    while (ask(ASK_KEY, 0, 0, 0, 0))  // they come this way, too
        ;
    return 0;
}

// --- The sound ---

// Chocolate Doom gives us what makes its music.
static void (*music)(int channel, void *to, int size, void *data);

int Mix_RegisterEffect(int channel, void (*effect)(int, void *, int, void *), void *done, void *data) {
    (void)channel, (void)done, (void)data;
    music = effect;
    return 1;
}

static int16_t loudest(int sample) {
    return sample < -32768 ? -32768 : sample > 32767 ? 32767 : sample;
}

void SDL_MixAudioFormat(uint8_t *to, const uint8_t *from, int format, unsigned size, int volume) {
    (void)format, (void)volume;
    for (unsigned i = 0; i < size / 2; i++)
        ((int16_t *)to)[i] = loudest(((int16_t *)to)[i] + ((const int16_t *)from)[i]);
}

// The music's chip takes its time from what it has played. So when something waits for that, the chip plays nothing for a moment.
void sound_wait(void) {
    int16_t nothing[2 * 64] = { 0 };
    music(0, nothing, sizeof nothing, NULL);
}

static struct { const uint8_t *samples; uint32_t size, step; uint64_t at; int left, right; } playing[SOUNDS];

static void play(void) {
    int16_t part[2 * PART];
    while (sound_waiting() < AHEAD) {
        memset(part, 0, sizeof part);
        if (music)
            music(0, part, sizeof part, NULL);
        for (int s = 0; s < SOUNDS; s++)
            for (int i = 0; playing[s].samples && i < PART; i++) {
                const uint32_t place = playing[s].at >> 16, between = playing[s].at & 0xffff;
                if (place + 1 >= playing[s].size) {
                    playing[s].samples = NULL;
                    break;
                }
                const int one = playing[s].samples[place] - 128, two = playing[s].samples[place + 1] - 128;
                const int sample = one * 256 + (two - one) * (int)between / 256;
                part[2 * i] = loudest(part[2 * i] + sample * playing[s].left / 255);
                part[2 * i + 1] = loudest(part[2 * i + 1] + sample * playing[s].right / 255);
                playing[s].at += playing[s].step;
            }
        if (play_sound(part, PART) < PART)  // there's no sound card
            return;
    }
}

static boolean start_sound(boolean has_prefix) {
    (void)has_prefix;
    const int16_t none[2] = { 0 };
    return play_sound(none, 1) == 1;
}

static void end_sound(void) {
}

static int find_sound(sfxinfo_t *sound) {
    char name[9];
    snprintf(name, sizeof name, "ds%s", (sound->link ? sound->link : sound)->name);
    return W_CheckNumForName(name);
}

static void change_sound(int channel, int volume, int place) {  // from 0 for the left to 254 for the right
    if (channel < 0 || channel >= SOUNDS)
        return;
    playing[channel].left = (254 - place) * volume / 127;
    playing[channel].right = place * volume / 127;
}

// Doom's sounds start with the number 3, how many samples a second has, and how many there are. Each is one byte. The first 16 and the
// last 16 aren't part of the sound.
static int begin_sound(sfxinfo_t *sound, int channel, int volume, int place) {
    if (channel < 0 || channel >= SOUNDS || sound->lumpnum < 0)
        return -1;
    const uint8_t *data = W_CacheLumpNum(sound->lumpnum, PU_STATIC);
    const uint32_t room = W_LumpLength(sound->lumpnum), rate = room < 8 ? 0 : data[2] | data[3] << 8;
    uint32_t size = 0;
    if (room >= 8)
        memcpy(&size, data + 4, 4);
    if (room < 8 || data[0] != 3 || data[1] || size > room - 8 || size <= 48)
        return -1;
    playing[channel].samples = data + 8 + 16;
    playing[channel].size = size - 32;
    playing[channel].step = (rate << 16) / SOUND_RATE;
    playing[channel].at = 0;
    change_sound(channel, volume, place);
    return channel;
}

static void stop_sound(int channel) {
    if (channel >= 0 && channel < SOUNDS)
        playing[channel].samples = NULL;
}

static boolean is_playing(int channel) {
    return channel >= 0 && channel < SOUNDS && playing[channel].samples;
}

static snddevice_t devices[] = { SNDDEVICE_SB };
sound_module_t DG_sound_module = {
    devices, 1, start_sound, end_sound, find_sound, play, change_sound, begin_sound, stop_sound, is_playing, NULL,
};
int use_libsamplerate;      // Doom keeps these two with its settings
float libsamplerate_scale;

// What the music writes into a file stays in memory, see music.h.
static void *song;
static size_t song_size;

boolean song_write(const char *name, const void *data, int size) {
    (void)name;
    free(song);
    song = malloc(size);
    song_size = song ? size : 0;
    if (song)
        memcpy(song, data, size);
    return song != NULL;
}

FILE *song_open(const char *name, const char *how) {
    (void)name;
    return song_size ? fmemopen(song, song_size, how) : NULL;
}

void song_remove(const char *name) {
    (void)name;
    song_size = 0;
}

// --- The time ---

uint32_t DG_GetTicksMs(void) {
    struct timespec now;
    clock_gettime(CLOCK_MONOTONIC, &now);
    return now.tv_sec * 1000 + now.tv_nsec / 1000000;
}

void DG_SleepMs(uint32_t time) {
    play();
    usleep(time * 1000);
}

void DG_DrawFrame(void) {
    show();
    play();
}

// --- The files ---

// A file with levels stays in memory as it is. Ours is a part of this program.
static wad_file_t *open_levels(char *name) {
    extern wad_file_class_t stdc_wad_file;
    wad_file_t *file = calloc(1, sizeof *file);
    file->file_class = &stdc_wad_file;
    if (!strcmp(name, LEVELS)) {
        file->mapped = levels;
        file->length = levels_end - levels;
        return file;
    }
    FILE *from = fopen(name, "rb");
    if (!from)
        return NULL;
    fseek(from, 0, SEEK_END);
    file->length = ftell(from);
    rewind(from);
    file->mapped = malloc(file->length + 1);
    if (!file->mapped || fread(file->mapped, 1, file->length, from) != file->length)
        I_Error("There's not enough memory for %s.", name);
    fclose(from);
    return file;
}

static void close_levels(wad_file_t *file) {
    (void)file;
}

static size_t read_levels(wad_file_t *file, unsigned at, void *to, size_t size) {
    if (at >= file->length)
        return 0;
    size = size < file->length - at ? size : file->length - at;
    memcpy(to, file->mapped + at, size);
    return size;
}

wad_file_class_t stdc_wad_file = { open_levels, close_levels, read_levels };

// The linker makes Doom call these two instead of its own, which have __real_ in their names then.
boolean __real_M_FileExists(char *name);
boolean __wrap_M_FileExists(char *name) {
    return !strcmp(name, LEVELS) || __real_M_FileExists(name);
}

void __real_M_SetConfigDir(char *name);
void __wrap_M_SetConfigDir(char *name) {  // NULL, because Doom leaves it to us
    (void)name;
    __real_M_SetConfigDir(FOLDER);
}

// `run doom` plays our own levels, and `run doom doom2.wad` those in that file. Anything that starts with a - is for Doom itself.
int main(int count, char **words) {
    char *name = LEVELS, *all[count + 5];
    int first = 1, number = 0;
    if (count > 1 && words[1][0] != '-')
        name = words[first++];
    all[number++] = "doom";
    all[number++] = "-iwad";
    all[number++] = name;
    all[number++] = "-mb";  // so much memory for what's in a level. The game's own 6 MB were a lot in 1993
    all[number++] = "32";
    while (first < count)
        all[number++] = words[first++];
    doomgeneric_Create(number, all);
    // Each file with levels has its own saved games, because they don't fit to those of another one.
    const char *last = strrchr(name, '/');
    static char saves[200];
    snprintf(saves, sizeof saves, FOLDER "%s%s", strcmp(name, LEVELS) ? last ? last + 1 : name : "", strcmp(name, LEVELS) ? "-" : "");
    savegamedir = saves;
    key_fire = KEY_FIRE;  // the file with the settings can't keep these two
    key_use = KEY_USE;
    key_strafeleft = ',';
    key_straferight = '.';
    for (boolean had_menu = 0;; had_menu = menuactive) {
        doomgeneric_Tick();
        if (had_menu && !menuactive)  // you may have changed something there, and [X] doesn't leave any time for that later
            M_SaveDefaults();
    }
}
