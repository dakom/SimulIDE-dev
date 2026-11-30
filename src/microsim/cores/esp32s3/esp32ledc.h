/***************************************************************************
 *   Copyright (C) 2026 by SimulIDE contributors                           *
 *                                                                         *
 ***( see copyright.txt file at root folder )*******************************/

#pragma once

#include "esp32module.h"
#include "e-element.h"

class Esp32Ledc;

// One LEDC PWM channel: it schedules its own output edges.
class Esp32LedcChannel : public eElement
{
        friend class Esp32Ledc;
    public:
        Esp32LedcChannel( Esp32Ledc* ledc, QString id, int num );

        void runEvent() override;

    private:
        void start();                 // (Re)start on the timer's cycle grid
        void stop();
        void beginCycle();
        void setOutput( bool level );

        Esp32Ledc* m_ledc;
        int m_num;

        uint32_t m_conf0;
        uint32_t m_hpoint;
        uint32_t m_duty;              // DUTY register: duty << 4
        uint32_t m_conf1;
        uint32_t m_dutyR;             // Duty in use (DUTY_R)
        uint32_t m_hpointR;           // hpoint in use
        bool m_updatePending;         // PARA_UP: take the new values at the next cycle

        // Fading (CONF1): duty changes by DUTY_SCALE every DUTY_CYCLE periods, DUTY_NUM times
        uint32_t m_fadeNum;
        uint32_t m_fadeCycles;
        uint32_t m_ovfCount;

        enum { idle, rise, fall, cycleEnd } m_next;
        uint64_t m_cycleStart;
        bool m_level;
        QList<int> m_pads;
};

// LED PWM controller (TRM chapter 36 "LED PWM Controller"): 4 timers, 8 channels.
// Simplifications: timer divider/resolution changes apply at once (no LSTIMERx_PARA_UP wait);
// a paused timer holds its outputs and resumes from count 0; TIMERx_OVF is raised only while
// a channel uses that timer.
class Esp32Ledc : public Esp32Module
{
        friend class Esp32LedcChannel;
    public:
        Esp32Ledc( Esp32S3* chip, QString id );
        ~Esp32Ledc();

        static constexpr int kIrqSource = 35;   // ETS_LEDC_INTR_SOURCE

        void reset() override;
        uint32_t read( uint32_t offset ) override;
        void write( uint32_t offset, uint32_t value ) override;
        QList<int> irqSources() override { return { kIrqSource }; }
        void updateRouting() override;
        int64_t readLease( uint32_t offset ) override   // TIMERx_VALUE counts with time
        { return (offset >= 0xA4 && offset < 0xC0 && (offset & 4)) ? 0 : -1; }

    private:
        struct Timer {
            uint32_t conf;
            uint64_t start;           // Time the counter was last 0 (ps)
            bool running;
            double tick;              // Tick and resolution the channels run with
            uint32_t res;
        };
        double   tickPs( int t );     // Counter tick of timer t
        uint32_t timerMax( int t ) { return 1u << (m_timer[t].conf & 0xF); }
        uint64_t periodPs( int t ) { return (uint64_t)(tickPs( t )*timerMax( t ) + 0.5); }
        void timerChanged( int t );
        void raise( uint32_t bits );
        void updateIrq();

        Timer m_timer[4];
        Esp32LedcChannel* m_ch[8];
        uint32_t m_intRaw;
        uint32_t m_intEna;
        uint32_t m_conf;
};
