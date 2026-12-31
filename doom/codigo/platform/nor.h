// SPDX-License-Identifier: GPL-2.0-or-later
// Copyright (C) 2026 Artur Bieniek
//
// W25Q SPI NOR of the 2C23T on SPI2: one FAT volume, the oscilloscope's USB drive.
//
// Reads are polled and go through a cache of 128 B lines in the SRAM behind the program.
// Requests of the queue API complete before they return. nor_erase and nor_program only touch
// SAVE.DAT: ext_writable() of the data layer refuses every other address.

#pragma once

#include <stdbool.h>
#include <stdint.h>

enum { NOR_PRIO_REC = 0, NOR_PRIO_COL = 1, NOR_PRIO_FLAT = 2 };

// Takes over SPI2, wakes the chip and reads the JEDEC ID. Returns 0 when the ID looks
// like a real chip (not 000000 or FFFFFF). Called by plat_init.
int nor_init(void);
uint32_t nor_jedec(void);
uint8_t nor_status(uint8_t cmd);  // 0x05, 0x35 or 0x15

// SPI clock: 0 the oscilloscope's (APB1 / 8), 1 twice that. Empties the cache.
void nor_speed(int fast);

void nor_read(uint32_t phys, void *dst, uint32_t n);
// Returns a ticket (> 0). dst must stay valid until the ticket is done.
int nor_read_async(uint32_t phys, void *dst, uint32_t n, int prio);
bool nor_done(int ticket);
void nor_wait(int ticket);
void nor_wait_all(void);

// Column read when the bus is free: the header goes out now, the DMA moves the data while
// the caller works. A column read still on the bus is ended first. Returns 0 when started,
// -1 when queued requests own the bus or n is 0 or over 256 (the caller queues the read
// instead). Sync reads, queued requests, nor_wait_all, erase and program end it too.
int nor_col_start(uint32_t phys, void *dst, uint32_t n);
// Ends the column read on the bus, if there is one, and returns at once otherwise.
void nor_col_wait(void);

// Erase of the 4 KB sector (cmd NOR_ERASE_4K) or the 64 KB block (NOR_ERASE_64K) at phys,
// aligned to its size, and page program (any length, split at 256 B pages). 0 on success, -1
// on timeout or when the write enable latch did not set.
#define NOR_ERASE_4K  0x20u
#define NOR_ERASE_64K 0xD8u
int nor_erase(uint32_t phys, unsigned cmd);
static inline int nor_erase4k(uint32_t phys) { return nor_erase(phys, NOR_ERASE_4K); }
int nor_program(uint32_t phys, const void *src, uint32_t n);

// Raises CS.
void nor_recover(void);

struct nor_stats {
    uint32_t sync, async_chunks, errors;
    uint32_t isr_cycles;  // DWT cycles in the DMA1 ch2 interrupt, summed
    union {
        // NOR_PROFILE=1 builds, sync DMA reads: cycles in the header, DMA arming,
        // transfer wait and finish phases
        struct {
            uint32_t prof[4], prof_n;
        };
        // Other builds: nor_read_async and nor_col_start requests, bytes requested by
        // nor_read, nor_read_async and nor_col_start, DWT cycles inside nor_read, nor_wait,
        // nor_wait_all, nor_col_wait and nor_col_start's end of the column read before it (0
        // in the NOR_POLLED build)
        struct {
            uint32_t async, bytes, wait;
        };
    };
};

extern volatile struct nor_stats nor_stats;
