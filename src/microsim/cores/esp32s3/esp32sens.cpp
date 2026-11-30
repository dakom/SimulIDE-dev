/***************************************************************************
 *   Copyright (C) 2026 by SimulIDE contributors                           *
 *                                                                         *
 ***( see copyright.txt file at root folder )*******************************/

// ESP32-S3 TRM chapter 39, SAR ADC under the RTC controller: SENS_SAR_MEASn_CTRL2 (start, done,
// data, pad select), SENS_SAR_ATTENn, SENS_SAR_READERn_CTRL (data invert). Input ranges:
// Datasheet Table 5-5 (effective 0~850/1100/1600/2900 mV for ATTEN0..3; the full-scale values
// below are the codes' 4095 points).

#include "esp32sens.h"
#include "esp32pin.h"
#include "esp32s3.h"
#include "simulator.h"

enum {
    READER1_CTRL = 0x00, MEAS1_CTRL2 = 0x0C, ATTEN1 = 0x14,
    READER2_CTRL = 0x24, MEAS2_CTRL2 = 0x30, ATTEN2 = 0x38, SLAVE_ADDR1 = 0x40, TSENS_CTRL = 0x50,
};
// TSENS_OUT for ~25 °C with the default range: ESP-IDF converts with 0.4386*out - 20.52*offset - 27.88
static const uint32_t kTsens25C = 121;
static const uint32_t kCtrl2[2]  = { MEAS1_CTRL2, MEAS2_CTRL2 };
static const uint32_t kAtten[2]  = { ATTEN1, ATTEN2 };
static const uint32_t kReader[2] = { READER1_CTRL, READER2_CTRL };
static const int kInvBit[2] = { 28, 29 };
#define DONE   (1u << 16)
#define START  (1u << 17)
#define DATA   0xFFFFu

Esp32Sens::Esp32Sens( Esp32S3* chip, QString id )
         : Esp32Module( chip, "SENS", 0x60008800, 0x400 )
         , eElement( id+"-sens" )
{
    reset();
}
Esp32Sens::~Esp32Sens(){}

void Esp32Sens::reset()
{
    for( uint32_t& r : m_regs ) r = 0;
    for( int u=0; u<2; ++u ){ m_result[u] = 0; m_busy[u] = false; m_doneAt[u] = 0; }
    if( Simulator::self() ) Simulator::self()->cancelEvents( this );
}

void Esp32Sens::start( int unit )   // MEASn_START_SAR rose: sample now, done after kConvPs
{
    static const double fullScale[4] = { 0.950, 1.250, 1.750, 3.100 };  // V at code 4095
    uint32_t ctrl2 = m_regs[kCtrl2[unit]/4];
    uint32_t pads = (ctrl2 >> 19) & 0x3FF;                  // SARn_EN_PAD: one channel bit
    int ch = 0;
    while( ch < 10 && !(pads & (1u << ch)) ) ch++;
    double volt = 0;
    if( ch < 10 ){
        Esp32Pin* pad = m_chip->pad( unit == 0 ? 1+ch : 11+ch );   // ADC1: GPIO1..10, ADC2: GPIO11..20
        if( pad ) volt = pad->getVoltage();
    }
    int atten = (m_regs[kAtten[unit]/4] >> (ch*2)) & 3;
    double code = volt/fullScale[atten]*4095;
    uint32_t raw = code <= 0 ? 0 : code >= 4095 ? 4095 : (uint32_t)(code + 0.5);
    if( (m_regs[kReader[unit]/4] >> kInvBit[unit]) & 1 ) raw = 4095 - raw;   // SARn_DATA_INV
    m_result[unit] = raw;
    m_busy[unit] = true;
    m_doneAt[unit] = Simulator::self()->circTime() + kConvPs;
    Simulator::self()->cancelEvents( this );           // One event serves both units
    uint64_t next = m_doneAt[unit];
    int other = 1-unit;
    if( m_busy[other] && m_doneAt[other] < next ) next = m_doneAt[other];
    Simulator::self()->addEventAt( next, this );
}

void Esp32Sens::runEvent()
{
    uint64_t now = Simulator::self()->circTime();
    uint64_t next = 0;
    for( int u=0; u<2; ++u )
    {
        if( !m_busy[u] ) continue;
        if( m_doneAt[u] > now ){ if( !next || m_doneAt[u] < next ) next = m_doneAt[u]; continue; }
        m_busy[u] = false;
        uint32_t& ctrl2 = m_regs[kCtrl2[u]/4];
        ctrl2 = (ctrl2 & ~DATA) | m_result[u] | DONE;
    }
    if( next ) Simulator::self()->addEventAt( next, this );   // The other unit, still converting
}

uint32_t Esp32Sens::read( uint32_t offset )
{
    if( offset == SLAVE_ADDR1 ) return m_regs[SLAVE_ADDR1/4] & ~(0xFFu << 22);  // MEAS_STATUS: idle
    if( offset == TSENS_CTRL )      // Temperature sensor: always ready, reads about 25 °C
        return (m_regs[TSENS_CTRL/4] & ~0x1FFu) | (1u << 8) | kTsens25C;
    if( offset < sizeof( m_regs ) ) return m_regs[offset/4];
    return 0;
}

void Esp32Sens::write( uint32_t offset, uint32_t value )
{
    if( offset >= sizeof( m_regs ) ) return;
    for( int u=0; u<2; ++u )
    {
        if( offset != kCtrl2[u] ) continue;
        uint32_t old = m_regs[offset/4];
        // DONE and DATA are read only; START: 0 clears DONE, a rising edge starts a conversion
        value = (value & ~(DONE | DATA)) | (old & (DONE | DATA));
        if( !(value & START) ) value &= ~DONE;
        m_regs[offset/4] = value;
        if( (value & START) && !(old & START) ){
            m_regs[offset/4] &= ~DONE;
            start( u );
        }
        return;
    }
    m_regs[offset/4] = value;
}
