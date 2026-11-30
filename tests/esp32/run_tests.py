#!/usr/bin/env python3
"""
ESP32-S3 milestone tests: run each test circuit headless in SimulIDE and check the results.

    tests/esp32/run_tests.py [test ...]          (default: all)

Each test is tests/esp32/<name>.sim1 with firmware tests/esp32/firmware/build/<name> (built with
build_firmware.sh when missing). The firmware prints "TEST <id> PASS|FAIL <why>" lines and
"TEST done"; some tests also check pin waveforms from SimulIDE's trace (SIMULIDE_ESP32_TRACE).

Environment: SIMULIDE (the simulide binary; default: the build_XX one), SIMULIDE_QEMU (the QEMU
with the SimulIDE bridge; default: SimulIDE's own search).
"""
import os, re, subprocess, sys, time

HERE = os.path.dirname(os.path.abspath(__file__))
ROOT = os.path.dirname(os.path.dirname(HERE))
_EXE = {"darwin": "simulide.app/Contents/MacOS/simulide", "win32": "simulide.exe"}.get(sys.platform, "simulide")
DEFAULT_SIMULIDE = os.path.join(ROOT, "build_XX/executables/SimulIDE_2.0.0-", _EXE)

# name: (simulated ms to run, extra checker or None[, firmware if not <name>[, must print "TEST done"]])
def edges(trace, gpio):
    return [(t, s) for t, g, s in trace if g == gpio]

def check_gpio(trace, out):
    falls = [t for t, s in edges(trace, 6) if s == "in falling"]
    echo = [t for t, s in edges(trace, 7) if s in ("high", "low")]
    lat = []
    for e in echo:
        prev = [f for f in falls if f <= e]
        if prev:
            lat.append((e - prev[-1]) * 1000)
    if not lat:
        return False, "no interrupt echoes in the trace"
    worst = max(lat)
    # Interrupts reach QEMU at its next sync point: at most one quantum (100 us) plus the handler
    return worst <= 105, "interrupt latency %.1f..%.1f us (quantum 100 us)" % (min(lat), worst)

def pwm(trace, gpio):
    e = edges(trace, gpio)
    rises = [t for t, s in e if s == "high"]
    falls = [t for t, s in e if s == "low"]
    per = [b - a for a, b in zip(rises, rises[1:])]
    highs = []
    for r in rises[:-1]:
        f = [x for x in falls if x > r]
        if f:
            highs.append(f[0] - r)
    return per, highs

def check_ledc(trace, out):
    per, highs = pwm(trace, 8)
    if len(per) < 10:
        return False, "GPIO8: too few PWM cycles (%d)" % len(per)
    ok = all(abs(p - 1.0) < 1e-6 for p in per) and all(abs(h - 0.25) < 1e-6 for h in highs)
    per1, highs1 = pwm(trace, 7)
    ok1 = len(per1) > 10 and all(abs(p - 0.2) < 1e-6 for p in per1) and abs(max(highs1) - 0.15625) < 1e-6
    return ok and ok1, "GPIO8 period %.6f ms high %.6f ms; GPIO7 period %.6f ms, faded to %.6f ms" % (
        per[0], highs[0], per1[0] if per1 else 0, max(highs1) if highs1 else 0)

def check_reset(trace, out):
    # RST is a 2 Hz clock, low first: the chip is held in reset while it's low and boots on
    # every rising edge (250, 750, 1250 ms)
    boots = [float(m[1]) for m in re.finditer(r"ESP32 ([\d.]+) ms USB: rst:0x1 \(POWERON\)", out)]
    ok = len(boots) == 3 and all(abs(b - e) < 1.0 for b, e in zip(boots, (250, 750, 1250)))
    return ok, "boots at %s ms (expect 250, 750, 1250)" % ", ".join("%.1f" % b for b in boots)

def check_stubs(trace, out):
    ok = re.search(r"WARNING .*RMT.*isn't simulated", out) is not None
    return ok, "SimulIDE named the unsimulated RMT" if ok else "no warning about the RMT"

RADIO = r"WARNING .*Wi-Fi and Bluetooth radio.*isn't simulated"

