/***************************************************************************
 *   Copyright (C) 2026 by SimulIDE contributors                           *
 *                                                                         *
 ***( see copyright.txt file at root folder )*******************************/

#pragma once

#include <cstdint>
#include <QString>
#include <QList>
#include <QByteArray>

class Esp32S3;

// SIMULIDE_ESP32_TRACE=1 in the environment: log pad changes and serial lines (for tests)
bool esp32Trace();
void esp32TraceLine( QString source, QByteArray* line, uint8_t byte );  // Logs at '\n'

// Something the simulation carries on with (the firmware uses a peripheral nobody simulates,
// SPI with DMA): one "WARNING" line in SimulIDE's output panel (under the circuit, where script
// and debug messages go) and on stderr. Never a dialog: it must not block the GUI. Callers
// de-duplicate it (Esp32S3::warning). Any thread.
void esp32Warning( QString source, QString text );

// Something that stops the simulation (no QEMU, no firmware, QEMU failed): an "ERROR" line in
// the same places, and a message box, unless SimulIDE runs without its GUI (-nogui). Any thread.
void esp32Error( QString source, QString text );

// One ESP32-S3 peripheral register block, modelled from its TRM chapter.
// QEMU forwards guest accesses inside [base, base+size) to read()/write(), at the exact
// virtual time they happen (see QemuLink). Offsets are relative to base.
class Esp32Module
{
    public:
        Esp32Module( Esp32S3* chip, QString name, uint32_t base, uint32_t size )
        { m_chip = chip; m_name = name; m_base = base; m_size = size; }
        virtual ~Esp32Module(){}

        uint32_t base() { return m_base; }
        uint32_t size() { return m_size; }
        QString  name() { return m_name; }

        virtual void reset() = 0;                  // Register reset values, peripheral idle
        virtual uint32_t read( uint32_t offset ) = 0;
        virtual void write( uint32_t offset, uint32_t value ) = 0;

        // Interrupt-matrix source numbers this block drives (ESP-IDF soc/interrupts.h)
        virtual QList<int> irqSources() { return {}; }

        // The GPIO matrix or IO_MUX changed: take over the pads that now carry this block's
        // signals (Esp32Gpio::outPads / inPad)
        virtual void updateRouting(){}

        // How long (ps) a read of this register is known not to change, unless the guest writes:
        //  -1: until the next simulation event (the default: the value only changes in events)
        //   0: never reuse (reads with side effects, like popping a FIFO)
        //  >0: this long (the block knows the next events don't change it)
        // QemuLink caps it at one quantum. See "Read leases" in simulide_bridge_proto.h.
        virtual int64_t readLease( uint32_t /*offset*/ ) { return -1; }

        // The longest QEMU may run before it next syncs (and sees interrupts), in ns, while this
        // block needs a fast interrupt response (an RMT refill); 0: the quantum will do
        virtual uint64_t syncStepNs() { return 0; }

        // true: reading this register changes others (popping a FIFO changes its count), so
        // QEMU must drop every lease it holds
        virtual bool readHasSideEffects( uint32_t /*offset*/ ) { return false; }

        // true: an 8/16-bit write to this register is passed as is (FIFO data registers).
        // false: the chip merges it into the current 32-bit value first.
        virtual bool byteWritable( uint32_t /*offset*/ ) { return false; }

    protected:
        Esp32S3* m_chip;
        QString  m_name;
        uint32_t m_base;
        uint32_t m_size;
};
