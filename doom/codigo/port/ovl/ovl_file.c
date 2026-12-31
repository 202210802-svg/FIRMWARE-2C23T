// SPDX-License-Identifier: GPL-2.0-or-later
// Copyright (C) 2026 Artur Bieniek
//
// The overlays (the DOOMCODE.DMC of the DMC-100) follow the program in the file the
// oscilloscope loads, so they are already in SRAM: tools/pack_app.py puts them at __code_load.

#include <string.h>

#include "ovl.h"

extern const uint8_t __code_load[];

int32_t ovl_file_size(void)
{
    uint32_t total;
    memcpy(&total, __code_load + 32, 4);  // struct code_hdr of ovl.c
    return memcmp(__code_load, "DMCCODE", 8) ? -1 : (int32_t)total;
}

void ovl_file_read(uint32_t off, void *dst, uint32_t n) { memcpy(dst, __code_load + off, n); }
