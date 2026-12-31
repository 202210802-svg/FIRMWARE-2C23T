// The firmware on a PC, behind a pseudo-terminal that speaks the same USB
// serial protocol as the device. The user interface, the measurements and the
// command parser are the real ones; only the FPGA is replaced by formulas.
//
//   make virtual-device
//   build/virtual-device /tmp/2c23t        (a link to the serial port)
//
// CH1 sees a 1 kHz, 3.3 V square wave, as from a calibration terminal. CH2 is
// wired to the signal generator.

#define _GNU_SOURCE
#include <fcntl.h>
#include <math.h>
#include <poll.h>
#include <signal.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <termios.h>
#include <time.h>
#include <unistd.h>

#include "../tests/sparse_regs.h"
#define __asm__
#define volatile(...)
#define dmm_current_mode dmm_wire_mode
#include "../src/dmm.c"
#undef dmm_current_mode
#undef volatile
#undef __asm__
#include "../src/ui.c"
#include "../src/font.c"
#define lcd_flush_pending lcd_flush_pending_hardware_unused
#include "host_display.h"
#undef lcd_flush_pending
void lcd_flush_pending(void) { dirty_reset(); }
#include "../src/gfx.c"
#include "../src/ui_fonts.c"
#include "../src/fft.c"
#include "virtual_usb.h"

static double now_s(void) {
    struct timespec t;
    clock_gettime(CLOCK_MONOTONIC, &t);
    return (double)t.tv_sec + (double)t.tv_nsec * 1e-9;
}

uint32_t board_millis(void) { return (uint32_t)(uint64_t)(now_s() * 1000.0); }
uint32_t board_wall_cycles(void) { return (uint32_t)(uint64_t)(now_s() * 240e6); }
uint32_t load_counter_read(void) { return 0; }
uint32_t load_counter_elapsed(uint32_t start, uint32_t end) { return end - start; }
void delay_ms(uint32_t ms) { (void)ms; }
void gpio_config_mask(uint32_t base, uint16_t mask, uint8_t cfg) { (void)base; (void)mask; (void)cfg; }
void battery_update(void) {}
void battery_update_charging_status(void) {}
void board_reboot(void) {}
uint32_t input_read_keys(void) { return 0; }
uint8_t battery_percent(void) { return 87; }
uint16_t battery_millivolts(void) { return 3950; }
uint16_t battery_reference_millivolts(void) { return 3930; }
uint8_t battery_is_charging(void) { return 1; }
void board_buzzer_set_volume(uint8_t percent) { (void)percent; }
void board_backlight_set_level(uint8_t percent) { (void)percent; }
void fw_update_status(fw_update_status_t *status) { memset(status, 0, sizeof(*status)); }
uint8_t arb_file_count(void) { return 0; }
const char *arb_file_name(uint8_t index) { (void)index; return ""; }
uint8_t arb_scan_files(void) { return 0; }
uint16_t arb_file_sample_count(uint8_t index) { (void)index; return 0; }
uint8_t arb_load_file(uint8_t index, uint8_t *out, uint16_t count) { (void)index; (void)out; (void)count; return 0; }
void siggen_set_arb_waveform(const uint8_t *samples, uint16_t count) { (void)samples; (void)count; }
void settings_note(const settings_state_t *settings) { (void)settings; }
void settings_flush(void) {}
void settings_factory_reset(void) {}

uint8_t settings_load(settings_state_t *s) {
    memset(s, 0, sizeof(*s));
    s->startup_screen = SETTINGS_START_SCOPE;
    s->scope_timebase = 12; // 500 us/div
    s->scope_active_ch = 1;
    s->scope_trigger_source = 1;
    s->scope_trigger_level = 160;
    s->siggen_freq_hz = 1000;
    s->siggen_amp_tenths_v = 20;
    s->siggen_duty_percent = 50;
    s->siggen_running = 1;
    for (unsigned ch = 0; ch < 2; ++ch) {
        s->scope_ch_enabled[ch] = 1;
        s->scope_vdiv[ch] = 5; // 1 V/div
        s->scope_coupling_dc[ch] = 1;
        s->scope_measure_mask[ch] = 1;
#if HW_TARGET_HW40
        // A factory gain a little off the nominal 5.2, as real units have.
        for (unsigned group = 0; group < 2; ++group) {
            union { float value; uint32_t bits; } gain = { .value = 5.0f + 0.1f * (float)(ch * 2u + group) };
            s->scope_gain_bits[ch][group] = gain.bits;
        }
#endif
    }
    s->scope_measure_visible = 1;
    return 1;
}

