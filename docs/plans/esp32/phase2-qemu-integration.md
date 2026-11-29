# Phase 2: running real firmware with QEMU

Status: design only. Written 2026-11-29. Built from first principles: QEMU's documented
device/timing model, the ESP32-S3 TRM, and SimulIDE's own simulator loop. Upstream's deleted
QEMU code (`12ec3d55`) is deliberately not used.

> **Verify** marks a fact recalled from memory that must be checked against the source
> (Espressif QEMU repo/docs, ESP32-S3 TRM, Arduino board docs) before relying on it.

## User experience (non-negotiable)

The user installs and runs **only SimulIDE**. QEMU is an internal helper, like a compiler
backend:
- The QEMU binary ships **inside the SimulIDE download** (`<app>/data/qemu/`, or inside the
  `.app` bundle on macOS). No separate install, no PATH setup, no ESP-IDF.
- SimulIDE **starts it automatically** in the background when a simulation containing an ESP32
  starts, and **stops it automatically** when the simulation stops. No console window opens
  (on Windows, `CREATE_NO_WINDOW`).
- The user never sees a second application, window, dock icon or taskbar entry. If QEMU
  fails, the error appears in SimulIDE's own message box.
- The "QEMU path" property exists only as an advanced override, for developers.

---

## Go/no-go check (done 2026-11-29): GO

Sources: `espressif/esp-toolchain-docs` `qemu/README.md` (the feature table) and
`qemu/esp32s3/README.md`, and the ESP-IDF "QEMU Emulator" guide for ESP32-S3.

**Confirmed:**
- The machine `-machine esp32s3` exists in Espressif's fork (`github.com/espressif/qemu`,
  branch `esp-develop`, which is often rebased). It builds with `--target-list=xtensa-softmmu`
  into `qemu-system-xtensa`.
- QEMU emulates these natively for the S3: dual-core CPU, UART, interrupt matrix, GPIO
  *strap*, NOR flash (SPI, MMU, encryption), PSRAM (QPI/OPI/MMU), eFuse, RNG, GDMA,
  AES/SHA/RSA/HMAC/DS, SysTimer, Timer Groups, TWAI, OpenCores Ethernet, and an RGB framebuffer.
- QEMU does **not** emulate these for the S3: **GPIO matrix / IO_MUX, I2C, GP SPI, LEDC, RMT,
  I2S, USB (all of it), SD/MMC, Wi-Fi, Bluetooth, ULP**. ADC isn't listed at all.
  This is good news for the design. Every pin-facing block we planned to model in SimulIDE is
  missing from QEMU anyway, so the bridge windows shadow nothing important (§10 item 6 is
  mostly resolved).
- Flash: `-drive file=flash.bin,if=mtd,format=raw`. Allowed sizes are 2, 4, 8 and **16 MB**.
  The image size must match the firmware's configured flash size. The Nano ESP32 is
  `build.flash_size=16MB`.
- eFuse: `-drive file=qemu_efuse.bin,if=none,format=raw,id=efuse -global driver=nvram.esp32s3.efuse,property=drive,value=efuse`
  (a 1 KiB zero file is fine).
- PSRAM: `-m 8M -global driver=ssi_psram,property=is_octal,value=true`. The Nano ESP32's
  NORA-W106 has 8 MB octal PSRAM.
- Strap mode: `-global driver=esp32s3.gpio,property=strap_mode,value=0x04` boots from SPI flash.
  QEMU fixes the strap mode at start-up, so SimulIDE reads GPIO0 from the circuit and passes the
  value here when launching. That replaces the "`GPIO_STRAP` through the bridge" idea in §6.
- The ROM is built into the fork ("ROM code binary is included in the repository") and loaded
  automatically. Nothing extra to ship or license-check beyond QEMU itself.
- Espressif ships prebuilt binaries for Linux and macOS (x86_64 and arm64) and Windows x86_64.
  We still build our patched fork ourselves, but this shows it builds on every platform we need.
- Flash layout: ESP-IDF's standard S3 layout (bootloader `0x0`, partition table `0x8000`,
  app `0x10000` by default), as listed in `build/flash_args`. Merge it with
  `esptool.py --chip esp32s3 merge_bin --fill-flash-size 16MB` (the Nano ESP32 has 16 MB flash).

