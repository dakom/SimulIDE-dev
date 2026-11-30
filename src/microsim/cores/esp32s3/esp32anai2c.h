/***************************************************************************
 *   Copyright (C) 2026 by SimulIDE contributors                           *
 *                                                                         *
 ***( see copyright.txt file at root folder )*******************************/

#pragma once

#include "esp32module.h"

// The internal "analog I2C" master (I2C_MST, 0x6000_E000) through which the ROM's
// rom_i2c_readReg/writeReg (ESP-IDF's REGI2C_READ/WRITE) reach the analog blocks: BBPLL, the
// bandgap/ULP calibration, the digital and RTC LDOs, the SAR ADC. Neither the TRM nor QEMU
// models it (QEMU reads 0 there), so this is from ESP-IDF's soc/regi2c_*.h and the S2's
// software version of the same protocol (esp_hal_regi2c/esp32s2/regi2c_impl.c):
//   I2Cn_CTRL: SLAVE_ID [7:0], REG_ADDR [15:8], DATA [23:16], WR_CNTL [24], BUSY [25]
// Each slave is a plain 8-bit register file, except the calibration status that firmware
// waits on: the bandgap offset ("o_code") calibration's done flags (I2C_ULP reg 3, set once
// IR_RESETB is high), and BBPLL_CAL_DONE in ANA_CONF0. On the chip they rise a few µs after
// the calibration starts; here at once. Without them ESP-IDF's rtc_init() polled for 10 ms and
// printed "o_code calibration fail" on every boot (its eFuse has no calibration data, so it
// calibrates the o_code itself, as an uncalibrated chip does).
class Esp32AnaI2c : public Esp32Module
{
    public:
        Esp32AnaI2c( Esp32S3* chip );

        void reset() override;
        uint32_t read( uint32_t offset ) override;
        void write( uint32_t offset, uint32_t value ) override;

    private:
        uint8_t slaveRead( uint8_t slave, uint8_t addr );

        uint32_t m_regs[0x100/4];      // I2C0/1_CTRL, ANA_CONF0/1/2 ...
        uint8_t  m_slave[128][256];    // Analog blocks by 7-bit slave id
};
