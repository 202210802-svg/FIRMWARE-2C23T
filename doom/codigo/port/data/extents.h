// SPDX-License-Identifier: GPL-2.0-or-later
// Copyright (C) 2026 Artur Bieniek
//
// Files on the one FAT12 or FAT16 volume of the 2C23T's NOR (the oscilloscope's USB drive):
// DOOM.DAT and SAVE.DAT. Each file is a list of cluster runs (extents).

#ifndef DMC_EXTENTS_H
#define DMC_EXTENTS_H

#include <stdint.h>

enum { DMC_F_DOOM, DMC_F_DOOMX, DMC_F_SAVE, DMC_F_CODE, DMC_F_DEMO, DMC_F_RES, DMC_NFILES };

// Extents per file: DOOM.DAT 128, SAVE.DAT 16, a demo 4, the others are not used here.
#define DMC_EXT_TOTAL 151

typedef struct {
    uint16_t lcl;  // first file cluster of the run
    uint16_t pcl;  // its FAT cluster number (2 = first data cluster)
    uint16_t n;    // clusters in the run
} dmc_extent_t;

typedef struct {
    uint32_t data;  // NOR address of cluster 2 of the volume
    uint32_t size;  // file size in bytes, 0 when the file is absent
    uint8_t cshift; // log2 of the cluster size
    uint8_t next;   // extents in use
    uint8_t max;    // extents available
    uint8_t first;  // index of the first extent in dmc_extents
} dmc_file_t;

extern dmc_file_t dmc_files[DMC_NFILES];
extern dmc_extent_t dmc_extents[DMC_EXT_TOTAL];

// Sets the extent capacity of every file and marks all files absent.
void ext_reset(void);

// Appends cluster pcl as file cluster lcl. Returns -1 when the file needs
// more extents than it has.
int ext_add(dmc_file_t *f, uint16_t lcl, uint16_t pcl);

// NOR address of byte off of the file. *run receives the bytes from there to
// the end of the extent (never past the end of the file).
uint32_t ext_phys(const dmc_file_t *f, uint32_t off, uint32_t *run);

// Reads n bytes at file offset off, split at extent boundaries. Returns -1
// when the range is outside the file.
int ext_read(int file, uint32_t off, void *dst, uint32_t n);

// 1 when the n bytes at NOR address a are all inside clusters of SAVE.DAT, the only bytes this
// program may erase or program.
int ext_writable(uint32_t a, uint32_t n);

#endif
