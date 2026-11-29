# ESP32 section + Arduino Nano ESP32 (S3): plausibility

Status: plan complete; nothing implemented in SimulIDE yet. Written 2026-11-29. The QEMU go/no-go and `-icount` checks are done and passed.

## Goal

1. Add an **ESP32** category under the Micro components.
2. Put one part in it: the **Arduino Nano ESP32** (ABX00083, u-blox NORA-W106 = ESP32-S3).
3. Phase 1 is graphics and wiring only: the right board, the right pins, 3.3 V logic levels,
   power pins that behave. Phase 2 (later) is loading firmware and emulating the chip.

## Verdict

**Plausible, and phase 1 is small.** SimulIDE already has everything phase 1 needs:

- Boards like the Arduino Nano are *data, not C++*: a `.sim1` subcircuit with a `Package`
  (board image + pin layout) plus internal parts. See [how-boards-work.md](how-boards-work.md).
- `IoPin` supports arbitrary output/input voltage levels (`setOutHighV`, `setInputHighV`, ...),
  so 3.3 V logic is not a problem.

**Approach: first principles.** Work from the official Espressif and Arduino documents
(see [sources.md](sources.md)). Upstream's deleted QEMU-based ESP32 code (`12ec3d55`) is
deliberately **not** used.

Phase 2 (real firmware) uses **Espressif's QEMU fork as a separate process**, with a small
generic bridge device that we add to it. SimulIDE models the pin-facing peripherals from the
TRM and is the time master. Full design: [phase2-qemu-integration.md](phase2-qemu-integration.md).
It's the hard part (weeks), and phase 1's chip component is the piece it plugs into.

## Files

- [sources.md](sources.md): the official documents everything should be checked against.
- [how-boards-work.md](how-boards-work.md): how existing MCUs and Arduino boards are defined and loaded.
- [nano-esp32-hardware.md](nano-esp32-hardware.md): the board's pins, voltages, and GPIO mapping.
- [phase1-plan.md](phase1-plan.md): the two ways to do phase 1, and the recommended one.
- [phase2-qemu-integration.md](phase2-qemu-integration.md): phase 2 design (QEMU integration, time sync, protocol, milestones).
