// Sound: a driver for Intel's HD Audio, which nearly every PC since about 2005 has, and what mixes the sounds of all programs.
// The card plays from a ring in the memory, round and round. The timer always puts a little more in there than the card needs until
// its next tick. What really makes the sound is a second chip, the codec. Each maker connects its parts in another way, so this asks
// it for a list and looks for a way from the plugs to something that turns numbers into sound.
// shortcut: a plug for headphones doesn't make the speakers silent, and there's no sound through HDMI. Add both when RYGAN runs on
// laptops and screens where that matters
#include "program.h"

#define HD_AUDIO     0x0403      // how such a card introduces itself on the PCI bus

// The card's registers, counted in bytes from its place in memory.
#define STREAMS      0x00        // how many it has, for both directions
#define CONTROL      0x08
#define CODECS       0x0e        // one bit for each codec that's there
#define QUESTIONS    0x40        // a ring with what we ask the codecs,
#define ANSWERS      0x50        // and one with what they say. Both have these:
#define RING_HIGH    0x04
#define RING_WRITTEN 0x08
#define RING_READ    0x0a        // or for answers, after how many the card waits for us
#define RING_ON      0x0c
#define RING_NEWS    0x0d
#define RING_SIZE    0x0e
#define RING_COUNT   256

#define STREAM       0x80        // the registers of the first stream. Each one has 32 bytes of them:
#define PLACE        0x04        // where the card is right now
#define LENGTH       0x08
#define LAST         0x0c
#define FORMAT       0x12
#define PIECES       0x18
#define RESET        1
#define RUN          2
#define OUR_STREAM   1           // codecs know a stream by a number
#define OUR_FORMAT   0x4011      // 44,100 samples a second, 16 bits, left and right

// What we can ask a codec. Every part of it has a number, and number 0 is the codec itself.
#define GET          0xf0000     // with one of these:
#define PARTS        0x04        // how many parts are in this one, and the number of the first
#define GROUP_KIND   0x05
#define PART_KIND    0x09
#define PLUG_CAN     0x0c
#define INPUT_LEVEL  0x0d
#define INPUTS       0x0e        // how many other parts this one can get its sound from
#define OUTPUT_LEVEL 0x12
#define GET_INPUTS   0xf0200     // their numbers, 4 at a time
#define GET_PLUG     0xf1c00     // what's on the outside of the PC there
#define SET_FORMAT   0x20000
#define SET_LEVEL    0x30000
#define SET_INPUT    0x70100
#define SET_POWER    0x70500
#define SET_STREAM   0x70600
#define SET_PLUG     0x70700
#define SET_AMPLIFIER 0x70c00

enum { CONVERTER, MIXER = 2, SWITCH = 3, PLUG = 4 };  // the kinds of parts that matter here
enum { LINE_OUT, SPEAKER, HEADPHONES };               // and the kinds of plugs

#define FRAME        (2 * sizeof(int16_t))            // one sample for the left and one for the right
#define RING         16384                            // so many of them fit in the ring that the card plays
#define AHEAD        3072                             // and so many are always ready. That's 70 ms, because a VM may have to wait
#define MOST_DEEP    6                                // so many parts can be behind each other, from the plug on

struct question { uint32_t codec, part; };

static volatile uint8_t *card, *stream;
static volatile uint32_t *questions;
static volatile uint64_t *answers;
static int16_t *ring;
static size_t written;             // the place in the ring up to which there is sound
static volatile int is_on;

static struct voice {              // what a program wants to play
    int16_t *volatile samples;     // or NULL if it's silent
    volatile size_t added, taken;
} voices[PROGRAMS + HIDDEN];

static volatile uint8_t *reg8(uint32_t which) { return card + which; }
static volatile uint16_t *reg16(uint32_t which) { return (volatile uint16_t *)(card + which); }
static volatile uint32_t *reg32(uint32_t which) { return (volatile uint32_t *)(card + which); }

static uint64_t place_of(const volatile void *memory) {
    return (const volatile uint8_t *)memory - memory_window;
}

// Waits until some bits of a register are like this. Returns 0 if that takes too long.
static int wait_for(const volatile uint8_t *at, uint8_t bits, uint8_t value) {
    for (const uint64_t end = ticks + 10; (*at & bits) != value; job_sleep(0))
        if (ticks > end)
            return 0;
    return 1;
}

// Asks a part of a codec, or tells it something. Returns the answer, or 0 if there is none.
static uint32_t ask(struct question q, uint32_t what) {
    const uint16_t before = *reg16(ANSWERS + RING_WRITTEN), next = (*reg16(QUESTIONS + RING_WRITTEN) + 1) % RING_COUNT;
    questions[next] = q.codec << 28 | q.part << 20 | what;
    *reg16(QUESTIONS + RING_WRITTEN) = next;
    for (const uint64_t end = ticks + 5; *reg16(ANSWERS + RING_WRITTEN) == before;)
        if (ticks > end)
            return 0;
    *reg8(ANSWERS + RING_NEWS) = 5;  // we have seen it, so the card can go on
    return answers[*reg16(ANSWERS + RING_WRITTEN) % RING_COUNT];
}

