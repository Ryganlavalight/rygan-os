// For test-sound.sh: plays a high note for 4 seconds, and asks for nonsense.
#include <math.h>
#include <stdio.h>
#include "programs/rygan.h"

int main(void) {
    static int16_t samples[2 * SOUND_RATE];
    draw_dots(0, 0, (const uint32_t[]){ WHITE }, 1, 1);  // does nothing without a window
    for (int i = 0; i < SOUND_RATE; i++)
        samples[2 * i + 1] = 6000 * sin(i * 2 * 3.14159265358979 * 3000 / SOUND_RATE);  // only on the right
    printf("%s\n", play_sound(samples, 0) ? "WRONG, or there's no sound card" : "there is a sound card");
    for (int second = 0; second < 4; second++)
        for (int at = 0, taken; at < SOUND_RATE; at += taken)
            if (!(taken = play_sound(samples + 2 * at, SOUND_RATE - at < SOUND_ROOM ? SOUND_RATE - at : SOUND_ROOM)))
                sleep(1);
            else if (taken < 0)
                return 1;
    while (sound_waiting())
        sleep(1);
    printf("the note is over\n");
    play_sound((const int16_t *)0xffffffff80000000, 100);
    printf("WRONG\n");
}
