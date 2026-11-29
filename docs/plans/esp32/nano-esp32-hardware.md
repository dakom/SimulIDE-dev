# Arduino Nano ESP32 hardware (what phase 1 must model)

> Everything here is a first draft from memory. **Before building, check every row against the
> official Arduino ABX00083 datasheet and pinout, and the Espressif ESP32-S3 datasheet**
> (see [sources.md](sources.md)).

- Module: u-blox NORA-W106-10B, ESP32-S3 (dual Xtensa LX7, 240 MHz), 8 MB PSRAM, 16 MB flash.
- **Logic level: 3.3 V. Pins are not 5 V tolerant.**
- Form factor: classic Nano (2 x 15 pins), USB-C.
- Power:
  - USB-C 5 V.
  - `VIN` 6 to 21 V into an on-board buck regulator (MP2322) that makes 3.3 V.
  - `3V3` pin is a 3.3 V output.
  - `VBUS` is USB 5 V, only connected when the solder jumper is bridged. There is no regulated
    5 V output in general, unlike the classic Nano.
- On-board LEDs: power LED, a user LED on D13 (GPIO48), and an RGB LED (active low).
- Buttons: reset, plus `B0` (GPIO0 / boot) and `B1` pads.

## Header to GPIO mapping

| Nano pin | ESP32-S3 GPIO | Notes |
|---|---|---|
| D0 / RX | 44 | UART0 RX |
| D1 / TX | 43 | UART0 TX |
| D2 | 5 | |
| D3 | 6 | |
| D4 | 7 | |
| D5 | 8 | |
| D6 | 9 | |
| D7 | 10 | |
| D8 | 17 | |
| D9 | 18 | |
| D10 | 21 | SPI CS |
| D11 | 38 | SPI MOSI |
| D12 | 47 | SPI MISO |
| D13 | 48 | SPI SCK, user LED |
| A0 | 1 | ADC1 |
| A1 | 2 | ADC1 |
| A2 | 3 | ADC1 |
| A3 | 4 | ADC1 |
| A4 | 11 | I2C SDA |
| A5 | 12 | I2C SCL |
| A6 | 13 | ADC2 |
| A7 | 14 | ADC2 |
| RGB R / G / B | 46 / 0 / 45 | active low |
| B0 | 0 | boot strap |

Other header pins: `VIN`, `VBUS`, `3V3`, `GND` x2, `RST`, `B1`, `AREF` (NC or check docs).

Note that the GPIO numbers matter only for phase 2. In phase 1 the board exposes Dx/Ax names.
