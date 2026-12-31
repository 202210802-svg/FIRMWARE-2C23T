#pragma once
#include <stdint.h>

// The USB side of tools/virtual_device.c, apart because usb_msc.c needs its
// registers replaced.
void virtual_usb_init(void);
void virtual_usb_receive(const uint8_t *packet, uint16_t len);
void virtual_usb_send(int port);
