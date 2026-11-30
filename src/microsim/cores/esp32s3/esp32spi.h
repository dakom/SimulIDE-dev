/***************************************************************************
 *   Copyright (C) 2026 by SimulIDE contributors                           *
 *                                                                         *
 ***( see copyright.txt file at root folder )*******************************/

#pragma once

#include <vector>

#include "esp32module.h"
#include "e-element.h"

class Esp32Pin;

// GP-SPI2 (FSPI) and GP-SPI3 in master mode, CPU-controlled (TRM chapter 30 "SPI Controller").
// A transaction is COMMAND, ADDRESS, DUMMY, then MOSI and/or MISO data from/to the 64-byte
// buffer W0..W15, clocked out bit by bit on the pads the GPIO matrix routes the signals to.
// Not modelled: DMA (transfers over 64 bytes), slave mode, dual/quad/octal lines.
class Esp32Spi : public Esp32Module, public eElement
{
    public:
        Esp32Spi( Esp32S3* chip, QString id, int num );   // num: 2 or 3
        ~Esp32Spi();

        void reset() override;
        uint32_t read( uint32_t offset ) override;
        void write( uint32_t offset, uint32_t value ) override;
        QList<int> irqSources() override { return { m_num == 2 ? 21 : 22 }; }  // ETS_SPIn_INTR_SOURCE
        void updateRouting() override;

        void runEvent() override;

    private:
        struct Bit { int8_t out; bool in; };   // out: -1 = MOSI not driven by this bit

        void startTransaction();
        void endTransaction();
        uint8_t bufByte( int i );
        void setBufBit( int i, bool bit );
        void setCs( bool active );
        bool csLevel( int i, bool active );
        void raise( uint32_t bits );
        void updateIrq();

        int m_num;
        uint32_t m_regs[0x100/4];
        uint32_t m_intRaw;
        uint32_t m_intEna;

        bool m_busy;
        std::vector<Bit> m_bits;
        size_t m_bit;
        int  m_inCount;            // MISO bits stored so far
        int  m_half;               // 0: before the leading edge, 1: before the trailing edge
        uint64_t m_halfPs;
        bool m_cpol;
        bool m_cpha;

        Esp32Pin* m_sck;
        Esp32Pin* m_mosi;
        Esp32Pin* m_miso;
        Esp32Pin* m_cs[6];         // CS0..CS5 (SPI3 has CS0..CS2)
        bool m_csActive;           // Asserted now (stays so between transactions with CS_KEEP_ACTIVE)
        bool m_dmaWarned;
};
