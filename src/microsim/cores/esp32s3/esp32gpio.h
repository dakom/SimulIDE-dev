/***************************************************************************
 *   Copyright (C) 2026 by SimulIDE contributors                           *
 *                                                                         *
 ***( see copyright.txt file at root folder )*******************************/

#pragma once

#include <QList>

#include "esp32module.h"
#include "e-element.h"

class Esp32Pin;

// GPIO block (GPIO_*, base 0x6000_4000) and IO_MUX (base 0x6000_9000).
// TRM chapter 6 "IO MUX and GPIO Matrix". The GPIO matrix is modelled as pad routing:
// peripherals ask which pad carries their signal (outPads/inPad) and take that pad over.
class Esp32Gpio : public Esp32Module, public eElement
{
    public:
        Esp32Gpio( Esp32S3* chip, QString id );
        ~Esp32Gpio();

        static constexpr int kPads = 49;          // GPIO0..48 (22..25 don't exist)
        static constexpr int kIrqSource = 16;     // ETS_GPIO_INTR_SOURCE
        static constexpr uint32_t kGpioBase  = 0x60004000;
        static constexpr uint32_t kIoMuxBase = 0x60009000;

        void reset() override;
        uint32_t read( uint32_t offset ) override;
        void write( uint32_t offset, uint32_t value ) override;
        QList<int> irqSources() override { return { kIrqSource }; }

        uint32_t ioMuxRead( uint32_t offset );
        void ioMuxWrite( uint32_t offset, uint32_t value );

        void stamp() override;
        void voltChanged() override;   // Pad input changed: GPIO interrupts

        // Routing, for peripherals: pads whose output is peripheral signal `sig`
        // (GPIO matrix FUNCx_OUT_SEL, or an IO_MUX function), and the pad feeding input signal `sig`.
        QList<int> outPads( int sig );
        int  inPad( int sig );                     // -1: unrouted, or a constant input
        int  inSource( int sig );                  // inPad(), or the constants 0x38 (1) / 0x3C (0)
        bool inInverted( int sig );                // GPIO_FUNCy_IN_INV_SEL

        // Re-route all pads after an IO_MUX or matrix change (called by the chip)
        void releasePads();
        void updatePads();
        void updatePad( int n );

    private:
        bool padIsGpio( int n );         // IO_MUX selects the GPIO matrix for this pad
        int  ioMuxOutSignal( int n );    // Peripheral output signal of the IO_MUX function, or -1
        int  ioMuxInSignal( int n );     // Peripheral input signal of the IO_MUX function, or -1
        void latchStraps();
        void updateIrq();
        uint32_t readIn( int word );

        Esp32Pin* m_pad[kPads];

        uint64_t m_out;
        uint64_t m_enable;
        uint64_t m_status;
        uint32_t m_pinReg[kPads];
        uint32_t m_inSel[256];
        uint64_t m_overWarned;                     // Pads already reported above 3.6 V
        uint32_t m_outSel[kPads];
        uint32_t m_ioMux[kPads];
        uint32_t m_pinCtrl;
        uint32_t m_clockGate;
        uint32_t m_misc[3];        // BT_SELECT, SDIO_SELECT, CPUSDIO (stored only)

        uint32_t m_strap;
        bool     m_strapLatched;
        uint64_t m_lastIn;         // Pad input levels at the last voltChanged()
};

// The IO_MUX register window, handled by Esp32Gpio
class Esp32IoMux : public Esp32Module
{
    public:
        Esp32IoMux( Esp32S3* chip, Esp32Gpio* gpio )
          : Esp32Module( chip, "IO_MUX", Esp32Gpio::kIoMuxBase, 0x1000 ) { m_gpio = gpio; }

        void reset() override {}   // Esp32Gpio::reset() covers IO_MUX
        uint32_t read( uint32_t offset ) override { return m_gpio->ioMuxRead( offset ); }
        void write( uint32_t offset, uint32_t value ) override { m_gpio->ioMuxWrite( offset, value ); }

    private:
        Esp32Gpio* m_gpio;
};
