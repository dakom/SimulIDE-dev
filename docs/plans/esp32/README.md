# ESP32 section + Arduino Nano ESP32 (S3)

Status: **implemented** (2026-11-30). Plan written 2026-11-29; both phases are built.

## What there is

- **Micro → ESP32** in the component list, with two parts:
  - **ESP32-S3**: the chip (`src/microsim/cores/esp32s3/`): GPIO0..48, EN, 3V3, GND, with the
    datasheet's 3.3 V pad electrical values.
  - **Arduino Nano ESP32** (`NanoESP32`): a board around that chip, with the real header
    pinout, power LED, L LED on D13, RGB LED, 499 ohm on TX, 10k pull-up on RST, 3V3 and VBUS.
    Built into SimulIDE (`resources/data/components/`, made by `tools/boards/`).
- **Real firmware**: ESP-IDF firmware runs in Espressif's QEMU, started and stopped by SimulIDE
  in the background, in lockstep with the circuit. GPIO (with interrupts), UART0/1/2,
  USB-Serial/JTAG console, LEDC PWM, I2C master, SPI master and the ADC are modelled at register
  level and drive the circuit. Details and limits: [phase2-qemu-integration.md](phase2-qemu-integration.md)
  ("As built").

## Using it

1. Build the firmware with ESP-IDF for `esp32s3` (16 MB flash for the Nano ESP32).
2. Right-click the board → **Esp32S3-1** → **Load firmware** (on a bare chip: right-click →
   **Load firmware**), and pick either the ESP-IDF build
   folder's `flash_args` (SimulIDE merges the images itself) or a merged 2/4/8/16 MB `flash.bin`.
   The **Firmware** property holds the path, relative to the circuit file.
3. Run the circuit. The ROM reads the boot-mode strapping pins (GPIO0 = B1, GPIO46 = B0, ...)
   from the circuit, like the real chip. **Open Serial Monitor** (same menu) → UART0 or
   USB Serial/JTAG shows the console. If QEMU fails, SimulIDE stops and shows why.
4. Properties: **Sync quantum** (default 100 µs; smaller = lower interrupt latency, slower),
   **8 MB octal PSRAM**, and, under Advanced, **QEMU executable** (empty: the one inside SimulIDE).

The QEMU binary ships inside SimulIDE (`data/qemu/`, or `Contents/Resources/qemu` on macOS):
build it with `tools/qemu/build-qemu.sh` (see [tools/qemu/README.md](../../../tools/qemu/README.md)),
then rebuild SimulIDE, which copies it in. `SIMULIDE_QEMU=<path>` overrides it for development.
CI builds it for every platform; putting those builds into SimulIDE release packages is not
wired up yet (see "Before a binary release" in tools/qemu/README.md).

Limits (no Wi-Fi/BT, no SPI DMA, ...) and how this differs from a real board:
[phase2-qemu-integration.md](phase2-qemu-integration.md), "As built".

## Tests

`tests/esp32/run_tests.py` runs every milestone circuit headless and checks the results
(`SIMULIDE_ESP32_TRACE=1` logs pad changes and console lines; `=2` also every bridged register
access). Firmware: `tests/esp32/build_firmware.sh <test>`. See [tests/esp32/README.md](../../../tests/esp32/README.md).

## Files

- [sources.md](sources.md): the official documents everything is checked against.
- [how-boards-work.md](how-boards-work.md): how existing MCUs and Arduino boards are defined and loaded.
- [nano-esp32-hardware.md](nano-esp32-hardware.md): the board's pins, voltages and GPIO mapping (verified).
- [phase1-plan.md](phase1-plan.md): phase 1 (graphics and wiring); option B was built.
- [phase2-qemu-integration.md](phase2-qemu-integration.md): phase 2 design, what changed while building it, milestone results.