**Changes to the plan:**
- **Serial monitor:** QEMU emulates no USB at all. Plan:
  1. UART0 is native in QEMU and is ESP-IDF's default console, so it works out of the box.
     Route it with `-chardev` to SimulIDE's serial monitor, and bridge UART0 instead whenever
     D0/D1 are wired to circuit parts.
  2. Implement the **USB-Serial/JTAG** peripheral in SimulIDE. It's a simple FIFO register
     block (TRM chapter "USB Serial/JTAG Controller"). The real Nano ESP32 has no USB-to-UART
     chip, so on hardware the console is `CONFIG_ESP_CONSOLE_USB_SERIAL_JTAG`. Modeling it lets
     one `sdkconfig` run on both the board and the simulator. Cheap, and recommended.
  3. USB-OTG (TinyUSB, a DWC2 controller model) is out of scope.
- **`-icount`: tested 2026-11-29, works.** See "icount test results" below.
- **ADC** isn't in the feature table. Assume we model it (it was already on our list).

### icount test results (2026-11-29)

Setup: ESP-IDF v6.1.1, `xtensa-esp32s3-elf-gcc` 15.2.0, Espressif QEMU
`esp_develop_9.2.2_20260417` (prebuilt, macOS arm64), on Apple silicon. Test app: 240 MHz,
16 MB flash. It runs a 10M-iteration busy loop, 200,000 reads of `GPIO_IN_REG`, a task pinned to
each core printing every `vTaskDelay(1000 ms)`, and an `esp_rom_delay_us(10000)`. QEMU options:
`-icount shift=2,align=off,sleep=off`.

| Question | Result |
|---|---|
| Boots under icount? | **Yes.** ROM, 2nd-stage bootloader, app, both cores. |
| Both cores run? | **Yes.** Core 0 and core 1 tasks both print. |
| Time consistent? | **Yes.** Each 1000 ms delay is exactly 1,000,000 µs of `esp_timer` on both cores. The busy loop takes 320 ms virtual, close to what the real chip would take at 240 MHz (about 8 instructions per iteration). |
| Repeatable? | **Yes.** Two runs produce byte-identical output, timestamps included. Without icount, timing follows the host: the 1000 ms delays measure 996,660–1,003,221 µs, and the busy loop takes 23 ms instead of 320. |
| Speed, compute | 10M iterations (0.32 s virtual) take 0.027 s wall: **about 12× faster than real time**. |
| Speed, idle | 5 virtual seconds of `vTaskDelay` take about 0.03 s wall. Idle is nearly free. |
| Speed, register access | 200,000 `GPIO_IN` reads take 0.034 s wall: **about 0.17 µs per MMIO access inside QEMU**. So the bridge's socket round trip (5–30 µs) will dominate, as §4 assumed. |
| Speed, boot | **3.5–5.5 s wall, once per simulation start**, against 0.2 s without icount. The time goes on the ROM and bootloader reading flash through the SPI flash controller; register accesses in general are fast (row above). `CONFIG_BOOTLOADER_SKIP_VALIDATE_ALWAYS=y` cuts about 1.8 s. It grows with app size. |
| CPU cycle counter | **QEMU's CCOUNT runs at 40 MHz, not the CPU clock** (with or without icount). `esp_rom_delay_us(10000)` took 60,000 µs. `vTaskDelay` and `esp_timer` are unaffected. |

Consequences for the plan:
- icount stays the time base (§4). No fallback is needed.
- **Add to the QEMU fork (§3):** clock CCOUNT at the configured CPU frequency (240 MHz), so
  cycle-counted busy waits (`esp_rom_delay_us`, bit-banged protocols) have the right length.
  A small patch to the esp32s3 machine's Xtensa CPU clock setting; find the exact spot in
  `hw/xtensa/esp32s3.c`.
- **Boot time:** SimulIDE shows a "booting…" state for the first few seconds. Investigating the
  slow flash path under icount (the flash model, or its cache/MMU emulation) is an optional
  optimization, not a blocker.
- The test app and runner are throwaway. The reusable version is `task qemu` in the
  `SIMPLE-BLINK-ESP32` project, which runs firmware with the same options.

---

## 1. Decisions

