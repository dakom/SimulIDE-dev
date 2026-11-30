/***************************************************************************
 *   Copyright (C) 2026 by SimulIDE contributors                           *
 *                                                                         *
 ***( see copyright.txt file at root folder )*******************************/

// See esp32anai2c.h. Register and slave numbers: ESP-IDF soc/esp32s3/include/soc/regi2c_defs.h,
// regi2c_ulp.h, regi2c_bbpll.h ...

#include <cstring>

#include "esp32anai2c.h"

enum { I2C0_CTRL = 0x00, I2C1_CTRL = 0x04, ANA_CONF0 = 0x40 };

#define WR_CNTL         (1u << 24)
#define BUSY            (1u << 25)
#define BBPLL_CAL_DONE  (1u << 24)      // ANA_CONF0

#define I2C_ULP              0x61       // Also I2C_BOD: one slave
#define ULP_IR_RESETB_REG    0          // Bit 0: 0 resets the o_code calibration, 1 runs it
#define ULP_DONE_REG         3          // O_DONE_FLAG bit 0, BG_O_DONE_FLAG bit 3
#define ULP_DONE_FLAGS       0x09

Esp32AnaI2c::Esp32AnaI2c( Esp32S3* chip )
           : Esp32Module( chip, "I2C_ANA_MST", 0x6000E000, 0x1000 )
{
    reset();
}

void Esp32AnaI2c::reset()
{
    memset( m_regs, 0, sizeof( m_regs ) );
    memset( m_slave, 0, sizeof( m_slave ) );
}

uint8_t Esp32AnaI2c::slaveRead( uint8_t slave, uint8_t addr )
{
    uint8_t value = m_slave[slave][addr];
    if( slave == I2C_ULP && addr == ULP_DONE_REG && (m_slave[I2C_ULP][ULP_IR_RESETB_REG] & 1) )
        value |= ULP_DONE_FLAGS;            // The calibration is out of reset: done
    return value;
}

uint32_t Esp32AnaI2c::read( uint32_t offset )
{
    if( offset >= sizeof( m_regs ) ) return 0;
    uint32_t value = m_regs[offset/4];
    if( offset == ANA_CONF0 ) value |= BBPLL_CAL_DONE;
    return value;
}

void Esp32AnaI2c::write( uint32_t offset, uint32_t value )
{
    if( offset >= sizeof( m_regs ) ) return;
    if( offset == I2C0_CTRL || offset == I2C1_CTRL )   // One transaction, finished at once
    {
        uint8_t slave = value & 0x7F;
        uint8_t addr  = (value >> 8) & 0xFF;
        if( value & WR_CNTL ) m_slave[slave][addr] = (value >> 16) & 0xFF;
        value = (value & ~(BUSY | (0xFFu << 16))) | ((uint32_t)slaveRead( slave, addr ) << 16);
    }
    m_regs[offset/4] = value;
}
