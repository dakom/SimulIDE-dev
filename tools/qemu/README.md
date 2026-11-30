# QEMU for SimulIDE's ESP32-S3

SimulIDE runs ESP32-S3 firmware in QEMU and ships it inside SimulIDE. The QEMU sources are the
submodule `tools/qemu/qemu`: [github.com/dakom/qemu](https://github.com/dakom/qemu), a fork of
[Espressif's QEMU](https://github.com/espressif/qemu) whose `main` is Espressif's tag
`esp-develop-9.2.2-20260417` plus SimulIDE's commits:

- `hw/xtensa/esp32s3_intc`: make the interrupt matrix level-aware (a real bug: interrupts
  raised while ESP-IDF had them disabled were lost)
- `target/xtensa, hw/xtensa/esp32s3`: CCOUNT follows the CPU clock
- `hw/misc`: the `simulide-bridge` device and `-machine esp32s3,simulide=host:port`
- `meson`: don't compile slirp support when libslirp isn't there (built with `--disable-slirp`:
  SimulIDE needs no QEMU networking, and MSYS2 no longer ships libslirp)

Design: [docs/plans/esp32/phase2-qemu-integration.md](../../docs/plans/esp32/phase2-qemu-integration.md).

| Here | What |
|---|---|
| `qemu/` | The submodule (shallow; `build-qemu.sh` fetches it when needed) |
| `build-qemu.sh` | Builds `qemu-system-xtensa` out of tree in `build/`, installs a self-contained copy (default `build_XX/qemu/`), which the SimulIDE build bundles |
| `test/bridge_stub.py` | Milestone M2 test: a stand-in for SimulIDE that logs GPIO writes |
| `../../.github/workflows/qemu-esp32.yml` | CI: builds it for macOS (arm64, x86_64), Linux and Windows |

The protocol header `src/microsim/cores/esp32s3/simulide_bridge_proto.h` exists in both repos
(QEMU has it at `include/hw/misc/`); `build-qemu.sh` stops if the two differ.

## Changing QEMU

```sh
cd tools/qemu/qemu
git fetch --unshallow origin main      # once, for history
# edit, build with ../build-qemu.sh, run tests/esp32/run_tests.py
git commit ... && git push origin main
cd ../../.. && git add tools/qemu/qemu  # SimulIDE now pins the new commit
```

To move to a newer Espressif release: in the submodule, fetch Espressif's tag, rebase `main` on
it, rebuild, run the tests, push (`--force-with-lease`, it's a rebase), and commit the new
submodule pointer in SimulIDE.

QEMU is GPLv2: the binary ships with its `COPYING` and a `README.txt` naming the exact source
commit (`share/qemu/`). The bridge files are GPL-2.0-or-later.

## Before a binary release

- Ship the corresponding source with the release, or a written offer (GPLv2 §3): an archive of
  the pinned dakom/qemu commit. `share/qemu/README.txt` names it.
- Include the licence texts of the bundled libraries (`share/qemu/README.txt` lists them).
- Check the redistribution terms of `esp32s3_rev0_rom.bin` (from Espressif's QEMU repository)
  with Espressif.
- Run the CI workflow once and fix what differs from the macOS build tested here: Linux needs
  `patchelf` and glibc >= the build machine's, Windows uses a static MSYS2 build (untested).
- Cross builds of SimulIDE: set `SIMULIDE_QEMU_DIR` to a QEMU built for the target.