| Question | Decision | Why |
|---|---|---|
| CPU emulation | **Espressif's QEMU fork** (`github.com/espressif/qemu`), machine `esp32s3` (verify name) | Writing a dual-core Xtensa LX7 core is out of scope. Espressif maintains ROM boot, flash, PSRAM, eFuse, the interrupt matrix, and timers. |
| In-process or separate | **Separate process**, talking over IPC | QEMU is GPLv2 and SimulIDE is GPLv3, so linking them is a license problem and running separately avoids it. A QEMU crash or hang can't take SimulIDE down: we time out and stop the sim with an error. Also no QEMU build system inside SimulIDE's qmake. |
| Who models the pin-facing peripherals | **SimulIDE**, at register level, from the TRM | Lets us reuse SimulIDE's pin-level UART/I2C/SPI engines (`src/microsim/modules/{usart,twi,spi}`), which already drive `IoPin`s with circuit timing. The QEMU patch stays small, generic, and easy to rebase. |
| Who models everything else | **QEMU (native)** | CPU, ROM, caches/MMU, SPI flash, PSRAM, eFuse, interrupt matrix, systimer, timer groups, RTC core, crypto. |
| How QEMU hands those registers to us | One generic **`simulide-bridge`** device in our QEMU fork: MMIO windows that forward accesses to SimulIDE, plus IRQ lines | It's the only QEMU-side code we own. It knows nothing about the ESP32. Windows and IRQs come from command-line properties. |
| Time | **QEMU `-icount`** (virtual time = instruction count), with **SimulIDE as time master** | Deterministic and reproducible. Every register access carries an exact timestamp. |
| Transport | **v1: framed binary messages over a local socket.** v2 (only if needed): shared-memory ring buffers | Sockets are cross-platform, easy to debug, and easy to time out on. Shared memory is an optimization, not a requirement. |

Rejected:
- **QEMU TCG plugins.** They can observe memory accesses but can't serve MMIO reads, so they
  can't implement a device.
- **qtest.** It replaces CPU execution, so it isn't usable for running firmware.
- **Xilinx "remote-port" (QEMU and SystemC co-simulation).** Good prior art for this design, but
  it lives in Xilinx's QEMU fork, not Espressif's. Porting it is more work than a small
  bridge of our own.
- **Using QEMU's own GPIO/I2C/LEDC models and only exporting pin levels.** It would need a
  pin-level patch for every peripheral inside QEMU, and those patches are ESP32-specific and hard
  to rebase.

---

## 2. Architecture

```
┌──────────────────────────── SimulIDE ────────────────────────────┐
│  Circuit (wires, LEDs, I2C devices, ...)                          │
│        ▲ IoPins (3.3 V)                                           │
│  Esp32S3 chip component  (phase 1 class, now gets a backend)      │
│   ├─ Esp32S3Bus: address decode → register-block modules          │
│   │    GPIO · IO_MUX · GPIO matrix · LEDC · I2C0/1 · SPI2/3 ·     │
│   │    UART0/1/2 · SAR ADC · RTC_IO (pads)                        │
│   └─ QemuLink: QProcess + socket + protocol + time sync           │
└──────────────────────────────┬───────────────────────────────────┘
                               │ local socket (framed messages)
┌──────────────────────────────┴──── qemu-system-xtensa ───────────┐
│  -machine esp32s3 -icount shift=2,align=off,sleep=off             │
│  CPU ×2 · ROM · flash · PSRAM · eFuse · INTMTX · SYSTIMER · TIMG   │
│  simulide-bridge device:                                          │
│    MMIO windows (priority overlap over native models) → socket    │
│    IRQ outputs → interrupt-matrix peripheral sources              │
│    sync timer on QEMU_CLOCK_VIRTUAL (quantum)                     │
└───────────────────────────────────────────────────────────────────┘
```

---

## 3. The QEMU side: our fork

- The fork is `dakom/qemu`, branch `simulide/esp-develop`, rebased onto Espressif's
  `esp-develop`. **Verify** the current branch and tag names.
- New file `hw/misc/simulide_bridge.c` (about 500–800 lines of C):
  - `SysBusDevice` with properties:
    - `chardev`: the socket.
    - `windows`: a list of `base:size` pairs.
    - `irqs`: the number of IRQ outputs.
    - `quantum-ns`: the sync quantum.
  - For each window, a `MemoryRegion` whose `read` and `write` callbacks send messages. Reads
    block the vCPU until SimulIDE answers.
  - Each window is mapped with `memory_region_add_subregion_overlap(..., priority=10)`, so it
    sits on top of Espressif's native model for the same range. No upstream model needs
    removing, which keeps the diff small.
  - IRQ outputs come from `qdev_init_gpio_out`, connected to the ESP32-S3 interrupt-matrix
    *peripheral source* inputs (GPIO, LEDC, I2C0, ...; source numbers from the TRM interrupt
    chapter).
  - A periodic `QEMUTimer` on `QEMU_CLOCK_VIRTUAL` every `quantum-ns`. It sends `AT(t)` and
    blocks until SimulIDE grants more time.
