// DOOM launcher appended to an unchanged r7: nothing of r7 moves. Two branches
// of r7 are redirected: ui_handle_keys -> ui_handle_menu_keys (addon_menu_keys) and
// the line of key hints in the menu (addon_menu_hints).
#include "board.h"
#include "doom_launch.h"
#include "gfx.h"
#include "siggen.h"
#include "settings.h"
#include "ui_fonts.h"
#include "ui_icons.h"
#include "ui_palette.h"
#include "ui_skin.h"
#include "usb_msc.h"
#include "w25q.h"

// As in r7's usb_msc.c.
typedef struct {
    uint8_t valid, type, sectors_per_cluster, fat_count;
    uint16_t bytes_per_sector;
    uint32_t part_lba, fat_lba, sectors_per_fat, root_lba, root_dir_sectors, root_cluster, data_lba, total_sectors;
} raw_fat_volume_t;
_Static_assert(sizeof(raw_fat_volume_t) == 40, "layout of r7");

// r7's own functions; tools/addon.py gives their addresses.
extern uint8_t raw_fat_mount(raw_fat_volume_t *fat);
extern uint8_t raw_fat_geometry_valid(const raw_fat_volume_t *fat);
extern uint32_t raw_fat_cluster_count(const raw_fat_volume_t *fat);
extern uint8_t raw_fat_next_cluster(const raw_fat_volume_t *fat, uint32_t cluster, uint32_t *next);
extern uint8_t raw_fat_read_sector(const raw_fat_volume_t *fat, uint32_t lba, uint8_t *dst);
extern void ui_handle_menu_keys(uint32_t events);
extern void ui_note_runtime_settings(void);
extern void ui_render_job(uint32_t job);
extern volatile uint32_t r7_ui_overlay;
extern uint8_t msc_root_shadow[4096]; // r7 reads directories into it too
enum { R7_OVERLAY_MODE_MENU = 1 };

static uint32_t le(const uint8_t *p, uint8_t n) {
    uint32_t v = 0;
    while (n--) v = v << 8 | p[n];
    return v;
}

static usb_file_map_t map_file(const uint8_t name[11], usb_file_run_t *runs, uint8_t max, uint8_t *count, uint32_t *size) {
    raw_fat_volume_t fat;
    uint8_t *sector = msc_root_shadow;
    uint32_t cluster = 0, left = 0, cluster_bytes;

    if (!raw_fat_mount(&fat) || fat.bytes_per_sector > sizeof(msc_root_shadow) || !raw_fat_geometry_valid(&fat) || fat.type == 32u)
        return USB_FILE_MISSING;
    cluster_bytes = (uint32_t)fat.bytes_per_sector * fat.sectors_per_cluster;
    for (uint32_t i = 0; i < fat.root_dir_sectors && !cluster; ++i) {
        if (!raw_fat_read_sector(&fat, fat.root_lba + i, sector)) return USB_FILE_MISSING;
        for (uint32_t off = 0; off < fat.bytes_per_sector; off += 32u) {
            const uint8_t *entry = &sector[off];
            uint8_t same = 1;
            if (!entry[0]) return USB_FILE_MISSING;
            if (entry[11] & 0x18u) continue; // long names, folders and the label
            for (uint8_t c = 0; c < 11u; ++c) if (entry[c] != name[c]) same = 0;
            if (!same) continue;
            cluster = le(entry + 26, 2);
            *size = left = le(entry + 28, 4);
            if (!left) return USB_FILE_OK;
            break;
        }
    }
    if (!cluster) return USB_FILE_MISSING;
    while (left) {
        uint32_t addr, len = left < cluster_bytes ? left : cluster_bytes;
        if (cluster < 2u || cluster - 2u >= raw_fat_cluster_count(&fat)) return USB_FILE_PIECES;
        addr = (fat.data_lba + (cluster - 2u) * fat.sectors_per_cluster) * fat.bytes_per_sector;
        if (*count && runs[*count - 1u].addr + runs[*count - 1u].len == addr) {
            runs[*count - 1u].len += len;
        } else {
            if (*count == max) return USB_FILE_PIECES;
            runs[*count].addr = addr;
            runs[*count].len = len;
            ++*count;
        }
        left -= len;
        if (left && !raw_fat_next_cluster(&fat, cluster, &cluster)) return USB_FILE_PIECES;
    }
    return USB_FILE_OK;
}

