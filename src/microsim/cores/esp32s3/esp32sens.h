/***************************************************************************
 *   Copyright (C) 2026 by SimulIDE contributors                           *
 *                                                                         *
 ***( see copyright.txt file at root folder )*******************************/

#pragma once

#include "esp32module.h"
#include "e-element.h"

// SAR ADC1/ADC2 one-shot conversions under the RTC controller, in the SENS register block
// (TRM chapter 39 "On-Chip Sensors and Analog Signal Processing"), as ESP-IDF's adc_oneshot
// driver uses them. A conversion samples the pad voltage when MEASn_START_SAR rises and
// reports a 12-bit code after kConvPs: code = V / full_scale(atten) * 4095.
// Not modelled: the digital (DMA, continuous) controller, touch. The temperature sensor is
// always ready and reads about room temperature.
class Esp32Sens : public Esp32Module, public eElement
{
    public:
        Esp32Sens( Esp32S3* chip, QString id );
        ~Esp32Sens();

        static constexpr uint64_t kConvPs = 10000000;   // 10 us per conversion

        void reset() override;
        uint32_t read( uint32_t offset ) override;
        void write( uint32_t offset, uint32_t value ) override;

        void runEvent() override;

    private:
        void start( int unit );
        uint32_t m_regs[0x400/4];
        uint32_t m_result[2];
        bool     m_busy[2];
        uint64_t m_doneAt[2];
};
