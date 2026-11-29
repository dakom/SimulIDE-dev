# How MCUs and boards are defined today

## Component list sources

`ComponentList::createList()` (`src/gui/componentlist/componentlist.cpp`) loads, in order:

1. Built-in C++ items registered in `ItemLibrary::loadItems()` (`src/gui/componentlist/itemlibrary.cpp`).
   The "Micro" category is created there; "Arduino", "AVR", "PIC", ... are empty folder items.
2. Component sets from the user dir and the config dir (`getConfigPath("data")`).
3. Installed component packs (`Installer`, downloaded from `simulide.com/p/direct_downloads/components/`).
   On this Mac they land in `~/Library/Application Support/simulide/components/`.

So the Arduino boards and the AVR chips are **not in this repo**. They come from the
downloaded packs (`Arduino.zip`, `AVR.zip`).

## A component set

An XML file listing items, e.g. `components/Arduino/arduinos.xml`:

```xml
<itemlib>
    <itemset category="Arduino" type="Subcircuit" folder="arduino">
        <item name="Nano" />
        ...
```

MCU sets (`AVR/avr.xml`) use `type="MCU"` with `package=` and `data=` attributes pointing
at a package file and a chip description (registers, peripherals).

## A board (`arduino/Nano/Nano.sim1`)

A normal circuit file, used as a subcircuit of `SubcType="Board"`:

- 1 `Package` item: board image (`Background="nano_board.png"`, embedded as `BckGndData` hex),
  size in grid cells (`Width="8" Height="19"`), and `Package_File="Nano.package"` for pin positions.
- 1 `MCU` item: the ATmega328 (`m328 TQFP`), `Frequency="16 MHz"`, `MainMcu="true"`.
- About 38 `Connector`s and 29 `Tunnel`s wiring package pins to MCU pins.
- `Rail`s (5 V, 3.3 V), `Ground`, a `Resistor`, a `Buffer`, and a `LedBar` (the on-board LEDs).

So a new board is mostly "draw a board image, write a `.package`, wire it up in a `.sim1`".
No C++ is needed unless the chip inside is new, and for the ESP32-S3 it is.

## Pin voltages

`IoPin` (`src/gui/circuitwidget/iopin.h`) has `setOutHighV/LowV` and `setInputHighV/LowV`.
Logic families (`src/components/logicfamily.*`) already use this. A 3.3 V chip just sets
`outHighV = 3.3` and thresholds of about 0.75*VDD and 0.25*VDD.
