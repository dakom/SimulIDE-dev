# Phase 1: graphics and wiring, no emulation

**Done (2026-11-30), option B.** The chip is `Esp32S3` (`src/microsim/cores/esp32s3/esp32s3.cpp`,
`esp32pin.cpp`), registered under Micro → ESP32. The board is
`resources/data/components/ESP32/esp32/NanoESP32/NanoESP32.sim1`, generated with its image by
`tools/boards/draw_nano_esp32.py` and `make_nano_esp32.py`, and built into SimulIDE as a Qt
resource (`resources/data/components/components.qrc`, loaded from `:/components/<set>` by
`ComponentList::createList()`), so it needs no install step. Pins are named by GPIO number on
the chip and Dx/Ax on the board, as recommended below.

## Option A: pure data board (no C++)

Make a component pack like the Arduino one:

```
components/ESP32/esp32.xml        <itemset category="ESP32" type="Subcircuit" folder="esp32">
components/ESP32/esp32/NanoESP32/NanoESP32.sim1
components/ESP32/esp32/NanoESP32/NanoESP32.package
components/ESP32/esp32/NanoESP32/NanoESP32_icon.png
```

Inside the `.sim1`: `Package` with our own board image, a 3.3 V `Rail` feeding `3V3`,
`Ground`, power LED, a user LED on D13 (GPIO48), RGB LED, and the header pins as `Connector`s.

- Pro: zero code. Can be done by hand in the SimulIDE editor and ships like any other pack.
- Con: there's no "chip" inside, so D0..A7 are just floating pins. It can't become an emulated
  MCU later without rewiring everything to a real chip component. It also lives outside the
  repo (user data dir), unless we add an in-repo `data/` folder and load it.

## Option B (recommended): small C++ placeholder chip plus data board

1. **C++ `Esp32S3` component** (new `src/microsim/cores/esp32/` or `src/components/micro/`):
   a `Chip` subclass with a package file and 3.3 V `IoPin`s (all high-Z inputs for now,
   `outHighV=3.3`). Pin electrical values (VIH/VIL, VOH/VOL, drive strength, pull-up and
   pull-down resistance) come from the ESP32-S3 datasheet's DC characteristics table.
   Written fresh on top of the existing `Chip`/`IoPin` classes.
   Register it in `ItemLibrary::loadItems()` under a new `ESP32` folder item next to
   "Arduino"/"AVR"/"PIC":
   ```cpp
   addItem( new LibraryItem("ESP32", "Micro", "ic2.png", "ESP32", nullptr) );
   ```
2. **Board subcircuit** `NanoESP32.sim1` (category `ESP32`) that contains that chip and wires the
   Dx/Ax headers to the right GPIOs (table in [nano-esp32-hardware.md](nano-esp32-hardware.md)),
   plus the rails and LEDs as in option A.

- Pro: phase 2 then only changes the chip class (hook it to QEMU). The board and user
  circuits stay valid. Voltage levels are correct from day one.
- Con: a little C++, and we need somewhere to ship the board data (see below).

## Shipping the data

The Arduino/AVR packs come from simulide.com's installer, not this repo. For our own board we
can either:

- add a `resources/data/components/ESP32/...` folder to the repo and have the build copy it next
  to the binary, then load it in `createList()` (there's a commented-out `"./data"` loader
  at `componentlist.cpp:88` that shows where), or
- drop it into the user's components dir by hand for now.

## Assets

- Don't reuse Arduino's official board photo. Draw a simple board image (PNG, like
  `nano_board.png`) at the same scale as the Nano: 8 x 19 grid cells.
- An icon PNG for the component list.

## Rough size

- Option A: a few hours, mostly drawing and wiring in the editor.
- Option B: about a day. Roughly 200 to 300 lines of C++ (chip, pin, registration), plus the
  option A data work.

## Keep phase 2 in mind

Phase 2 ([phase2-qemu-integration.md](phase2-qemu-integration.md)) attaches a QEMU backend and
register-block modules to this chip class. To make that a pure addition:
- name the chip's pins by **GPIO number** (GPIO0..GPIO48); the board maps Dx/Ax to them;
- keep per-pin electrical setup (pulls, drive, input enable) in one place that IO_MUX can call later;
- give the chip an (empty for now) "Firmware" property and a "QEMU path" property placeholder.
