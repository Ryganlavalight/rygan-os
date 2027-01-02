// The player for songs. RYGAN starts it when someone opens one in the Files app. It's a program like all others, because nobody knows
// what's in a file from the internet. David Reid's libraries read the songs, and RYGAN mixes what comes out with other sounds.
#define DR_MP3_IMPLEMENTATION
#define DR_MP3_NO_SIMD
#define DR_FLAC_IMPLEMENTATION
#define DR_FLAC_NO_SIMD
#define DR_WAV_IMPLEMENTATION
#include "dr_mp3.h"
#include "dr_flac.h"
#include "dr_wav.h"
#include <stdio.h>
#include <string.h>
#include "rygan.h"

#define WIDE  46
#define BAR   (WIDE - 16)
#define BLOCK 1024
#define QUEUE 12000        // so many samples wait for their turn. With less, the song could stop for a moment while RYGAN is busy, and with
                           // more, it would go on for too long after someone has clicked on Pause
#define MOST_CHANNELS 8
#define LOUDEST 10

static enum { NOTHING, MP3, FLAC, WAV } kind;
static drmp3 mp3;
static drflac *flac;
static drwav wav;
static uint32_t rate, channels;
static uint64_t length, given;  // in samples, those of the file and those that RYGAN plays
static char name[104];
static int volume = LOUDEST;

static int16_t block[BLOCK * MOST_CHANNELS];
static size_t block_size, block_at;
static int16_t from[2], to[2];  // the samples of the file before and after the place where we are now
static double place;            // between those two

static void close_song(void) {
    if (kind == MP3)
        drmp3_uninit(&mp3);
    if (kind == FLAC)
        drflac_close(flac);
    if (kind == WAV)
        drwav_uninit(&wav);
    kind = NOTHING;
}

// What's in the file decides, and not what it's called. Returns 0 if it isn't a song that we can read.
static int open_song(void) {
    close_song();
    block_size = block_at = given = 0;
    from[0] = from[1] = to[0] = to[1] = 0;
    place = 1;
    if ((flac = drflac_open_file(name, NULL))) {
        kind = FLAC;
        rate = flac->sampleRate;
        channels = flac->channels;
        length = flac->totalPCMFrameCount;
    } else if (drwav_init_file(&wav, name, NULL)) {
        kind = WAV;
        rate = wav.sampleRate;
        channels = wav.channels;
        length = wav.totalPCMFrameCount;
    } else if (drmp3_init_file(&mp3, name, NULL)) {  // it's the last one, because an MP3 file can start with anything
        kind = MP3;
        rate = mp3.sampleRate;
        channels = mp3.channels;
        length = drmp3_get_pcm_frame_count(&mp3);
    }
    if (kind && rate >= 1000 && rate <= 384000 && channels && channels <= MOST_CHANNELS && length)
        return 1;
    close_song();
    return 0;
}

// Gets the next sample of the file. Returns 0 at its end.
static int next_sample(void) {
    if (block_at == block_size) {
        block_at = 0;
        block_size = kind == MP3 ? drmp3_read_pcm_frames_s16(&mp3, BLOCK, block) : kind == FLAC
            ? drflac_read_pcm_frames_s16(flac, BLOCK, block) : kind == WAV ? drwav_read_pcm_frames_s16(&wav, BLOCK, block) : 0;
        if (!block_size)
            return 0;
    }
    from[0] = to[0];
    from[1] = to[1];
    to[0] = block[block_at * channels];
    to[1] = block[block_at * channels + (channels > 1)];  // with only one, it's on both sides
    block_at++;
    return 1;
}