- A small patch in the `esp32s3` machine init creates the bridge when it's given
  `-device simulide-bridge,...` (or a machine property) and wires its IRQs. This is the only
  ESP32-specific QEMU code.
- **Build:** `./configure --target-list=xtensa-softmmu`, with graphics, audio, USB host, and so on
  disabled to keep the binary small. CI (GitHub Actions) builds macOS arm64 and x86_64, Linux
  x86_64, and Windows x86_64 (MSYS2).
- **GPLv2:** we ship the binary next to SimulIDE (`<app>/data/qemu/`) together with a link to
  the fork's source.
- **ROM image:** Espressif's QEMU needs the ESP32-S3 boot ROM binary, which ships in their QEMU
  releases. **Verify** its file name and redistribution terms.

---

## 4. Time synchronization (the core of the design)

### Clocks

- SimulIDE: `Simulator::circTime()` in **picoseconds**. Elements schedule work with
  `Simulator::addEvent(ps, eElement*)`. `runCircuit()` runs on a worker thread
  (`QtConcurrent::run`) in slices of `psPerFrame`, and `psPerSec` controls speed.
- QEMU: with `-icount shift=2`, one instruction = 2² ns = 4 ns, which is about 250 MHz. That's
  close to the S3's 240 MHz. `align=off,sleep=off` means QEMU runs as fast as it's allowed,
  and an idle CPU (`waiti`) jumps straight to the next timer.
- The two map 1:1: `qemu_ns * 1000 = simulide_ps`, with the same t=0 at reset.

### Rule: SimulIDE is master. QEMU runs ahead at most one quantum.

`QemuLink` is an `eElement`. Its `runEvent()` loop:

```
runEvent():                       // SimulIDE is now at time T
  if pending message M due now:   // a READ, WRITE or AT whose time == T
     apply M                      //   WRITE → module register write (may drive pins)
                                  //   READ  → reply READ_RESP(module register read)
                                  //   AT    → reply RUN_UNTIL(T + quantum) and send queued IRQs
  M = blocking receive (with timeout → error and stop sim)
  addEventAt(M.time, this)        // M.time >= T, guaranteed (QEMU is never behind)
```

So **every QEMU message becomes a SimulIDE event at its exact timestamp**. The circuit is
always advanced to time t before a register read at time t is answered, and a register write
at time t changes pins at time t. QEMU sits blocked on each read, so it never gets further
ahead than the read.

### What's exact and what isn't

- **Exact:** all firmware-initiated accesses: GPIO writes, `gpio_get_level` (a `GPIO_IN` read),
  polled peripheral status, and anything else that goes through a register.
- **Delayed by up to one quantum:** async events from the circuit into the CPU (pin-change
  interrupts, I2C/UART/SPI completion interrupts). SimulIDE raises the IRQ at time s, and QEMU
  sees it at its next sync point (the next read, or the quantum end), which is ≥ s.
- **Quantum:** a property on the chip, defaulting to 10 µs, adjustable from 1 µs to 1 ms. Smaller
  means more accurate interrupt latency and a slower simulation.

### Performance expectations

- Each message costs one socket round trip (about 5–30 µs wall time) plus one SimulIDE event.
  Writes are *posted*: QEMU doesn't wait for a reply and may batch them until the next read or
  sync. That leaves reads and quanta as the only blocking costs.
- Plan for slower than real time on busy code, such as tight GPIO loops. Idle FreeRTOS code is
  cheap because QEMU jumps over `waiti`.
- If profiling says so, v2 swaps the socket for a shared-memory ring plus a semaphore,
  without changing the protocol semantics.

---

## 5. Protocol (v1)

Framed little-endian messages: `u16 type, u16 len, payload`. All times are u64 nanoseconds of
virtual time.