// How loud a part is when it changes nothing. In its answer, that's in the lowest bits.
static void set_level(struct question q, int group, int is_input, int number) {
    const uint32_t has_own = ask(q, GET | PART_KIND) & 8;
    const uint32_t can = ask((struct question){ q.codec, has_own ? q.part : (uint32_t)group }, GET | (is_input ? INPUT_LEVEL : OUTPUT_LEVEL));
    ask(q, SET_LEVEL | (is_input ? 0x4000 : 0x8000) | 0x3000 | number << 8 | (can & 0x7f));
}

static uint32_t input_of(struct question q, int number) {
    const int is_long = ask(q, GET | INPUTS) >> 7 & 1, in_one = is_long ? 2 : 4;  // some codecs have more than 127 parts
    return ask(q, GET_INPUTS | (number / in_one * in_one)) >> number % in_one * (is_long ? 16 : 8) & (is_long ? 0x7fff : 0x7f);
}

// Opens the way from a converter to this part, if there is one. Returns whether that worked.
// shortcut: a list of inputs can also say "from 5 to 9", and this only sees the 5 and the 9. Read the others, too, if a PC stays silent
static int open_way(struct question q, int group, int depth) {
    const uint32_t about = ask(q, GET | PART_KIND), kind = about >> 20 & 15;
    if (about >> 9 & 1 || depth == MOST_DEEP)  // the first one means that it's for a digital cable
        return 0;
    ask(q, SET_POWER);
    if (kind == CONVERTER) {
        ask(q, SET_STREAM | OUR_STREAM << 4);
        ask(q, SET_FORMAT | OUR_FORMAT);
        set_level(q, group, 0, 0);
        return 1;
    }
    if (kind != MIXER && kind != SWITCH && (kind != PLUG || depth))
        return 0;
    const int count = ask(q, GET | INPUTS) & 0x7f;
    for (int i = 0; i < count; i++) {
        if (!open_way((struct question){ q.codec, input_of(q, i) }, group, depth + 1))
            continue;
        if (kind != MIXER && count > 1)
            ask(q, SET_INPUT | i);
        if (about & 2)
            set_level(q, group, 1, kind == PLUG ? 0 : i);
        if (about & 4)
            set_level(q, group, 0, 0);
        return 1;
    }
    return 0;
}

// Finds the plugs and speakers of a codec, and opens the way to them. Returns how many there are.
static int open_codec(uint32_t codec) {
    int found = 0;
    const uint32_t groups = ask((struct question){ codec, 0 }, GET | PARTS);
    for (uint32_t group = groups >> 16 & 0xff, end = group + (groups & 0xff); group < end; group++) {
        const struct question q = { codec, group };
        if ((ask(q, GET | GROUP_KIND) & 0x7f) != 1)  // or it's for something else, like a modem
            continue;
        ask(q, SET_POWER);
        job_sleep(1);
        const uint32_t parts = ask(q, GET | PARTS);
        for (uint32_t part = parts >> 16 & 0xff, last = part + (parts & 0xff); part < last; part++) {
            const struct question plug = { codec, part };
            if ((ask(plug, GET | PART_KIND) >> 20 & 15) != PLUG)
                continue;
            const uint32_t can = ask(plug, GET | PLUG_CAN), about = ask(plug, GET_PLUG), kind = about >> 20 & 15;
            if (!(can & 0x10) || about >> 30 == 1 || kind > HEADPHONES || !open_way(plug, group, 0))
                continue;
            ask(plug, SET_PLUG | 0x40 | (kind == HEADPHONES && can & 8 ? 0x80 : 0));
            if (can & 0x10000)
                ask(plug, SET_AMPLIFIER | 2);
            found++;
        }
    }
    return found;
}

static int start_rings(void) {
    uint8_t *memory = memory_take(PAGE);
    if (!memory)
        return 0;
    questions = (volatile uint32_t *)memory;
    answers = (volatile uint64_t *)(memory + PAGE / 2);
    *reg8(QUESTIONS + RING_ON) = *reg8(ANSWERS + RING_ON) = 0;
    *reg32(QUESTIONS) = place_of(questions);
    *reg32(QUESTIONS + RING_HIGH) = place_of(questions) >> 32;
    *reg32(ANSWERS) = place_of(answers);
    *reg32(ANSWERS + RING_HIGH) = place_of(answers) >> 32;
    *reg8(QUESTIONS + RING_SIZE) = *reg8(ANSWERS + RING_SIZE) = 2;  // that's 256
    *reg16(QUESTIONS + RING_READ) = 0x8000;        // back to the start. The card says when it's there,
    wait_for(reg8(QUESTIONS + RING_READ + 1), 0x80, 0x80);
    *reg16(QUESTIONS + RING_READ) = 0;             // and then it has to hear that it's enough
    wait_for(reg8(QUESTIONS + RING_READ + 1), 0x80, 0);
    *reg16(QUESTIONS + RING_WRITTEN) = 0;
    *reg16(ANSWERS + RING_WRITTEN) = 0x8000;
    *reg16(ANSWERS + RING_READ) = 1;
    *reg8(QUESTIONS + RING_ON) = 2;
    *reg8(ANSWERS + RING_ON) = 3;
    return 1;
}

