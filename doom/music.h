// Every file of Chocolate Doom's music starts with this. Here is what's different in doomgeneric.
#pragma once
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "SDL.h"

// The music goes through a file, from Doom's own format to MIDI. doom.c keeps that one in memory. m_misc.h has the first of these.
#define M_WriteFile song_write
#define M_fopen     song_open
#define M_remove    song_remove
FILE *song_open(const char *name, const char *how);
void song_remove(const char *name);

// This one chooses which mistakes of the first versions the music should have.
typedef enum { opl_doom1_1_666, opl_doom2_1_666, opl_doom_1_9 } opl_driver_ver_t;

#define const  // doomgeneric has the same things without it
#define PACKED_STRUCT(...) struct __VA_ARGS__ __attribute__((packed))
#define I_Realloc realloc
