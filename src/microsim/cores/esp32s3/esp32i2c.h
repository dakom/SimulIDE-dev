/***************************************************************************
 *   Copyright (C) 2026 by SimulIDE contributors                           *
 *                                                                         *
 ***( see copyright.txt file at root folder )*******************************/

#pragma once

#include <deque>

#include "esp32module.h"
#include "twimodule.h"

// I2C0/I2C1 in master mode (TRM chapter 27 "I2C Controller"). The firmware loads a command
// list (COMD0..7: RSTART, WRITE, READ, STOP, END) and the TX FIFO, then sets TRANS_START.
// Each command is carried out on the bus by SimulIDE's I2C engine (TwiModule), which reports
// every START, byte and ACK back through setTwiState().
class Esp32I2c : public Esp32Module, public TwiModule
{
    public:
        Esp32I2c( Esp32S3* chip, QString id, int num );
        ~Esp32I2c();

        static constexpr int kFifoLen = 32;

        void reset() override;
        uint32_t read( uint32_t offset ) override;
        void write( uint32_t offset, uint32_t value ) override;
        bool byteWritable( uint32_t offset ) override { return offset == 0x1C; }
        QList<int> irqSources() override { return { 42+m_num }; }   // ETS_I2C_EXTn_INTR_SOURCE
        int64_t readLease( uint32_t offset ) override;
        bool readHasSideEffects( uint32_t offset ) override { return offset == 0x1C; }
        void updateRouting() override;

        void runEvent() override;

    protected:
        void setTwiState( twiState_t state ) override;

    private:
        void advance( twiState_t state );   // Next step of the command list after a bus event
        void applyClock();
        void execCommand();
        void commandDone();
        void nextWrite();
        void nextRead();
        void abort( uint32_t intBits );
        void raise( uint32_t bits );
        void updateIrq();

        int m_num;

        uint32_t m_regs[0x100/4];    // Plain storage for the registers without behaviour
        uint32_t m_comd[8];
        uint32_t m_intRaw;
        uint32_t m_intEna;

        std::deque<uint8_t> m_txFifo;
        std::deque<uint8_t> m_rxFifo;

        bool m_busy;                  // Executing the command list
        int  m_cmd;                   // Current command index
        int  m_bytesLeft;
        bool m_addrNext;              // The next byte written is the address (after RSTART)
        bool m_lastAck;               // RESP_REC: ACK level of the last byte
        bool m_advancePending;        // A bus event to act on at the engine's next clock event
        bool m_clockRunning;          // TwiModule is clocking (from a START until its STOP is out)
        twiState_t m_pendingState;

        int m_sclPad;
        int m_sdaPad;
};
