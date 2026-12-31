#pragma once

#include <stdint.h>

// DOOM lives on the USB drive, not in this firmware: DOOM.APP is a program that
// is linked to run from SRAM, where the oscilloscope keeps its picture. It is
// checked, copied over the oscilloscope's RAM and started. On quitting it jumps
// back to this firmware's reset handler, which starts as after power-on.
#define DOOM_APP_NAME "DOOM    APP"
#define DOOM_APP_LOAD 0x20008000u // below it: DOOM's own data and stack
#define DOOM_APP_LIMIT 0x20034000u // above it: the stack this code runs on
#define DOOM_APP_MAGIC0 0x33324332u // "2C23"
#define DOOM_APP_MAGIC1 0x4D4F4F44u // "DOOM"
#define DOOM_APP_FORMAT 1u

// The first 32 bytes of the file. The program follows at offset 32.
typedef struct {
    uint32_t magic0;
    uint32_t magic1;
    uint32_t format;
    uint32_t load;
    uint32_t size;  // bytes of the program, a multiple of 4
    uint32_t crc;   // CRC-32 (IEEE) of the program
    uint32_t stack; // initial stack pointer
    uint32_t entry; // reset handler, Thumb bit set
} doom_app_header_t;

typedef enum {
    DOOM_LAUNCH_OK,
    DOOM_LAUNCH_BUSY,    // the PC is using the drive
    DOOM_LAUNCH_NO_APP,  // no DOOM.APP on the drive
    DOOM_LAUNCH_NO_DATA, // no DOOM.DAT on the drive
    DOOM_LAUNCH_BAD_APP, // damaged, of another format or in too many pieces
} doom_launch_t;

uint8_t doom_app_header_valid(const doom_app_header_t *h, uint32_t file_size);
// Checks both files. Changes nothing, so the oscilloscope goes on after an error.
doom_launch_t doom_launch_check(void);
// Checks again, then starts DOOM and does not return. After an error it returns.
doom_launch_t doom_launch(void);
