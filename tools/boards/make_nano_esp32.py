#!/usr/bin/env python3
"""
Writes the Arduino Nano ESP32 board for SimulIDE: NanoESP32.sim1 (a "Board" subcircuit around
the Esp32S3 chip) and the esp32.xml component set that lists it.

    python3 tools/boards/make_nano_esp32.py resources/data/components/ESP32

Run tools/boards/draw_nano_esp32.py first: the board image is embedded in the .sim1.
Header pinout and wiring: docs/plans/esp32/nano-esp32-hardware.md (checked against Arduino's
ABX00083 datasheet, full pinout and pins_arduino.h).
"""
import os, sys

# Header pins, top (USB-C) to bottom. (id, label, ESP32-S3 GPIO or a special net)
LEFT = [("D13", "D13", 48), ("3V3", "3V3", "3V3"), ("B0", "B0", 46),
        ("A0", "A0", 1), ("A1", "A1", 2), ("A2", "A2", 3), ("A3", "A3", 4),
        ("A4", "A4", 11), ("A5", "A5", 12), ("A6", "A6", 13), ("A7", "A7", 14),
        ("VBUS", "VBUS", "VBUS"), ("B1", "B1", 0), ("GND0", "GND", "GND"), ("VIN", "VIN", None)]
RIGHT = [("D12", "D12", 47), ("D11", "D11", 38), ("D10", "D10", 21), ("D9", "D9", 18),
         ("D8", "D8", 17), ("D7", "D7", 10), ("D6", "D6", 9), ("D5", "D5", 8), ("D4", "D4", 7),
         ("D3", "D3", 6), ("D2", "D2", 5), ("GND1", "GND", "GND"), ("RST", "RST", "EN"),
         ("D0", "D0 RX", 44), ("D1", "D1 TX", 43)]

LED_Y = (26, 34, 42, 50, 58)   # Power, R, G, B, L: footprint centres in the board image (y)

COMMON = ('mainComp="false" Show_id="false" Show_Val="false" rotation="0" hflip="1" vflip="1" '
          'idLabPos="-16,-24" labelrot="0" valLabPos="0,0" valLabRot="0" ')
HIDDEN = 'boardPos="-1e+06,-1e+06" circPos="0,0" boardRot="-1e+06" circRot="0" boardHflip="1" boardVflip="1" '

class Sim:
    def __init__(self):
        self.items, self.wires, self.n = [], [], 100

    def uid(self, kind):
        self.n += 1
        return f"{kind}-{self.n}"

    def add(self, kind, pos, props="", board=None, uid=None):
        uid = uid or self.uid(kind)
        place = HIDDEN if board is None else (
            f'boardPos="{board[0]},{board[1]}" circPos="0,0" boardRot="{board[2]}" circRot="0" '
            'boardHflip="1" boardVflip="1" ')
        self.items.append(f'<item itemtype="{kind}" CircId="{uid}" {COMMON}Pos="{pos[0]},{pos[1]}" '
                          f'label="{uid}" {place}{props}/>')
        return uid

    def node(self, pos):
        uid = self.uid("Node")
        self.items.append(f'<item itemtype="Node" CircId="{uid}" mainComp="false" {HIDDEN}Pos="{pos[0]},{pos[1]}" />')
        return uid

    def wire(self, a, b):
        k = len(self.wires) + 1
        self.wires.append(f'<item itemtype="Connector" uid="connector-{k}" startpinid="{a}" '
                          f'endpinid="{b}" pointList="0,0,8,0" />')

def package(image_hex):
    pins = []
    for x, angle, col in ((8, 180, LEFT), (56, 0, RIGHT)):
        for i, (pid, label, _) in enumerate(col):
            pins.append(f"Pin; type=; xpos={x}; ypos={16 + 8 * i}; angle={angle}; length=1; "
                        f"space=4; id={pid}; label={label}")
    return ('<item itemtype="Package" CircId="Package-1" mainComp="false" Show_id="true" '
            'Show_Val="false" Pos="-400,-200" rotation="0" hflip="1" vflip="1" '
            'label="Arduino Nano ESP32" idLabPos="-2,-31" labelrot="0" valLabPos="0,0" '
            f'valLabRot="0" {HIDDEN}SubcType="Board" Width="8" Height="19" Name="" '
            'Logic_Symbol="false" Custom_Color="false" BckGndColor="#ffffff" '
            'Background="nano_esp32_board.png" Border="false" '
            f'BckGndData="{image_hex}" Pins="' + "&#xa;".join(pins) + '&#xa;" />')

