/***************************************************************************
 *   Copyright (C) 2026 by SimulIDE contributors                           *
 *                                                                         *
 ***( see copyright.txt file at root folder )*******************************/

#pragma once

#include "esp32module.h"
#include "transmodule.h"

// USB Serial/JTAG controller, serial part only (TRM chapter 33 "USB Serial/JTAG Controller").
// It's the Nano ESP32's only serial port on real hardware (there's no USB-to-UART chip), so
// modelling it lets one firmware configuration run on the board and here. A USB host is always
// attached: what the firmware writes to EP1 shows in the serial monitor at once.
class Esp32UsbJtag : public Esp32Module, public TransModule
{
    public:
        Esp32UsbJtag( Esp32S3* chip, QString id );
        ~Esp32UsbJtag();

        void reset() override;
        uint32_t read( uint32_t offset ) override;
        void write( uint32_t offset, uint32_t value ) override;
        bool byteWritable( uint32_t offset ) override { return offset == 0; }
        QList<int> irqSources() override { return { 96 }; }   // ETS_USB_SERIAL_JTAG_INTR_SOURCE
        int64_t readLease( uint32_t offset ) override;

    private:
        void updateIrq();
        uint32_t frame();             // USB frame number: the host sends a SOF every 1 ms
        uint32_t intRaw();

        uint32_t m_intRaw;
        uint32_t m_intEna;
        uint32_t m_regs[0x84/4];
        uint32_t m_sofClearedFrame;   // Frame when SOF was last cleared
        QByteArray m_traceLine;
};
