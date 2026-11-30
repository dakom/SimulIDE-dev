/***************************************************************************
 *   Copyright (C) 2026 by SimulIDE contributors                           *
 *                                                                         *
 ***( see copyright.txt file at root folder )*******************************/

#pragma once

#include "esp32module.h"

// A peripheral neither SimulIDE nor QEMU simulates (RMT, MCPWM, I2S, PCNT, LCD_CAM, USB-OTG,
// the radio). It behaves as before, reads 0 and ignores writes, but the first access in a run
// tells the user which peripheral the firmware tried to use (a warning in the output panel,
// see Esp32S3::warning): firmware waiting on it would otherwise just hang there, with no clue why.
// `quiet` registers are ones every ESP-IDF app touches without using the peripheral (the radio's
// power-down controls, set by rtc_init() at boot): they keep what is written and don't warn.
class Esp32Stub : public Esp32Module
{
    public:
        Esp32Stub( Esp32S3* chip, QString name, QString what, uint32_t base, uint32_t size,
                   QList<uint32_t> quiet = {} );

        void reset() override;
        uint32_t read( uint32_t offset ) override;
        void write( uint32_t offset, uint32_t value ) override;

    private:
        void warn( uint32_t offset );

        QString m_what;
        QList<uint32_t> m_quiet;           // Offsets
        QList<uint32_t> m_quietValue;
};
