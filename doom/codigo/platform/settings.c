// SPDX-License-Identifier: GPL-2.0-or-later
// Copyright (C) 2026 Artur Bieniek
//
// No settings page on the 2C23T: the internal flash belongs to the oscilloscope (its firmware,
// settings and calibration), and this program never writes it.

#include "platform.h"

int settings_load(void *dst, uint32_t size, uint16_t version)
{
    (void)dst;
    (void)size;
    (void)version;
    return -1;
}

int settings_save(const void *src, uint32_t size, uint16_t version)
{
    (void)src;
    (void)size;
    (void)version;
    return 0;
}
