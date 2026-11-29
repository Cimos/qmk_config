# qmk_config

QMK keyboard definitions for the MadMan boards.

| Board | Folder |
|---|---|
| Corne (RP2040, OLED, per-key RGB) | `madman/corne` |
| Mad_RP2040 test boards | `madman/mad_rp2040/{two_key,anything,anything_split}` |

## Build

GitHub Actions builds every board on each push. The UF2 files are in the run's artifacts.
QMK is pinned in `.github/workflows/build.yml` (`QMK_REF`); bump it after reading the QMK changelog.

To build locally, copy `madman/` into `qmk_firmware/keyboards/` and run:

```
qmk compile -e SKIP_VERSION=yes -kb madman/corne -km via
```

`SKIP_VERSION=yes` matters: VIA wipes the stored keymap whenever the firmware build date
changes. Pinning it keeps your keymap across updates.

## Update the Corne

Each half is flashed through its own USB port. On the half plugged into the PC:

- From Windows: `tools/update.ps1 -Uf2 <file.uf2> -Both`. For each half it backs up the
  VIA keymap, macros and RGB, reboots into the bootloader, copies the UF2, then restores and
  checks everything. With `-Both` it then waits for you to move the cable and does the other
  half. A half already in boot mode is flashed and restored from the latest backup.
  Needs Python with `hidapi` in `tools/venv`.
- By hand: hold the top-outer key (Tab on the left, Backspace on the right) while plugging in,
  or press the BOOT button, then copy the UF2 onto the `RPI-RP2` drive.

Holding the top-outer key while plugging in also clears the stored settings, so restore from
a backup afterwards (`tools/via.py restore <backup.json>`).

## Screens

The two screens show one 256x32 picture, left screen x 0-127, right x 128-255. The USB half
runs it and sends the other half a sync message every frame (design, seed, tick, and for the
scope the other screen's trace). Three designs, cycled with ADJUST + top-left key (`QK_KB_0`)
and remembered across power cycles:

- **PCB** (`lib/pcbroute.c`): nets route themselves between pads and vias with 45-degree
  corners, slowly on their own and faster while you type. When the board is full it wipes,
  then DRONE (left) and DADDY (right) flash four times with every key LED flashing white.
- **Etch** (`lib/etch.c`): a routed board starts as solid copper and etches away, copper
  furthest from the traces first, fizzing at the edge, leaving the traces and pads.
- **Scope** (`lib/scope.c`): a logic-analyser trace scrolls right to left across both
  screens. Each key press is sent as a UART frame of its key code (start bit, 8 data bits
  LSB first, stop bit); the line sits high when idle.

Changing layer or Caps Lock shows a one-second label rotated +90 in an inverted strip at the
physical bottom of each screen (BASE, LOWER, RAISE, ADJ, CAP+, CAP-). The `lib/` animation files have no QMK
dependencies, so they can be built and previewed on a PC.

## Layer colours

On any layer above BASE the keys light in the layer's colour (LOWR blue, RAIS green,
ADJ red) and keys with nothing on that layer go dark.

## RGB effect

`rgb_matrix_kb.inc` adds PCB_TRACE (mode 44 in this build): a signal pulse with a white head
and a fading tail snakes through the key rows across both halves, in the current colour.
Set it with `tools/via.py effect 44`, or pick another effect in VIA.