def check_wifi(trace, out):
    # One warning however often the driver touches the radio, and the simulation carries on
    warns = len(re.findall(RADIO, out))
    ticks = len(re.findall(r"UART0: TEST wifi_tick", out))
    return warns == 1 and ticks >= 4, "%d radio warning(s) (expect 1); the other core ticked %d times" % (warns, ticks)

TESTS = {
    "gpio": (1500, check_gpio),
    "uart": (300, None),
    "ledc": (200, check_ledc),
    "i2c":  (300, None),
    "spi":  (300, None),
    "adc":  (300, None),
    # The GPIO test again, through the Arduino Nano ESP32 board's header pins (D2, D3, D4, D13)
    "nano_gpio": (1500, check_gpio, "gpio"),
    # The board's RST pin (EN): hold in reset and reboot. The firmware never gets to finish.
    "nano_reset": (1600, check_reset, "gpio", False),
    # Firmware using a peripheral nobody simulates (RMT): SimulIDE must say so
    "stubs": (300, check_stubs),
    # Firmware starting Wi-Fi: one warning, no dialog, no stop. esp_wifi_start() never returns.
    "wifi": (500, check_wifi, "wifi", False),
}

def run(name, simulide):
    ms, checker = TESTS[name][:2]
    firmware = TESTS[name][2] if len(TESTS[name]) > 2 else name
    must_finish = TESTS[name][3] if len(TESTS[name]) > 3 else True
    fw = os.path.join(HERE, "firmware/build", firmware, "flash_args")
    if not os.path.exists(fw):
        subprocess.run([os.path.join(HERE, "build_firmware.sh"), firmware], check=True)
    env = dict(os.environ, SIMULIDE_ESP32_TRACE="1")
    start = time.time()
    p = subprocess.run([simulide, "-nogui", "-run", str(ms), os.path.join(HERE, name + ".sim1")],
                       env=env, capture_output=True, text=True, timeout=600)
    wall = time.time() - start
    out = p.stdout + p.stderr
    results, trace, done = [], [], False
    for line in out.splitlines():
        m = re.match(r"ESP32 ([\d.]+) ms UART0: TEST (\S+) ?(\S*) ?(.*)", line.strip())
        if m:
            if m[2] == "done":
                done = True
            elif m[3] in ("PASS", "FAIL"):
                results.append((m[2], m[3] == "PASS", m[4]))
            continue
        m = re.match(r"ESP32 ([\d.]+) ms GPIO(\d+) (.*)", line.strip())
        if m:
            trace.append((float(m[1]), int(m[2]), m[3].strip()))
    if checker:
        ok, why = checker(trace, out)
        results.append((name + "_trace", ok, why))
    # Every boot: rtc_init()'s o_code calibration succeeds (the analog I2C model), and its radio
    # power-down writes don't count as using the radio
    bad = [w for w in ("o_code calibration fail",) if w in out]
    if name != "wifi" and re.search(RADIO, out):
        bad.append("radio warning")
    if bad:
        results.append((name + "_boot", False, ", ".join(bad)))
    if must_finish and not done:
        results.append((name + "_done", False, "firmware didn't finish (exit %d)" % p.returncode))
    if p.returncode != 0:
        results.append((name + "_exit", False, "SimulIDE exit code %d" % p.returncode))
        errors = [l for l in out.splitlines() if "error" in l.lower()]
        for l in errors[-5:]:
            print("   ", l)
    return results, wall

def main():
    simulide = os.environ.get("SIMULIDE", DEFAULT_SIMULIDE)
    names = sys.argv[1:] or [n for n in TESTS if os.path.exists(os.path.join(HERE, n + ".sim1"))]
    failed = 0
    for name in names:
        results, wall = run(name, simulide)
        print("── %s (%.1f s wall)" % (name, wall))
        for rid, ok, why in results:
            print("   %s %-16s %s" % ("PASS" if ok else "FAIL", rid, why))
            failed += not ok
    print("\n%s" % ("All passed" if not failed else "%d FAILED" % failed))
    sys.exit(1 if failed else 0)

if __name__ == "__main__":
    main()
