// A question of our own for the bootloader, next to those in limine.h: where is RYGAN's CD in the memory? On a PC that starts with
// UEFI, the bootloader has loaded all of it, because RYGAN may not have a driver for what it came from, like a USB stick.
#pragma once
#include <stdint.h>

#define CD_REQUEST_ID { 0xc7b1dd30df4c8b88, 0x0a82e883a194f07b, 0x5259474e20434421, 0x9d3f1c6a7be25084 }

struct cd_response {
    uint64_t revision;
    uint8_t *start;  // as RYGAN sees it
    uint64_t size;   // in bytes
    uint64_t room;   // the same with the free memory that comes after it, in case RYGAN has to keep its files there
};

struct cd_request {
    uint64_t id[4];
    uint64_t revision;
    struct cd_response *response;
};
