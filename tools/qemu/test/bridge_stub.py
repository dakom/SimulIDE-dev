#!/usr/bin/env python3
"""
Milestone M2 check: a stand-in for SimulIDE that speaks the simulide-bridge protocol.

It bridges the ESP32-S3 GPIO block only, answers every read with the reset value (and the
strapping register with "SPI boot"), and logs GPIO output writes with their virtual time.

    tools/qemu/test/bridge_stub.py --qemu <qemu-system-xtensa> --flash flash.bin --seconds 3

Pass when GPIO48 (the Nano ESP32's LED on D13) toggles every 500 ms of virtual time.
"""
import argparse, os, socket, struct, subprocess, sys, tempfile, time

HELLO, CONFIG, AT, RUN_UNTIL, READ, READ_RESP, WRITE, IRQ, RESET, SHUTDOWN, LOG = range(1, 12)

GPIO_BASE = 0x60004000
GPIO_STRAP = GPIO_BASE + 0x38
OUT_REGS = {0x04: "OUT", 0x08: "OUT_W1TS", 0x0C: "OUT_W1TC",
            0x10: "OUT1", 0x14: "OUT1_W1TS", 0x18: "OUT1_W1TC"}
STRAP_SPI_BOOT = int(os.environ.get("STRAP","8"),0)  # TRM GPIO_STRAPPING: bit3 = GPIO0 (pulled up), others pulled down


def recv_exact(conn, n):
    data = b""
    while len(data) < n:
        chunk = conn.recv(n - len(data))
        if not chunk:
            raise EOFError
        data += chunk
    return data


def send(conn, typ, payload=b""):
    conn.sendall(struct.pack("<HH", typ, len(payload)) + payload)


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument("--qemu", required=True)
    ap.add_argument("--flash", required=True)
    ap.add_argument("--seconds", type=float, default=3.0, help="virtual seconds to run")
    ap.add_argument("--quantum-us", type=int, default=100)
    args = ap.parse_args()

    srv = socket.socket()
    srv.bind(("127.0.0.1", 0))
    srv.listen(1)
    port = srv.getsockname()[1]

    efuse = tempfile.NamedTemporaryFile(suffix=".bin", delete=False)
    efuse.write(bytes(1024)); efuse.close()
    cmd = [args.qemu, "-nographic", "-machine", f"esp32s3,simulide=127.0.0.1:{port}",
           "-drive", f"file={args.flash},if=mtd,format=raw,snapshot=on",
           "-drive", f"file={efuse.name},if=none,format=raw,id=efuse",
           "-global", "driver=nvram.esp32s3.efuse,property=drive,value=efuse",
           "-icount", "shift=2,align=off,sleep=off", "-serial", "file:" + os.environ.get("QEMU_OUT", "/dev/null"), "-monitor", "none"]
    qemu = subprocess.Popen(cmd, stdout=subprocess.DEVNULL, stderr=subprocess.PIPE)
    srv.settimeout(10)
    conn, _ = srv.accept()
    conn.setsockopt(socket.IPPROTO_TCP, socket.TCP_NODELAY, 1)

    typ, ln = struct.unpack("<HH", recv_exact(conn, 4))
    version, = struct.unpack("<I", recv_exact(conn, ln))
    assert typ == HELLO and version == 4, (typ, version)
    quantum = args.quantum_us * 1000
    send(conn, CONFIG, struct.pack("<III", quantum, 1, 0) + struct.pack("<II", GPIO_BASE, 0x1000))

    end = int(args.seconds * 1e9)
    counts = {"AT": 0, "READ": 0, "WRITE": 0}
    led_toggles = []
    out1 = 0
    last_t = 0
    wall = time.time()
    try:
        while True:
            typ, ln = struct.unpack("<HH", recv_exact(conn, 4))
            p = recv_exact(conn, ln)
            if typ == AT:
                t, pc = struct.unpack("<QI", p)
                counts["AT"] += 1
                if t >= end:
                    break
                send(conn, RUN_UNTIL, struct.pack("<Q", t + quantum))
            elif typ == READ:
                t, addr, size = struct.unpack("<QII", p)
                counts["READ"] += 1
                if os.environ.get("TRACE"): print(f"R {t} {addr:#x}")
                send(conn, READ_RESP, struct.pack("<II", STRAP_SPI_BOOT if addr == GPIO_STRAP else 0, 0))
            elif typ == WRITE:
                t, addr, size, value = struct.unpack("<QIII", p)
                counts["WRITE"] += 1
                if os.environ.get("TRACE"): print(f"W {t} {addr:#x} {value:#x}")
                reg = OUT_REGS.get(addr - GPIO_BASE)
                if reg in ("OUT1_W1TS", "OUT1_W1TC") and value & (1 << 16):
                    led_toggles.append((t, reg))
                    print(f"{t/1e6:12.3f} ms  GPIO48 {'high' if reg == 'OUT1_W1TS' else 'low'}")
            elif typ == RESET:          # QEMU reset the SoC (at start, too)
                t, = struct.unpack("<Q", p)
            elif typ == LOG:
                print("LOG:", p.decode(errors="replace"))
            else:
                print("unexpected message", typ); break
            if typ in (AT, READ, WRITE, RESET):
                assert t >= last_t, f"time went backwards: {last_t} -> {t}"
                last_t = t
    except EOFError:
        print("QEMU closed the connection")
        print(qemu.stderr.read().decode(errors="replace"))
    send(conn, SHUTDOWN)
    qemu.wait(timeout=5)
    os.unlink(efuse.name)

    wall = time.time() - wall
    print(f"virtual {last_t/1e9:.3f} s in {wall:.2f} s wall; messages {counts}")
    # Pass: steady 500 ms toggling after boot
    times = [t for t, _ in led_toggles]
    gaps = [b - a for a, b in zip(times, times[1:])]
    ok = len(gaps) >= 2 and all(abs(g - 500e6) < 1e6 for g in gaps)
    print("M2", "PASS" if ok else "FAIL", [round(g / 1e6, 3) for g in gaps])
    sys.exit(0 if ok else 1)


if __name__ == "__main__":
    main()