// Tells the card where the ring is and lets it run.
static int start_stream(void) {
    struct piece { uint64_t at; uint32_t length, tells; } *pieces = memory_take(PAGE);
    ring = memory_take(RING * FRAME);
    if (!pieces || !ring)
        return 0;
    stream = card + STREAM + (*reg16(STREAMS) >> 8 & 15) * 32;  // those for recording come first
    *stream = RESET;
    wait_for(stream, RESET, RESET);
    *stream = 0;
    wait_for(stream, RESET, 0);
    for (int i = 0; i < 2; i++)                    // it wants at least two pieces
        pieces[i] = (struct piece){ place_of(ring) + i * RING / 2 * FRAME, RING / 2 * FRAME, 0 };
    *(volatile uint32_t *)(stream + PIECES) = place_of(pieces);
    *(volatile uint32_t *)(stream + PIECES + 4) = place_of(pieces) >> 32;
    *(volatile uint32_t *)(stream + LENGTH) = RING * FRAME;
    *(volatile uint16_t *)(stream + LAST) = 1;
    *(volatile uint16_t *)(stream + FORMAT) = OUR_FORMAT;
    *(volatile uint32_t *)stream = OUR_STREAM << 20 | RUN;
    return 1;
}

static int start_card(uint32_t device) {
    pci_allow(device, PCI_MEMORY | PCI_MASTER);
    card = memory_device(pci_place(device, PCI_PLACE), 4 * PAGE);
    if (!card)
        return 0;
    *reg32(CONTROL) = 0;
    wait_for(reg8(CONTROL), 1, 0);
    job_sleep(1);
    *reg32(CONTROL) = 1;
    if (!wait_for(reg8(CONTROL), 1, 1))
        return 0;
    job_sleep(2);                                  // the codecs need a moment to say that they're there
    const uint16_t codecs = *reg16(CODECS);
    int found = 0;
    if (!codecs || !start_rings())
        return 0;
    for (uint32_t codec = 0; codec < 15; codec++)
        if (codecs >> codec & 1)
            found += open_codec(codec);
    return found && start_stream();
}

// The first program that plays something starts the card. So if there's something strange about it, RYGAN itself still starts.
// Returns 0 if there is none.
static int start(void) {
    static char lock;
    static int tried;
    HOLD(lock);
    for (int i = 0; !tried && !is_on && (i = pci_find(PCI_KIND, 0xffff0000, HD_AUDIO << 16, i)) >= 0; i++)  // a graphics card may be one, too
        is_on = start_card(pci_list[i]);
    tried = 1;
    return is_on;
}

int64_t sound_play(int number, const int16_t *samples, size_t count) {
    struct voice *v = &voices[number];
    if (!start())
        return -1;
    if (!v->samples) {
        v->added = v->taken = 0;
        v->samples = memory_take(SOUND_ROOM * FRAME);
        if (!v->samples)
            return 0;
    }
    const size_t room = SOUND_ROOM - (v->added - v->taken), at = v->added % SOUND_ROOM;
    count = count < room ? count : room;
    const size_t first = count < SOUND_ROOM - at ? count : SOUND_ROOM - at;  // the rest goes to the start
    memcpy(v->samples + 2 * at, samples, first * FRAME);
    memcpy(v->samples, samples + 2 * first, (count - first) * FRAME);
    v->added += count;
    return count;
}

size_t sound_waiting(int number) {
    return voices[number].added - voices[number].taken;
}

void sound_end(int number) {
    const uint64_t flags = interrupts_off();
    int16_t *samples = voices[number].samples;
    voices[number] = (struct voice){ 0 };
    interrupts_restore(flags);
    if (samples)
        memory_give_back(samples);
}

void sound_tick(void) {
    if (!is_on)
        return;
    const size_t now = *(volatile uint32_t *)(stream + PLACE) / FRAME % RING;
    size_t ready = (written + RING - now) % RING;
    if (ready > AHEAD) {                           // the timer was late, and the card has played older sound
        written = now;
        ready = 0;
    }
    for (; ready < AHEAD; ready++, written = (written + 1) % RING) {
        int left = 0, right = 0;
        for (struct voice *v = voices; v < voices + PROGRAMS + HIDDEN; v++)
            if (v->samples && v->taken != v->added) {
                const int16_t *sample = v->samples + 2 * (v->taken++ % SOUND_ROOM);
                left += sample[0];
                right += sample[1];
            }
        ring[2 * written] = left < -32768 ? -32768 : left > 32767 ? 32767 : left;
        ring[2 * written + 1] = right < -32768 ? -32768 : right > 32767 ? 32767 : right;
    }
}

void sound_off(void) {
    if (is_on)
        *(volatile uint32_t *)stream = 0;
    is_on = 0;
}