usb_file_map_t usb_msc_map_file(const uint8_t name[11], usb_file_run_t *runs, uint8_t max, uint8_t *count, uint32_t *size) {
    usb_file_map_t result;
    *count = 0;
    *size = 0;
    if (!usb_msc_storage_begin()) return USB_FILE_BUSY;
    result = map_file(name, runs, max, count, size);
    usb_msc_storage_end();
    return result;
}

// r7 leaves this word unused and never clears it, hence the mark.
extern volatile uint32_t addon_error;
enum { ERROR_MARK = 0xD00D2300 };

static void text_at(int16_t x, int16_t y, const lcd_font_t *font, const char *text, uint16_t color, uint16_t back) {
    gfx_text(x, y, font, text, color, back);
}

// As ui_draw_keycap() of r7.
static int16_t keycap(int16_t x, const lcd_font_t *font, const char *text) {
    uint16_t w = (uint16_t)(gfx_text_width(font, text) + 10u);
    gfx_card(x, 213, w, 16, 4, S_KEY_RIM_HI, S_KEY_RIM_LO);
    gfx_card((int16_t)(x + 1), 214, (uint16_t)(w - 2u), 14, 3, S_KEY_HI, S_KEY_LO);
    text_at((int16_t)(x + 5), font == &font_icons ? 215 : 214, font, text, D_TEXT, S_KEY_LO);
    return (int16_t)(x + w + 5);
}

static int16_t label(int16_t x, const char *text) {
    text_at(x, 214, &font_small, text, S_LABEL, S_GLASS_LO);
    return (int16_t)(x + gfx_text_width(&font_small, text) + 14);
}

// The bottom line of the menu, in place of r7's ui_draw_key_hints(choose, open, 0).
__attribute__((section(".entry"), used))
void addon_menu_hints(void) {
    uint32_t error = addon_error ^ ERROR_MARK;
    skin_panel(6, 205, 308, 32, 6);
    if (error && error <= DOOM_LAUNCH_BAD_APP) {
        const char *text = "DOOM.APP is damaged: copy it again";
        if (error == DOOM_LAUNCH_NO_APP) text = "DOOM.APP is not on the USB drive";
        if (error == DOOM_LAUNCH_NO_DATA) text = "DOOM.DAT is not on the USB drive";
        if (error == DOOM_LAUNCH_BUSY) text = "The computer is using the USB drive";
        text_at((int16_t)((320 - gfx_text_width(&font_small, text)) / 2), 214, &font_small, text, D_RED, S_GLASS_LO);
        return;
    }
    uint16_t w = (uint16_t)(gfx_text_width(&font_icons, ICON_MOVE_SM) + gfx_text_width(&font_icons, ICON_PLAYPAUSE_SM) +
                            gfx_text_width(&font_small, "chooseopenSAVEDOOM") + 3u * 15u + 2u * 14u);
    int16_t x = (int16_t)((320 - w) / 2);
    x = label(keycap(x, &font_icons, ICON_MOVE_SM), "choose");
    x = label(keycap(x, &font_icons, ICON_PLAYPAUSE_SM), "open");
    (void)label(keycap(x, &font_small, "SAVE"), "DOOM");
}

__attribute__((section(".entry"), used))
void addon_menu_keys(uint32_t events) {
    if (r7_ui_overlay == R7_OVERLAY_MODE_MENU) {
        addon_error = 0;
        if (events & KEY_SAVE) {
            uint32_t error = doom_launch_check();
            if (!error) {
                // As before switching off: nothing is lost while the game runs.
                ui_note_runtime_settings();
                siggen_shutdown();
                settings_flush();
                error = doom_launch(); // returns only after an error
            }
            addon_error = ERROR_MARK ^ error;
            ui_render_job(0); // UI_RENDER_FULL
            return;
        }
    }
    ui_handle_menu_keys(events);
}
