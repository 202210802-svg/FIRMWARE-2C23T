ENTRY(Reset_Handler)

MEMORY
{
  FLASH (rx)  : ORIGIN = 0x08008000, LENGTH = 224K
  RAM   (rwx) : ORIGIN = 0x20000000, LENGTH = 0x36078
}

SECTIONS
{
  .isr_vector ORIGIN(FLASH) :
  {
    KEEP(*(.isr_vector))
  } > FLASH

  .text :
  {
    *(.text.Reset_Handler)

    /* With 224 KiB of SRAM the AT32F403A reads only its first 128 KiB of flash
       without wait states; what lies beyond runs at 0.4 times the speed
       (Artery FAQ0069). So the code that runs for every picture, and the fonts
       it reads most, come first. */
    */display.o(.text*)
    */gfx.o(.text* .rodata*)
    */scope_plot.o(.text* .rodata*)
    */scope_strip.o(.text* .rodata*)
    */ui_skin.o(.text* .rodata*)
    */ui_text.o(.text* .rodata*)
    */ui_status.o(.text* .rodata*)
    */ui_fonts.o(.rodata.font_small* .rodata.font_medium* .rodata.font_stat* .rodata.font_huge*)
    */fft.o(.text* .rodata*)
    */scope.o(.text* .rodata*)
    */scope_timebase.o(.text* .rodata*)
    */fpga.o(.text*)
    */main.o(.text*)
    */ui.o(.text.ui_render* .text.ui_draw* .text.draw_* .text.softkeys_* .text.skin_*)
    */ui.o(.text.scope_plot* .text.scope_trace* .text.scope_sample* .text.scope_scaled*)
    */ui.o(.text.scope_yt* .text.scope_damage* .text.scope_include* .text.roll_*)
    */ui.o(.text.scope_strip* .text.scope_readout* .text.scope_refresh* .text.scope_format*)
    */ui.o(.text.scope_collect* .text.scope_compute* .text.scope_counts* .text.scope_edges*)
    */ui.o(.text.scope_measure* .text.scope_raw* .text.scope_channel* .text.scope_trigger*)
    */ui.o(.text.scope_prepare* .text.scope_publish* .text.scope_mv* .text.scope_vdiv*)
    */ui.o(.text.scope_pretty* .text.scope_large* .text.scope_gate* .text.scope_ring*)
    */ui.o(.text.compute_* .text.collect_* .text.format_* .text.ui_text*)
    __fast_end = .;

    /* What is left of the fast part goes to the main loop, the timers and the
       USB drive, in this order. */
    */ui.o(.text.ui_tick* .text.dmm_* .text.gen_wave_preview*)
    */board.o(.text*)
    */w25q.o(.text*)
    */usb_msc.o(.text*)
    *(.text*)
    *(.rodata*)
  } > FLASH

  /DISCARD/ :
  {
    *(.ARM.exidx*)
    *(.ARM.extab*)
  }

  .data :
  {
    __data_load = LOADADDR(.data);
    __data_start = .;
    *(.data*)
    __data_end = .;
  } > RAM AT > FLASH

  .bss (NOLOAD) :
  {
    __bss_start = .;
    *(.bss*)
    *(COMMON)
    __bss_end = .;
  } > RAM

  .noinit (NOLOAD) :
  {
    . = ALIGN(4);
    *(.noinit*)
    . = ALIGN(4);
  } > RAM

  . = ALIGN(8);
  __stack_top = ORIGIN(RAM) + LENGTH(RAM);
}

ASSERT(__fast_end <= 0x08020000, "drawing code reaches the slow part of the flash")