// --- Signals ---------------------------------------------------------------

static struct { uint8_t on, wave, duty, amp; uint32_t hz; } gen;

void siggen_configure(uint8_t enabled, uint8_t wave, uint32_t freq_hz, uint8_t duty_percent, uint8_t amplitude_tenths_v) {
    gen.on = enabled; gen.wave = wave; gen.hz = freq_hz; gen.duty = duty_percent; gen.amp = amplitude_tenths_v;
}
void siggen_shutdown(void) { gen.on = 0; }
void siggen_set_frequency(uint32_t hz) { gen.hz = hz; }

static double noise(void) { return (double)rand() / RAND_MAX - 0.5; }

static double generator_mv(double t) {
    if (!gen.on) return 0;
    double p = fmod(t * gen.hz, 1.0), duty = gen.duty / 100.0, v;
    switch (gen.wave) {
    case SIGGEN_WAVE_SQUARE: v = p < duty; break;
    case SIGGEN_WAVE_SAW: v = p; break;
    case SIGGEN_WAVE_TRIANGLE: v = p < 0.5 ? 2 * p : 2 - 2 * p; break;
    case SIGGEN_WAVE_HALF: v = p < 0.5 ? sin(2 * M_PI * p) : 0; break;
    case SIGGEN_WAVE_FULL: v = fabs(sin(M_PI * p)); break;
    case SIGGEN_WAVE_DC: v = 1; break;
    case SIGGEN_WAVE_NOISE: v = noise() + 0.5; break;
    default: v = 0.5 + 0.5 * sin(2 * M_PI * p); break;
    }
    return v * gen.amp * 100.0;
}

static struct { uint8_t range[2], dc[2]; double period, armed; uint8_t waiting; } hw;

static uint8_t adc(unsigned ch, double t) {
    double mv = ch ? generator_mv(t) : fmod(t * 1000.0, 1.0) < 0.5 ? 3300.0 : 0.0;
    if (!hw.dc[ch]) mv -= ch ? (gen.on ? gen.amp * 50.0 : 0.0) : 1650.0;
    double code = 128.0 + mv / scope_scale_mv((uint8_t)ch, hw.range[ch]) * (scope_probe_x10[ch] ? 10.0 : 1.0) +
                  noise() * 1.4;
    return code < 0 ? 0 : code > 255 ? 255 : (uint8_t)(code + 0.5);
}

uint8_t scope_hw_enabled(void) { return 1; }
uint8_t scope_hw_ready(void) { return 1; }
void scope_hw_set_offsets(uint16_t dac0, uint16_t dac1) { (void)dac0; (void)dac1; }
void scope_hw_configure_channels(scope_sampling_t plan, uint8_t range0, uint8_t range1, uint8_t dc0, uint8_t dc1,
                                 uint16_t dac0, uint16_t dac1, uint8_t timer_roll) {
    (void)dac0; (void)dac1;
    hw.range[0] = range0; hw.range[1] = range1;
    hw.dc[0] = dc0; hw.dc[1] = dc1;
    hw.period = scope_hw_sample_period_ns(plan) * 1e-9;
    if (!timer_roll) scope_hw_arm();
}
void scope_hw_arm(void) { hw.armed = now_s(); hw.waiting = 1; }
uint32_t scope_hw4_wait_ms(uint8_t ms) { return ms * 240000u; }
uint8_t scope_hw_capture_point(uint8_t sample[2], uint8_t timebase) { (void)sample; (void)timebase; return 0; }
uint8_t scope_hw_read_capture(uint8_t *dst, uint16_t len, uint8_t timebase) {
    (void)timebase;
    if (!hw.waiting || now_s() - hw.armed < hw.period * (len / 2u)) return 0;
    hw.waiting = 0;
    for (unsigned i = 0; i < len; ++i) dst[i] = adc(i & 1u, hw.armed + (i / 2u) * hw.period);
    return 1;
}