| Dir | Message | Payload | Notes |
|---|---|---|---|
| Q→S | `HELLO` | proto version, window list, IRQ count | First message. SimulIDE refuses a version mismatch. |
| S→Q | `RUN_UNTIL` | t | Grants time. QEMU starts paused and waits for the first one. |
| Q→S | `AT` | t | Quantum boundary reached, QEMU blocks. |
| Q→S | `READ` | t, addr, size | QEMU blocks for `READ_RESP`. |
| S→Q | `READ_RESP` | value | |
| Q→S | `WRITE` | t, addr, size, value | Posted, no reply. |
| S→Q | `IRQ` | line, level | Sent with `RUN_UNTIL`/`READ_RESP`. Level-triggered. |
| S→Q | `RESET` | – | RST pin or the sim's reset. Calls `qemu_system_reset_request`. Both clocks go back to 0. |
| S→Q | `SHUTDOWN` | – | Then the process is killed after 1 s if it's still alive. |
| Q→S | `LOG` | text | Bridge diagnostics, optional. |

The protocol is defined in one header, `simulide_bridge_proto.h`, which is copied verbatim into
both repos. It's guarded by `SIMULIDE_BRIDGE_PROTO_VERSION`.

---

## 6. The SimulIDE side

New code in `src/microsim/cores/esp32s3/`, with the phase 1 `Esp32S3` chip as its owner:

- **`QemuLink`** (`eElement`) handles:
  - Process start (`QProcess`), with the executable found as described below.
  - The socket (`QLocalServer`/`QLocalSocket`, which is a Unix socket on macOS and Linux and a
    named pipe on Windows).
  - The handshake, the event loop from §4, timeouts, and teardown.
  - The executable comes from a property "QEMU path", defaulting to `<app>/data/qemu/`.
- **`Esp32S3Bus`**: a sorted list of `(base, size, module)`. It routes `READ`/`WRITE` to modules.
- **Register-block modules**, each written from its TRM chapter, in this order:
  1. **GPIO + IO_MUX + GPIO matrix.** `GPIO_OUT`, `W1TS`/`W1TC`, `ENABLE`, `IN`, `STATUS`
     (interrupts), and `STRAP`. IO_MUX supplies pull-up/pull-down, input enable, and drive
     strength. The matrix's `FUNCn_OUT_SEL`/`IN_SEL` route peripheral signals to pads. Pin
     electrical values come from the datasheet DC table, which phase 1 already uses.
  2. **Interrupt sources**, raised as bridge IRQ lines.
  3. **UART0/1/2**, using SimulIDE's `usartmodule` for the pin-level engine.
  4. **LEDC** (PWM, `ledc_*`), as timers plus compare, driving pins through the matrix.
  5. **I2C0/1** with the S3 command-list controller, using `twimodule` for bus timing and
     open-drain behavior.
  6. **SPI2/SPI3** (GPSPI, not the flash SPI), using `spimodule`.
  7. **SAR ADC** (`adc_oneshot_*`): sample the pin voltage at read or conversion time, then apply
     attenuation and the transfer curve from the datasheet.
  - Base addresses come from the TRM's "Peripheral address mapping" table. From memory they
    are GPIO `0x6000_4000`, IO_MUX `0x6000_9000`, UART0 `0x6000_0000`, I2C0 `0x6001_3000`,
    LEDC `0x6001_9000`, SPI2 `0x6002_4000`. **Verify every one.**
- **Strap pins come free:** the ROM reads `GPIO_STRAP` during boot. That read goes through
  the bridge, so it returns the real circuit level of GPIO0/3/45/46.
- **Unmodeled ranges:** a register read inside a bridged window that no module handles
  returns 0 and logs once. Windows are only declared for ranges we implement, and everything
  else stays native in QEMU.
- **One chip = one QEMU process.** Several ESP32s in one circuit just means several processes
  and several sockets.

---

## 7. Firmware

Firmware is built with **ESP-IDF**.
- `idf.py set-target esp32s3 && idf.py build` produces `build/flash_args`. Merge with
  `esptool.py --chip esp32s3 merge_bin --fill-flash-size 16MB -o flash.bin @flash_args`, which
  SimulIDE can do itself when given the `build/` folder. `idf.py qemu` (the ESP-IDF QEMU
  integration) is the reference for how ESP-IDF launches QEMU.
