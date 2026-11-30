# ESP32-S3 tests

Each test is a circuit (`<name>.sim1`) running ESP-IDF firmware (`firmware/main/test_<name>.c`)
headless in SimulIDE. The firmware prints `TEST <id> PASS|FAIL <why>` on its console; some tests
also check pin timing from SimulIDE's trace.

```sh
tests/esp32/build_firmware.sh gpio      # one firmware (needs ESP-IDF, IDF_PATH or ~/esp/esp-idf)
tests/esp32/run_tests.py                # every test (builds missing firmware)
tests/esp32/run_tests.py i2c spi        # some
```

| Test | Milestone | Checks |
|---|---|---|
| gpio | M3, M4 | GPIO48 output; polling a 10 Hz input; 1 kHz falling-edge interrupts and their latency |
| uart | M5 | console on UART0 and USB-Serial/JTAG; UART1 driver loopback through the GPIO matrix |
| ledc | M6 | 1 kHz 25 % PWM, exact to the picosecond; hardware fade |
| i2c | M7 | PCF8574: probe, NACK, write, read back, repeated start |
| spi | M8 | full-duplex loopback; a shift register's outputs read back |
| adc | M9 | ADC1 on a divider, ADC2 on a fixed voltage, within the datasheet's error |
| nano_gpio | board | the gpio test through the Arduino Nano ESP32's header pins |

Environment: `SIMULIDE` (default: the build_XX binary), `SIMULIDE_QEMU` (default: the QEMU inside
SimulIDE). SimulIDE's own options used here: `-nogui -run <ms> [-image file.png] circuit.sim1`
and `SIMULIDE_ESP32_TRACE=1` (pads and console) or `=2` (also every bridged register access).
| nano_reset | board | RST held low keeps the chip in reset; it boots on each release |
| stubs | - | firmware using the RMT (not simulated): SimulIDE says so |
| wifi | - | firmware starting Wi-Fi (not simulated): one warning, the simulation carries on |

Every test also fails if the boot logs `o_code calibration fail` or, outside `wifi`, a radio warning.