// Gives RYGAN the next part of the song. Most have as many samples a second as RYGAN plays. For others, this takes what's between two
// of them. Returns 0 at the end, and -1 if nothing can play it.
static int play_more(void) {
    int16_t samples[2 * BLOCK];
    int count = 0;
    for (; count < BLOCK; count++) {
        for (; place >= 1; place--)
            if (!next_sample())
                goto end;
        for (int side = 0; side < 2; side++)
            samples[2 * count + side] = (from[side] + (to[side] - from[side]) * place) * volume / LOUDEST;
        place += (double)rate / SOUND_RATE;
    }
end:
    given += count;
    return count ? play_sound(samples, count) < 0 ? -1 : 1 : 0;
}

static void show_time(int column, int seconds) {
    char text[20];
    snprintf(text, sizeof text, "%d:%02d", seconds / 60, seconds % 60);
    put_text(column, 3, text, GREY, BLACK);
}

static const char *short_name(void) {  // without its folder
    const char *slash = strrchr(name, '/');
    return slash ? slash + 1 : name;
}

static void draw(const char *message, int plays) {
    char text[40];
    clear();
    put_text(2, 1, short_name(), WHITE, BLACK);
    if (message)
        put_text(2, 3, message, GREY, BLACK);
    button(2, 5, 6, 3, "|<", KEY_LEFT, DARK);
    button(9, 5, 12, 3, plays ? "Pause" : "Play", ' ', GREEN);
    button(22, 5, 6, 3, ">|", KEY_RIGHT, DARK);
    button(31, 5, 6, 3, "-", KEY_DOWN, DARK);
    button(38, 5, 6, 3, "+", KEY_UP, DARK);
    snprintf(text, sizeof text, "Volume %d of %d", volume, LOUDEST);
    put_text(30, 9, text, GREY, BLACK);
}

// Shows how far the song is.
static void draw_time(int seconds) {
    const int all = length / rate, lit = all && seconds < all ? seconds * BAR / all : BAR;
    show_time(2, seconds);
    fill(8, 3, lit < BAR ? lit : BAR, 1, GREEN);
    fill(8 + lit, 3, BAR - lit, 1, DARK);
    show_time(WIDE - 7, all);
}

int main(int count, char **words) {
    static const char broken[] = "This isn't a song that RYGAN can play.";
    if (count < 2) {
        puts("To hear a song, click twice on it in the Files app.");
        return 1;
    }
    snprintf(name, sizeof name, "%s", words[1]);
    window(short_name(), WIDE, 11);
    const char *message = open_song() ? NULL : broken;
    int plays = !message, shown = -1, is_new = 1;
    for (;; ask(ASK_SLEEP, 2, 0, 0, 0)) {
        int steps = 0, state = 1;
        for (char what; (what = key());) {
            volume += what == KEY_UP && volume < LOUDEST ? 1 : what == KEY_DOWN && volume ? -1 : 0;
            if (what == ' ' && kind) {
                if (!plays && !sound_waiting() && given && !next_sample())
                    open_song();  // it was at its end, so it starts again
                plays = !plays;
            }
            steps = what == KEY_RIGHT || what == KEY_LEFT ? what : steps;
            is_new = 1;
        }
        while (plays && !steps && state > 0 && sound_waiting() < QUEUE)
            state = play_more();
        if (state < 0) {
            message = "RYGAN doesn't find a sound card.";
            plays = 0;
            close_song();
            is_new = 1;
        }
        if (!state && !sound_waiting()) {  // that was all of it
            steps = KEY_RIGHT;
            plays = 0;
            is_new = 1;
        }
        if (steps && ask(ASK_NEXT, (uint64_t)name, steps == KEY_RIGHT, 0, 0)) {
            window(short_name(), WIDE, 11);
            message = open_song() ? NULL : broken;
            plays = !message;
            shown = -1;
            is_new = 1;
        }
        if (is_new)
            draw(message, plays);
        const int64_t played = given - sound_waiting();
        const int seconds = played > 0 ? played / SOUND_RATE : 0;
        if (!message && (is_new || seconds != shown))
            draw_time(shown = seconds);
        is_new = 0;
    }
}