- `sdkconfig` must match the Nano ESP32 hardware: 16 MB flash, octal PSRAM (if used).
- **Console:** ESP-IDF's default console is UART0, which QEMU emulates. The real Nano ESP32 has
  no USB-to-UART chip, though, so on the actual board you'd set
  `CONFIG_ESP_CONSOLE_USB_SERIAL_JTAG`. Modeling **USB-Serial/JTAG** in SimulIDE (see the
  go/no-go section) lets one firmware configuration run on both the board and the simulator.
- ESP-IDF's installer (`idf_tools.py install qemu-xtensa`) also installs Espressif's QEMU,
  which covers M1.

- **Load firmware:** SimulIDE accepts either a merged 16 MB `flash.bin` or an ESP-IDF
  `build/` folder, which it merges itself using `flash_args`.
- **QEMU arguments:** `-machine esp32s3 -nographic`, the flash `-drive`, the eFuse drive and
  `-global`, `-m 8M` plus octal PSRAM (when the app enables PSRAM), the strap mode, the
  `-icount` options from §4, and `-device simulide-bridge,...`. Exact syntax is in the
  go/no-go section.
- **Not in scope:** Wi-Fi and Bluetooth (not emulated for the S3) and USB-OTG.

---

## 8. Lifecycle

| SimulIDE action | Effect |
|---|---|
| Sim start | Write the flash and eFuse temp files, start QEMU, wait for `HELLO` (5 s timeout), then `RUN_UNTIL(quantum)`. |
| Pause | Stop granting time. QEMU blocks by itself at its next sync. |
| RST pin low, or sim reset | `RESET` |
| Sim stop | `SHUTDOWN`, then kill after 1 s, then delete the temp files. |
| QEMU exits or times out | Stop the sim and show stderr from QEMU in the message box. |

---

## 9. Milestones (each with a pass/fail test)

| # | Milestone | Done when |
|---|---|---|
| M1 | Stock Espressif QEMU boots an ESP-IDF blink app for esp32s3 (16 MB flash), no SimulIDE | The boot log and app output appear over UART0 on stdio. **Done 2026-11-29:** `task qemu` in `SIMPLE-BLINK-ESP32`. |
| M2 | Bridge device and protocol, with a SimulIDE stub that only logs | The log shows blink writing `GPIO_OUT_W1TS`/`W1TC` for GPIO48 at about 500 ms intervals of virtual time. |
| M3 | GPIO + IO_MUX in SimulIDE | The D13 (GPIO48) LED blinks in a circuit, and `gpio_get_level` of a button works. |
| M4 | Interrupts | A `gpio_isr_handler_add` handler on a button fires. Latency is ≤ the quantum. |
| M5 | Serial | `printf` output shows in SimulIDE's serial monitor, over UART0 and over USB-Serial/JTAG. |
| M6 | LEDC | LEDC PWM drives a scope with the right frequency and duty. |
| M7 | I2C | The `i2c_master` driver talks to an existing SimulIDE I2C part (for example a PCF8574 LCD). |
| M8 | SPI | The `spi_master` driver talks to an existing SimulIDE SPI part. |
| M9 | ADC | `adc_oneshot_read` of a potentiometer matches within the datasheet tolerance. |
| M10 | Packaging | CI builds QEMU for all 4 platforms, and a SimulIDE release finds it with no setup. |

Rough effort, for one experienced developer: M1–M3 take 2–3 weeks, the bulk of the risk.
M4–M9 take about 1 week per peripheral. M10 takes about 1 week.

---

## 10. Open questions and things to verify first

Items 1, 3 and 4 below were resolved by the go/no-go check at the top of this document.

1. ~~Machine name, emulated peripherals, flash/eFuse/PSRAM options.~~ Resolved.
2. ~~Whether Espressif QEMU's S3 runs with `-icount`.~~ Resolved: it works. See "icount test results".
3. ~~ROM redistribution.~~ The ROM is built into the fork.
4. ~~Console and partitions.~~ Resolved. The console is UART0 or USB-Serial/JTAG (no USB-OTG),
   and partitions follow ESP-IDF's `flash_args`. See the go/no-go section.
5. The TRM peripheral base addresses, interrupt source numbers, and the GPIO matrix signal table.
6. Whether QEMU's native ESP32-S3 code depends on its own GPIO/IO_MUX model state (for example
   flash pin setup). If so, that window must forward to the native model as well. The bridge
   could support "shadow" windows that let QEMU's model handle writes too.
