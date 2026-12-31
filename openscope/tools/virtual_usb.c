// The real serial endpoint, buffer and command parser of src/usb_msc.c. Only
// the bus is missing: packets are carried between the packet memory and a port.
#include <unistd.h>
#include "../tests/sparse_regs.h"
static uint16_t virtual_reg16[4096];
#undef REG16
#define REG16(addr) (virtual_reg16[((addr) / 2u) % 4096u])
#include "../src/usb_msc.c"
#include "virtual_usb.h"

// No drive behind this port.
void w25q_init(void) {}
uint32_t w25q_capacity_bytes(void) { return 0; }
uint8_t w25q_read(uint32_t addr, uint8_t *dst, uint16_t len) { (void)addr; (void)dst; (void)len; return 0; }
uint8_t w25q_write_sector(uint32_t addr, const uint8_t *src) { (void)addr; (void)src; return 0; }
uint8_t w25q_write_sector_busy(void) { return 0; }
uint8_t screenshot_render_current(uint32_t offset, uint8_t *dst, uint16_t len) {
    (void)offset; (void)dst; (void)len;
    return 0;
}
uint8_t bootloader_readable(void) { return 0; }
uint8_t bootloader_vectors_valid(const uint8_t *data) { (void)data; return 0; }
const uint8_t *bootloader_source(void) { return 0; }
uint32_t bootloader_crc32(const uint8_t *data, uint32_t len) { (void)data; return len; }
uint16_t bootloader_describe(char *out, uint16_t capacity, uint32_t crc, const char *version) {
    (void)out; (void)capacity; (void)crc; (void)version;
    return 0;
}

void virtual_usb_init(void) {
    usb_configured = 1;
}

void virtual_usb_receive(const uint8_t *packet, uint16_t len) {
    pma_write(USB_EP3_RX, packet, len);
    USB_PMA16(3u * 8u + 6u) = len;
    cdc_receive_command();
    cdc_poll_command();
}

// One packet each time, so the port is no faster than the device can count on.
void virtual_usb_send(int port) {
    uint8_t packet[USB_EP3_SIZE];
    if (!cdc_tx_busy) return;
    uint16_t len = USB_PMA16(3u * 8u + 2u);
    pma_read(USB_EP3_TX, packet, len);
    // Nobody reads: the packet waits in the endpoint, as on the device.
    if (write(port, packet, len) == (ssize_t)len) cdc_tx_complete();
}
