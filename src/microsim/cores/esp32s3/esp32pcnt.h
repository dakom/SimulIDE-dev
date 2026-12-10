/***************************************************************************
 *   Copyright (C) 2026 by SimulIDE contributors                           *
 *                                                                         *
 ***( see copyright.txt file at root folder )*******************************/

#pragma once

#include "esp32module.h"
#include "e-element.h"

class Esp32Pcnt;

// One PCNT input signal (a unit's channel signal or control), after the glitch filter.
class Esp32PcntInput : public eElement
{
        friend class Esp32Pcnt;
    public:
        Esp32PcntInput( Esp32Pcnt* pcnt, QString id, int index );

        void runEvent() override;      // The filter's wait is over

    private:
        void sample( bool raw );

        Esp32Pcnt* m_pcnt;
        int  m_index;                  // 0..15: unit*4 + { sig ch0, sig ch1, ctrl ch0, ctrl ch1 }
        bool m_raw;
        bool m_level;                  // Filtered
};

// Pulse Count Controller (TRM chapter 38 "Pulse Count Controller (PCNT)"): 4 units, each with
// 2 channels (an edge signal and a control level), 16-bit signed counters, the glitch filter,
// high/low limits (the counter returns to 0 there), two thresholds and the zero event, which
// set the unit's status and interrupt. ESP-IDF's pcnt driver uses it for quadrature encoders.
// Inputs come through the GPIO matrix; Esp32Gpio tells us when pads change (padsChanged).
class Esp32Pcnt : public Esp32Module
{
        friend class Esp32PcntInput;
    public:
        Esp32Pcnt( Esp32S3* chip, QString id );
        ~Esp32Pcnt();

        static constexpr int kIrqSource = 41;   // ETS_PCNT_INTR_SOURCE
        static constexpr int kSigIn0    = 33;   // PCNT_SIG_CH0_IN0_IDX

        void reset() override;
        uint32_t read( uint32_t offset ) override;
        void write( uint32_t offset, uint32_t value ) override;
        QList<int> irqSources() override { return { kIrqSource }; }
        void updateRouting() override;
        void padsChanged();

    private:
        bool inputLevel( int index );
        void edge( int index, bool level );   // A filtered input changed
        void count( int unit, int delta );
        void updateIrq();

        Esp32PcntInput* m_in[16];
        int m_inPad[16];               // Pad, -1 unrouted, or the matrix constants 0x38/0x3C
        bool m_inInv[16];              // Inverted in the GPIO matrix
        uint32_t m_conf[4][3];
        int16_t  m_cnt[4];
        uint32_t m_status[4];
        uint32_t m_intRaw;
        uint32_t m_intEna;
        uint32_t m_ctrl;
};
