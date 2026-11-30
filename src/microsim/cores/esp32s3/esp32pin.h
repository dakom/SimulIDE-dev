/***************************************************************************
 *   Copyright (C) 2026 by SimulIDE contributors                           *
 *                                                                         *
 ***( see copyright.txt file at root folder )*******************************/

#pragma once

#include "iopin.h"

// One ESP32-S3 GPIO pad.
// Electrical values: ESP32-S3 Series Datasheet, Table 5-4 "DC Characteristics (3.3 V, 25 °C)".
// Pad configuration (pulls, input enable, drive) comes from IO_MUX; output enable and level from
// the GPIO block, or from a peripheral the GPIO matrix routes to this pad. Everything that changes
// the pad goes through this class, so IO_MUX/GPIO only set fields and call update().
class Esp32Pin : public IoPin
{
    public:
        Esp32Pin( int angle, const QPoint pos, QString id, int gpio, Component* parent );
        ~Esp32Pin();

        static constexpr double kVdd     = 3.3;
        static constexpr double kPullRes = 45e3;  // R_PU / R_PD typical

        int gpio() { return m_gpio; }

        void resetPad();                  // Datasheet reset state of this pad

        // IO_MUX
        void setPullUp( bool pu )         { m_pullUp = pu; }
        void setPullDown( bool pd )       { m_pullDown = pd; }
        void setInputEnable( bool ie )    { m_inputEn = ie; }
        void setDrive( int drv );         // FUN_DRV, 0..3
        // GPIO
        void setOutputEnable( bool oe )   { m_outEn = oe; }
        void setOpenDrain( bool od )      { m_openDrain = od; }
        void setOutLevel( bool level )    { m_outLevel = level; }

        bool outputEnabled() { return m_outEn; }
        bool inputEnabled()  { return m_inputEn; }

        void setOutState( bool high ) override;   // Also traces (SIMULIDE_ESP32_TRACE)

        // Apply all fields above to the electrical model
        void update();

        // Logic level seen by the chip (0 when the input buffer is disabled)
        bool readInput();

        // Set while a peripheral (UART, I2C, ...) drives this pad directly
        void setPeriphOwned( bool o ) { m_periphOwned = o; }
        bool periphOwned() { return m_periphOwned; }

    private:
        int  m_gpio;
        bool m_pullUp;
        bool m_pullDown;
        bool m_inputEn;
        bool m_outEn;
        bool m_openDrain;
        bool m_outLevel;
        bool m_periphOwned;
        int  m_traced;             // Last traced output level, -1: none
};