static struct { double next, step; uint8_t on; } slow;
void scope_hw_slow_start(uint8_t timebase) {
    slow.step = scope_roll_sample_ms(timebase) * 1e-3;
    slow.next = now_s() + slow.step;
    slow.on = 1;
}
void scope_hw_slow_stop(void) { slow.on = 0; }
uint8_t scope_hw_slow_take(scope_roll_point_t *point) {
    if (!slow.on || now_s() < slow.next) return 0;
    for (unsigned ch = 0; ch < 2; ++ch) point->raw[ch] = adc(ch, slow.next);
    point->ranges = (uint8_t)((hw.range[0] + 1u) | (hw.range[1] + 1u) << 4);
    slow.next += slow.step;
    return 1;
}

// --- The serial port -------------------------------------------------------

static const char *link_path;
static volatile sig_atomic_t stop;
static volatile sig_atomic_t shoot;
static void on_signal(int sig) {
    if (sig == SIGUSR1) shoot = 1;
    else stop = 1;
}

// SIGUSR1 leaves what the device's own screen shows in <link>.ppm.
static void save_screen(void) {
    char path[256];
    snprintf(path, sizeof(path), "%s.ppm", link_path ? link_path : "virtual-device");
    FILE *f = fopen(path, "wb");
    if (!f) return;
    fprintf(f, "P6\n%u %u\n255\n", LCD_WIDTH, LCD_HEIGHT);
    for (uint32_t i = 0; i < LCD_WIDTH * LCD_HEIGHT; ++i) {
        uint16_t c = frame_buffer[i];
        fputc((c >> 11) * 255 / 31, f);
        fputc((c >> 5 & 63) * 255 / 63, f);
        fputc((c & 31) * 255 / 31, f);
    }
    fclose(f);
}

int main(int argc, char **argv) {
    int port = posix_openpt(O_RDWR | O_NOCTTY | O_NONBLOCK);
    if (port < 0 || grantpt(port) || unlockpt(port)) { perror("pty"); return 1; }
    int keep = open(ptsname(port), O_RDWR | O_NOCTTY); // the port outlives its readers
    struct termios raw;
    tcgetattr(keep, &raw);
    cfmakeraw(&raw);
    tcsetattr(keep, TCSANOW, &raw);
    if (argc > 1) {
        link_path = argv[1];
        unlink(link_path);
        if (symlink(ptsname(port), link_path)) { perror(link_path); return 1; }
    }
    printf("%s\n", ptsname(port));
    fflush(stdout);
    signal(SIGINT, on_signal);
    signal(SIGTERM, on_signal);
    signal(SIGUSR1, on_signal);
    virtual_usb_init();
    ui_init();

    uint32_t last = board_millis();
    while (!stop) {
        uint32_t now = board_millis();
        ui_tick(now - last);
        last = now;
        if (shoot) save_screen();
        shoot = 0;
        do {
            uint8_t packet[64];
            struct pollfd wait = {.fd = port, .events = POLLIN};
            poll(&wait, 1, 1);
            // The port has no packets: a line is what one write() would send.
            for (unsigned n = 0; n < sizeof(packet) && read(port, packet + n, 1) == 1; ++n) {
                if (packet[n] != '\n') continue;
                virtual_usb_receive(packet, (uint16_t)(n + 1u));
                break;
            }
            virtual_usb_send(port);
        } while (board_millis() - last < 20u && !stop);
    }
    if (link_path) unlink(link_path);
    return 0;
}
