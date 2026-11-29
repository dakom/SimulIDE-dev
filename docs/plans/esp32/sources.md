# Sources (first principles)

Build everything from the official documents below. Don't use upstream's deleted QEMU/ESP32
code (`12ec3d55`).

## Board hardware (Arduino Nano ESP32)

- **Arduino Nano ESP32 datasheet (ABX00083)**: power tree, regulator, pin functions, LEDs,
  absolute max ratings. Product page: docs.arduino.cc/hardware/nano-esp32
- **Arduino Nano ESP32 full pinout PDF and schematics**, from the same page. This is the
  authority for the header-to-GPIO table.

## Module (u-blox)

- **u-blox NORA-W10 series data sheet**: module pinout, which ESP32-S3 GPIOs are brought out.

## Chip (Espressif)

- **ESP32-S3 Series Datasheet**: DC characteristics (VIH/VIL/VOH/VOL, drive strength,
  pull-up/pull-down values), strapping pins, power-on timing. This is what phase 1 pin models need.
- **ESP32-S3 Technical Reference Manual (TRM)**: register-level descriptions of GPIO, IO MUX,
  GPIO matrix, UART, I2C, SPI, LEDC, timers, USB-Serial/JTAG. This is what phase 2 needs.
- **Xtensa LX7 ISA** (Cadence / Espressif docs): only if we write our own CPU core in phase 2.

All of these are at espressif.com/en/support/documents/technical-documents.

## Emulator (phase 2)

- **Espressif QEMU fork**: github.com/espressif/qemu (wiki/README: supported machines and peripherals,
  command-line options for flash/efuse/PSRAM, prebuilt releases).
- **ESP-IDF "QEMU Emulator" guide** (docs.espressif.com, ESP32-S3 target): how ESP-IDF runs firmware on it.
- **QEMU docs**: `docs/devel/` (memory API, QOM/qdev, timers), and `-icount` in the system emulation manual.
- **ESP-IDF Programming Guide** (docs.espressif.com, ESP32-S3 target): build system, `sdkconfig`, console options, partition tables.