def build(image_hex):
    s = Sim()
    chip = s.add("Esp32S3", (0, 0), 'Quantum="100 µs" Psram="true" ', uid="Esp32S3-1")
    # The chip is the board's main component: its menu (Load firmware, serial monitors) and
    # properties show on the board.
    s.items[-1] = s.items[-1].replace('mainComp="false"', 'mainComp="true"', 1)

    def rail(volts, pos):
        return s.add("Rail", pos, f'Voltage="{volts} V" ') + "-outnod"

    def gnd(pos):
        return s.add("Ground", pos) + "-Gnd"

    # Chip supply pins
    s.wire(f"{chip}-3V3", rail(3.3, (-60, 0)))
    s.wire(f"{chip}-GND", gnd((-60, 20)))

    # On-board parts that share a pad with a header pin: user LED (D13), RGB LED (B0, B1)
    shared = {}
    y = 0
    for pid, _, net in LEFT + RIGHT:
        y += 16
        tun = s.add("Tunnel", (160, y), f'Name="{pid}" IsBus="false" ') + "-pin"
        if net is None:                        # VIN: the buck converter's input, nothing to model
            continue
        if net == "3V3":
            s.wire(tun, rail(3.3, (200, y)))
        elif net == "VBUS":                    # USB powered: 5 V from the connector
            s.wire(tun, rail(5, (200, y)))
        elif net == "GND":
            s.wire(tun, gnd((200, y)))
        elif net == "EN":                      # RST: CHIP_PU, 10k pull-up to 3V3
            n = s.node((140, y))
            s.wire(tun, f"{n}-0")
            s.wire(f"{n}-1", f"{chip}-EN")
            r = s.add("Resistor", (120, y), 'Resistance="10 kΩ" ')
            s.wire(f"{n}-2", f"{r}-lPin")
            s.wire(f"{r}-rPin", rail(3.3, (100, y)))
        elif pid == "D1":                      # TX0 has a 499 ohm series resistor (pinout p.3)
            r = s.add("Resistor", (140, y), 'Resistance="499 Ω" ')
            s.wire(tun, f"{r}-lPin")
            s.wire(f"{r}-rPin", f"{chip}-GPIO43")
        elif net in (48, 46, 0):               # Also an on-board LED: join with a node
            n = s.node((140, y))
            s.wire(tun, f"{n}-0")
            s.wire(f"{n}-1", f"{chip}-GPIO{net}")
            shared[net] = f"{n}-2"
        else:
            s.wire(tun, f"{chip}-GPIO{net}")

    # On-board LEDs, small LedBars stacked on the footprints in the board image (LED_Y)
    def led(color, vf, y, grounded):
        # Small SMD LEDs look fully lit at ~2 mA (LedBar brightness = current / MaxCurrent)
        props = (f'Color="{color}" Size="1 _Leds" Grounded="{"true" if grounded else "false"}" '
                 f'Threshold="{vf} V" MaxCurrent="0.002 A" Resistance="680 Ω" ')
        return s.add("LedBar", (240, y*2), props, board=(28, y + 28, 0))   # LED body centred on (32, y)

    pwr = led("Green", 2.4, LED_Y[0], True)               # Power: always on
    s.wire(f"{pwr}-led0-pinP", rail(3.3, (220, 0)))
    # RGB LED: common anode on 3V3, active low. R = GPIO46 (B0), G = GPIO0 (B1), B = GPIO45
    for (color, vf, y, cathode) in (("Red", 1.8, LED_Y[1], shared[46]), ("Green", 2.4, LED_Y[2], shared[0]),
                                    ("Blue", 2.6, LED_Y[3], f"{chip}-GPIO45")):
        l = led(color, vf, y, False)
        s.wire(f"{l}-led0-pinP", rail(3.3, (260, y)))
        s.wire(f"{l}-led0-pinN", cathode)
    user = led("Orange", 2.0, LED_Y[4], True)             # L on D13 (GPIO48), active high
    s.wire(f"{user}-led0-pinP", shared[48])

    head = ('<circuit version="1.2.0" rev="2300" stepSize="1000000" stepsPS="1000000" '
            'NLsteps="100000" reaStep="1000000" animate="0" width="3200" height="2400" >')
    return "\n\n".join([head, package(image_hex)] + s.items + s.wires + ["</circuit>"]) + "\n"

if __name__ == "__main__":
    out = sys.argv[1] if len(sys.argv) > 1 else "."
    board_dir = os.path.join(out, "esp32", "NanoESP32")
    image = open(os.path.join(board_dir, "nano_esp32_board.png"), "rb").read()
    with open(os.path.join(board_dir, "NanoESP32.sim1"), "w", encoding="utf-8") as f:
        f.write(build(image.hex().upper()))
    with open(os.path.join(out, "esp32.xml"), "w", encoding="utf-8") as f:
        f.write('<!DOCTYPE SimulIDE>\n\n<itemlib>\n'
                '    <itemset category="ESP32" type="Subcircuit" folder="esp32">\n'
                '        <item name="NanoESP32" info="Arduino Nano ESP32"/>\n'
                '    </itemset>\n</itemlib>\n')
    print("wrote", board_dir + "/NanoESP32.sim1", out + "/esp32.xml")
