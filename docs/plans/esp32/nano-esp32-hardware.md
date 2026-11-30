# Arduino Nano ESP32 hardware (what the board models)

Checked on 2026-11-30 against Arduino's ABX00083 datasheet, the full pinout PDF, the Nano ESP32
cheat sheet, `pins_arduino.h` for `arduino_nano_nora`, and the ESP32-S3 Series Datasheet v2.2
(see [sources.md](sources.md)). Corrections from the first draft are marked **(corrected)**.

- Module: u-blox NORA-W106-10B, ESP32-S3 (dual Xtensa LX7, 240 MHz), 8 MB PSRAM, 16 MB flash.
- Size: 18 x 45 mm, the classic Nano form factor: 2 x 15 pins. USB-C at the pin 1 end.
- **Logic level: 3.3 V. Pins are not 5 V tolerant.** Board GPIO limits: 40 mA source, 28 mA sink.
- Power:
  - USB-C 4.8 to 5.5 V, or `VIN` 6 to 21 V (typ. 7 V), both into an MP2322GQH step-down
    converter that makes 3.3 V.
  - `3V3` is the converter's 3.3 V output. Its maximum current isn't stated in Arduino's documents.
  - `VBUS` is USB's 5 V, present only when powered from USB (not from VIN). There is no 5 V pin.
  - **(corrected)** The solder jumper SJ1 ("3.3V", underside) disconnects the converter when
    cut; the board then needs exactly 3.3 V on `3V3`. It is not a VBUS jumper.
- LEDs: power (green, hardwired), `L` on D13 = GPIO48 (active high), RGB LED, common anode,
  active low: R = GPIO46, G = GPIO0, B = GPIO45. (Some early boards have G and B swapped.)
- **(corrected)** `B0` = GPIO46 and `B1` = GPIO0 (shared with the red and green LEDs). They are
  the boot pins. `RST` goes to the reset button and the chip's CHIP_PU (EN).
- `D1/TX` has a 499 ohm series resistor.

## Header pins

Pin 1 is at the USB-C end.

| JP1 | GPIO | | JP2 | GPIO |
|---|---|---|---|---|
| D13 (SCK, LED) | 48 | | D12 (CIPO/MISO) | 47 |
| 3V3 | - | | D11 (COPI/MOSI) | 38 |
| B0 | 46 | | D10 (CS) | 21 |
| A0 | 1 (ADC1_CH0) | | D9 | 18 |
| A1 | 2 (ADC1_CH1) | | D8 | 17 |
| A2 | 3 (ADC1_CH2) | | D7 | 10 |
| A3 | 4 (ADC1_CH3) | | D6 | 9 |
| A4 (SDA) | 11 (ADC2_CH0) | | D5 | 8 |
| A5 (SCL) | 12 (ADC2_CH1) | | D4 | 7 |
| A6 | 13 (ADC2_CH2) | | D3 | 6 |
| A7 | 14 (ADC2_CH3) | | D2 | 5 |
| VBUS | - | | GND | - |
| B1 | 0 | | RST | EN |
| GND | - | | D0 / RX0 | 44 (U0RXD) |
| VIN | - | | D1 / TX1 | 43 (U0TXD) |

Default buses (`pins_arduino.h`): SPI SS/MOSI/MISO/SCK = D10/D11/D12/D13, I2C SDA/SCL = A4/A5,
Serial0 RX/TX = D0/D1.

## ESP32-S3 pad electrical values (Datasheet Table 5-4, VDD = 3.3 V)

| | Value | Used by |
|---|---|---|
| VIH min / VIL max | 0.75 VDD / 0.25 VDD | `Esp32Pin` input thresholds |
| VOH min / VOL max | 0.8 VDD / 0.1 VDD | output resistance |
| IOH / IOL at drive 3 | 40 mA / 28 mA | |
| Drive (FUN_DRV) 0..3 | ~5 / 10 / 20 / 40 mA (GPIO17/18: 5 / 20 / 10 / 40), reset 2 | `Esp32Pin::setDrive` |
| Weak pull-up / pull-down | 45 kOhm | |
| Input leakage | 50 nA max | input impedance 66 MOhm |

Strapping pins (Datasheet Tables 3-1..3-5): GPIO0 weak pull-up (1 = SPI boot), GPIO3 floating,
GPIO45 and GPIO46 weak pull-down. GPIO_STRAPPING (TRM 6.15): bit2 GPIO46, bit3 GPIO0,
bit4 GPIO45, bit5 GPIO3. With nothing attached the chip reads 0x08, "SPI_FAST_FLASH_BOOT".
