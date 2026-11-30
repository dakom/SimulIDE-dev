/***************************************************************************
 *   Copyright (C) 2026 by SimulIDE contributors                           *
 *                                                                         *
 ***( see copyright.txt file at root folder )*******************************/

#pragma once

#include <deque>

#include "esp32module.h"
#include "usartmodule.h"
#include "e-element.h"

class IoPin;

// UART0/1/2 (TRM chapter 26 "UART Controller"). The FIFOs, interrupts and baud-rate generator
// are modelled here; the bit-level line is SimulIDE's UART engine (UsartModule) on whichever pad
// the GPIO matrix routes UnTXD/UnRXD to. Transmitted bytes also show in the serial monitor.
class Esp32Uart : public Esp32Module, public UsartModule, public eElement
{
    public:
        Esp32Uart( Esp32S3* chip, QString id, int num );
        ~Esp32Uart();

        static constexpr int kFifoLen = 128;

        void reset() override;
        uint32_t read( uint32_t offset ) override;
        void write( uint32_t offset, uint32_t value ) override;
        bool byteWritable( uint32_t offset ) override { return offset == 0; }
        int64_t readLease( uint32_t offset ) override;
        bool readHasSideEffects( uint32_t offset ) override { return offset == 0; }
        QList<int> irqSources() override { return { 27+m_num }; }  // ETS_UARTn_INTR_SOURCE
        void updateRouting() override;

        // UsartModule
        void frameSent( uint8_t data ) override;
        void byteReceived( uint8_t data ) override;

        void runEvent() override;   // RX timeout

    private:
        void applyFormat();
        void startTx();
        void updateIrq();
        uint32_t bitTimePs();

        int m_num;

        uint32_t m_intRaw;
        uint32_t m_intEna;
        uint32_t m_clkDiv;
        uint32_t m_conf0;
        uint32_t m_conf1;
        uint32_t m_clkConf;
        uint32_t m_memConf;
        uint32_t m_regs[0x84/4];   // Everything else: stored as written

        std::deque<uint8_t> m_txFifo;
        std::deque<uint8_t> m_rxFifo;
        bool m_txBusy;
        uint64_t m_txEnd;          // When the frame being sent ends (ps)

        IoPin* m_txPin;            // Pad carrying UnTXD, or the internal dummy
        IoPin* m_dummyTx;          // So the transmitter keeps time when UnTXD goes nowhere
        QByteArray m_traceLine;
        int m_txPad;
        int m_rxPad;
};
