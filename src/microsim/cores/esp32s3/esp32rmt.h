/***************************************************************************
 *   Copyright (C) 2026 by SimulIDE contributors                           *
 *                                                                         *
 ***( see copyright.txt file at root folder )*******************************/

#pragma once

#include "esp32module.h"
#include "e-element.h"

class Esp32Rmt;

// One RMT transmit channel: it reads pulse codes from RMT RAM and schedules its own edges.
class Esp32RmtTx : public eElement
{
        friend class Esp32Rmt;
    public:
        Esp32RmtTx( Esp32Rmt* rmt, QString id, int num );

        void runEvent() override;

    private:
        void start();
        void stop( bool idle=true );
        void step();                  // Output the current half symbol, or end
        void endOfData( bool level );
        void setOutput( bool level );
        void idleOutput();
        bool needsFastSync();         // Wrap mode with the refill interrupt: QEMU must answer fast
        int  memStart() { return 48*m_num; }
        int  memEnd();

        Esp32Rmt* m_rmt;
        int m_num;

        uint32_t m_conf0;
        uint32_t m_lim;               // CHn_TX_LIM
        uint32_t m_carrier;           // CHnCARRIER_DUTY
        bool m_running;
        bool m_restart;               // Loop mode: start the data again at the next event
        bool m_delayed;               // Started, waiting for QEMU's sync to send the first code
        bool m_level;
        bool m_wrapped;               // This transmission came round to the start of its RAM
        int  m_rd;                    // Word being sent (index into RMT RAM)
        int  m_half;                  // 0: first half of the word, 1: second
        int  m_apbWr;                 // FIFO (CHnDATA) write pointer
        uint32_t m_sent;              // Words sent since the last threshold event
        uint32_t m_loops;
        QList<int> m_pads;
};

// Remote Control Peripheral (TRM chapter 37 "Remote Control Peripheral (RMT)"): the 4 transmit
// channels, which drive WS2812 strips (ESP-IDF led_strip) and IR. Pulse codes are 32-bit words
// {duration0:15, level0:1, duration1:15, level1:1} in 384 words of RAM, 48 per channel; a zero
// duration ends the data. Wrap mode with the threshold interrupt (ping-pong refill), loop mode
// with its counter, idle level, clock source and dividers are modelled.
// Not modelled (a warning says so): receive channels, carrier modulation, DMA (channel 3).
// While a channel transmits with refills, QEMU syncs every microsecond (syncStepNs), so the refill
// interrupt reaches the firmware in time; a refill that still comes late is reported.
class Esp32Rmt : public Esp32Module
{
        friend class Esp32RmtTx;
    public:
        Esp32Rmt( Esp32S3* chip, QString id );
        ~Esp32Rmt();

        static constexpr int kIrqSource = 40;   // ETS_RMT_INTR_SOURCE
        static constexpr int kSigOut0   = 81;   // RMT_SIG_OUT0_IDX
        static constexpr int kRamWords  = 384;

        void reset() override;
        uint32_t read( uint32_t offset ) override;
        void write( uint32_t offset, uint32_t value ) override;
        QList<int> irqSources() override { return { kIrqSource }; }
        void updateRouting() override;
        uint64_t syncStepNs() override;

    private:
        double tickPs( int ch );
        void raise( uint32_t bits );
        void updateIrq();

        Esp32RmtTx* m_tx[4];
        uint32_t m_ram[kRamWords];
        bool     m_written[kRamWords];   // Written since the transmitter last read it
        uint32_t m_rxConf[8];            // Receive channels: kept, not modelled
        uint32_t m_intRaw;
        uint32_t m_intEna;
        uint32_t m_sysConf;
        uint32_t m_txSim;
};
