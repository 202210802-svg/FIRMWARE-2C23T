# DOOM for the FNIRSI 2C23T (HW4.0)

A port of [DMC100-Doom](https://github.com/ArturBieniek4/DMC100-Doom) by Artur Bieniek
(GPL-2.0-or-later) to the AT32F403A of the 2C23T, made in December 2026. The game is a program,
`DOOM.APP`, that OpenScope-2C23T r9 loads from the USB drive into SRAM (Menu, SAVE). It writes
nothing but its own `SAVE.DAT`, never the internal flash.

    make app IWAD=/path/doom1.wad BUILD=build/sw      # clang and lld 20

makes `DOOM.APP`, `DOOM.DAT` and `SAVE.DAT` in `build/sw/2c23t/`. The git history or
the original repository show what changed. The benchmark, the USB drive and the RC-N1 game pad of the
DMC-100 are not linked. The WAD is not part of this source.
