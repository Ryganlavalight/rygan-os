// The part of Chocolate Doom that plays the music asks a library for sound, SDL. doom.c does the little that it needs, and everything
// happens one after the other here, so nothing has to wait for anything else.
#pragma once
#include <stdint.h>
#include <stddef.h>

typedef uint8_t Uint8;
typedef uint16_t Uint16;
typedef void SDL_mutex;
typedef void SDL_cond;
#define SDL_CreateMutex()       NULL
#define SDL_DestroyMutex(mutex) ((void)(mutex))
#define SDL_LockMutex(mutex)    ((void)(mutex))
#define SDL_UnlockMutex(mutex)  ((void)(mutex))
#define SDL_CreateCond()        NULL
#define SDL_DestroyCond(cond)   ((void)(cond))
#define SDL_CondSignal(cond)    ((void)(cond))
#define SDL_CondWait(cond, mutex) sound_wait()
void sound_wait(void);

enum { SDL_INIT_AUDIO = 1, SDL_AUDIO_ALLOW_FREQUENCY_CHANGE = 1, AUDIO_S16SYS = 16, SDL_MIX_MAXVOLUME = 128, MIX_CHANNEL_POST = -2 };
#define SDL_Init(what)          0
#define SDL_QuitSubSystem(what) ((void)0)
#define SDL_PauseAudio(how)     ((void)0)
#define Mix_OpenAudioDevice(...) 0
#define Mix_CloseAudio()        ((void)0)
#define Mix_HookMusic(what, data) ((void)0)
#define Mix_GetError()          ""
#define Mix_QuerySpec(rate, format, channels) (*(rate) = 44100, *(format) = AUDIO_S16SYS, *(channels) = 2, 1)
int Mix_RegisterEffect(int channel, void (*effect)(int, void *, int, void *), void *done, void *data);
void SDL_MixAudioFormat(uint8_t *to, const uint8_t *from, int format, unsigned size, int volume);
#define SDL_SwapBE16(number)    __builtin_bswap16(number)
#define SDL_SwapBE32(number)    __builtin_bswap32(number)
