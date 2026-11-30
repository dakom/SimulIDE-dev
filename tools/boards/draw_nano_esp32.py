#!/usr/bin/env python3
"""
Draws the Arduino Nano ESP32 board image and icon for SimulIDE (our own drawing, not Arduino's
artwork). Needs Pillow. Output goes next to the board's .sim1:

    python3 tools/boards/draw_nano_esp32.py resources/data/components/ESP32/esp32/NanoESP32

Geometry: the board is 8 x 19 grid cells (64 x 152 scene units, 18 x 45 mm in reality) like
SimulIDE's Nano. Headers: x = 8 and 56, y = 16..128 every 8 units (0.1"), USB-C at the top
(the pin 1 end). Drawn at 4x for a sharp image when zoomed.
"""
import sys
from PIL import Image, ImageDraw, ImageFont

S = 4                       # pixels per scene unit
W, H = 64 * S, 152 * S

PCB      = (12, 110, 116)   # teal solder mask
PCB_EDGE = (8, 80, 86)
SILK     = (235, 240, 240)
COPPER   = (214, 175, 82)
HOLE     = (30, 30, 30)
METAL    = (196, 200, 204)
METAL_DK = (140, 145, 150)

def font(size):
    try:
        return ImageFont.load_default(size=size)
    except TypeError:
        return ImageFont.load_default()

def board():
    im = Image.new("RGBA", (W, H), (0, 0, 0, 0))
    d = ImageDraw.Draw(im)
    d.rounded_rectangle([0, 4 * S, W - 1, H - 1], radius=3 * S, fill=PCB, outline=PCB_EDGE, width=S)

    # USB-C receptacle, overhanging the top edge
    d.rounded_rectangle([20 * S, 0, 44 * S, 11 * S], radius=2 * S, fill=METAL, outline=METAL_DK, width=S // 2)
    d.rounded_rectangle([23 * S, 2 * S, 41 * S, 6 * S], radius=2 * S, fill=(60, 60, 60))

    # Header holes: 15 per side
    for i in range(15):
        y = (16 + 8 * i) * S
        for x in (8 * S, 56 * S):
            d.ellipse([x - 3 * S, y - 3 * S, x + 3 * S, y + 3 * S], fill=COPPER)
            d.ellipse([x - 1.6 * S, y - 1.6 * S, x + 1.6 * S, y + 1.6 * S], fill=HOLE)

    # Everything else sits in the middle column (x 25..39): SimulIDE draws the pin labels
    # inside the board, next to each hole.

    # Reset button, under the USB connector
    d.rounded_rectangle([26 * S, 13 * S, 38 * S, 21 * S], radius=S, fill=METAL, outline=METAL_DK)
    d.ellipse([29 * S, 14 * S, 35 * S, 20 * S], fill=(70, 70, 70))

    # LED footprints, top to bottom: power, RGB red, green, blue, L (D13). The LEDs are
    # SimulIDE parts placed on top of them (see make_nano_esp32.py: LED_Y).
    for y in (26, 34, 42, 50, 58):
        d.rectangle([27 * S, (y - 3) * S, 37 * S, (y + 3) * S], fill=(225, 225, 225))

    # u-blox NORA-W106 module (ESP32-S3 inside), label running along it
    d.rounded_rectangle([27 * S, 64 * S, 37 * S, 118 * S], radius=S, fill=METAL, outline=METAL_DK, width=S // 2)
    label = Image.new("RGBA", (54 * S, 12 * S), (0, 0, 0, 0))
    ld = ImageDraw.Draw(label)
    ld.text((27 * S, 4 * S), "NORA-W106", fill=(60, 60, 60), font=font(4 * S), anchor="mm")
    ld.text((27 * S, 9 * S), "ESP32-S3", fill=(90, 90, 90), font=font(3.5 * S), anchor="mm")
    label = label.rotate(90, expand=True)
    im.alpha_composite(label, (26 * S, 64 * S))   # 12 units wide once rotated: centred on x 32

    # Board name, along the bottom
    d.text((32 * S, 136 * S), "NANO", fill=SILK, font=font(6 * S), anchor="mm")
    d.text((32 * S, 143 * S), "ESP32", fill=SILK, font=font(6 * S), anchor="mm")
    return im

def icon(im):
    """32 x 26 component-list icon: the board turned sideways, USB-C on the left"""
    side = im.rotate(90, expand=True).resize((32 * 4, 13 * 4), Image.LANCZOS)
    ic = Image.new("RGBA", (32 * 4, 26 * 4), (0, 0, 0, 0))
    ic.paste(side, (0, 6 * 4), side)
    return ic.resize((32, 26), Image.LANCZOS)

if __name__ == "__main__":
    out = sys.argv[1] if len(sys.argv) > 1 else "."
    im = board()
    im.save(f"{out}/nano_esp32_board.png", optimize=True)
    icon(im).save(f"{out}/NanoESP32_icon.png", optimize=True)
    print("wrote", f"{out}/nano_esp32_board.png", f"{out}/NanoESP32_icon.png")
