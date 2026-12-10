/***************************************************************************
 *   Copyright (C) 2026 by SimulIDE contributors                           *
 *                                                                         *
 ***( see copyright.txt file at root folder )*******************************/

// ESP32-S3 TRM chapter 38 "Pulse Count Controller (PCNT)"; register layout from ESP-IDF
// soc/esp32s3/register/soc/pcnt_struct.h, as used by esp_driver_pcnt and hal/pcnt_ll.h.

#include "esp32pcnt.h"
#include "esp32gpio.h"
#include "esp32pin.h"
#include "esp32s3.h"
#include "simulator.h"

enum {
    U0_CONF0 = 0x00, CONF_STRIDE = 0x0C, U0_CNT = 0x30, INT_RAW = 0x40, INT_ST = 0x44,
    INT_ENA = 0x48, INT_CLR = 0x4C, U0_STATUS = 0x50, CTRL = 0x60, DATE = 0xFC,
};
// CONF0
#define C0_FILTER_THRES(r) ((r) & 0x3FF)
#define C0_FILTER_EN(r)    (((r) >> 10) & 1)
#define C0_ZERO_EN(r)      (((r) >> 11) & 1)
#define C0_H_LIM_EN(r)     (((r) >> 12) & 1)
#define C0_L_LIM_EN(r)     (((r) >> 13) & 1)
#define C0_THRES0_EN(r)    (((r) >> 14) & 1)
#define C0_THRES1_EN(r)    (((r) >> 15) & 1)
#define C0_NEG_MODE(r,c)   (((r) >> (16+8*(c))) & 3)   // Edge actions: 1 increase, 2 decrease,
#define C0_POS_MODE(r,c)   (((r) >> (18+8*(c))) & 3)   // 0/3 hold
#define C0_HCTRL_MODE(r,c) (((r) >> (20+8*(c))) & 3)   // Level actions: 0 keep, 1 invert,
#define C0_LCTRL_MODE(r,c) (((r) >> (22+8*(c))) & 3)   // 2/3 hold
// STATUS: [1:0] zero mode, then the event latches
#define ST_THRES1   (1u << 2)
#define ST_THRES0   (1u << 3)
#define ST_L_LIM    (1u << 4)
#define ST_H_LIM    (1u << 5)
#define ST_ZERO     (1u << 6)
// CTRL
#define CTRL_RST(u)   (1u << (2*(u)))
#define CTRL_PAUSE(u) (1u << (2*(u)+1))

static constexpr double kApbPs = 12500;    // The filter counts APB clock cycles (80 MHz)

// ---------------------------------------------------------------------------

Esp32PcntInput::Esp32PcntInput( Esp32Pcnt* pcnt, QString id, int index )
              : eElement( id+"-pcnt-in"+QString::number( index ) )
{
    m_pcnt = pcnt;
    m_index = index;
    m_raw = m_level = false;
}

void Esp32PcntInput::sample( bool raw )
{
    if( raw == m_raw ) return;
    m_raw = raw;
    uint32_t conf0 = m_pcnt->m_conf[m_index/4][0];
    uint64_t thres = C0_FILTER_EN( conf0 ) ? C0_FILTER_THRES( conf0 ) : 0;
    Simulator::self()->cancelEvents( this );
    if( !thres ){
        if( m_level != raw ){ m_level = raw; m_pcnt->edge( m_index, raw ); }
        return;
    }
    // Glitch filter: a level counts once it has held for the threshold
    if( raw != m_level ) Simulator::self()->addEvent( (uint64_t)(thres*kApbPs), this );
}

void Esp32PcntInput::runEvent()
{
    if( m_raw == m_level ) return;
    m_level = m_raw;
    m_pcnt->edge( m_index, m_level );
}

// ---------------------------------------------------------------------------

Esp32Pcnt::Esp32Pcnt( Esp32S3* chip, QString id )
         : Esp32Module( chip, "PCNT", 0x60017000, 0x1000 )
{
    for( int i=0; i<16; ++i ){ m_in[i] = new Esp32PcntInput( this, id, i ); m_inPad[i] = -1; m_inInv[i] = false; }
    reset();
}
Esp32Pcnt::~Esp32Pcnt()
{
    for( int i=0; i<16; ++i ) delete m_in[i];
}

void Esp32Pcnt::reset()
{
    for( int u=0; u<4; ++u ){
        m_conf[u][0] = 0x3C10;        // Filter on at 16 cycles; zero and limit events on
        m_conf[u][1] = m_conf[u][2] = 0;
        m_cnt[u] = 0;
        m_status[u] = 0;
    }
    m_intRaw = m_intEna = 0;
    m_ctrl = 0x55;                    // Every unit held in reset
    for( Esp32PcntInput* in : m_in ){
        Simulator::self()->cancelEvents( in );
        in->m_raw = in->m_level = false;
    }
    updateIrq();
}

bool Esp32Pcnt::inputLevel( int index )
{
    int pad = m_inPad[index];
    bool level;
    if     ( pad == 0x38 ) level = true;     // GPIO matrix constant inputs
    else if( pad == 0x3C || pad < 0 ) level = false;
    else{
        Esp32Pin* p = m_chip->pad( pad );
        level = p && p->readInput();
    }
    return level != m_inInv[index];          // GPIO_FUNCy_IN_INV_SEL
}

void Esp32Pcnt::updateRouting()
{
    Esp32Gpio* gpio = m_chip->gpio();
    for( int i=0; i<16; ++i ){
        m_inPad[i] = gpio->inSource( kSigIn0 + i );
        m_inInv[i] = gpio->inInverted( kSigIn0 + i );
    }
    padsChanged();
}

void Esp32Pcnt::padsChanged()
{
    for( int i=0; i<16; ++i ) m_in[i]->sample( inputLevel( i ) );
}

void Esp32Pcnt::edge( int index, bool level )
{
    int unit = index/4, kind = index%4;
    if( kind >= 2 ) return;                         // A control input: only its level matters
    int ch = kind;
    uint32_t conf0 = m_conf[unit][0];
    int mode = level ? C0_POS_MODE( conf0, ch ) : C0_NEG_MODE( conf0, ch );
    int delta = (mode == 1) ? 1 : (mode == 2) ? -1 : 0;
    bool ctrl = m_in[unit*4 + 2 + ch]->m_level;
    int lvlMode = ctrl ? C0_HCTRL_MODE( conf0, ch ) : C0_LCTRL_MODE( conf0, ch );
    if     ( lvlMode == 1 ) delta = -delta;
    else if( lvlMode >= 2 ) delta = 0;
    count( unit, delta );
}

void Esp32Pcnt::count( int u, int delta )
{
    if( !delta || (m_ctrl & (CTRL_RST( u ) | CTRL_PAUSE( u ))) ) return;
    uint32_t conf0 = m_conf[u][0];
    int16_t hLim  = (int16_t)(m_conf[u][2] & 0xFFFF);
    int16_t lLim  = (int16_t)(m_conf[u][2] >> 16);
    int16_t thr0  = (int16_t)(m_conf[u][1] & 0xFFFF);
    int16_t thr1  = (int16_t)(m_conf[u][1] >> 16);

    int old = m_cnt[u];
    int cnt = old + delta;
    uint32_t ev = 0;
    if( C0_THRES0_EN( conf0 ) && cnt == thr0 ) ev |= ST_THRES0;
    if( C0_THRES1_EN( conf0 ) && cnt == thr1 ) ev |= ST_THRES1;
    if( hLim > 0 && cnt >= hLim ){ cnt = 0; if( C0_H_LIM_EN( conf0 ) ) ev |= ST_H_LIM; }
    else if( lLim < 0 && cnt <= lLim ){ cnt = 0; if( C0_L_LIM_EN( conf0 ) ) ev |= ST_L_LIM; }
    else if( cnt == 0 && C0_ZERO_EN( conf0 ) ) ev |= ST_ZERO;

    uint32_t zeroMode = m_status[u] & 3;
    if( cnt == 0 && !(ev & (ST_H_LIM | ST_L_LIM)) ) zeroMode = old > 0 ? 0 : 1;   // +N->0, -N->0
    else if( old < 0 && cnt > 0 ) zeroMode = 2;
    else if( old > 0 && cnt < 0 ) zeroMode = 3;
    m_cnt[u] = (int16_t)cnt;
    if( ev ){
        m_status[u] = zeroMode | ev;
        m_intRaw |= 1u << u;
        updateIrq();
    }
    else m_status[u] = (m_status[u] & ~3u) | zeroMode;
}

void Esp32Pcnt::updateIrq()
{
    m_chip->setIrqSource( kIrqSource, (m_intRaw & m_intEna) != 0 );
}

uint32_t Esp32Pcnt::read( uint32_t offset )
{
    if( offset < U0_CNT ) return m_conf[offset/CONF_STRIDE][(offset%CONF_STRIDE)/4];
    if( offset < INT_RAW ) return (uint16_t)m_cnt[(offset-U0_CNT)/4];
    if( offset >= U0_STATUS && offset < CTRL ) return m_status[(offset-U0_STATUS)/4];
    switch( offset )
    {
        case INT_RAW: return m_intRaw;
        case INT_ST:  return m_intRaw & m_intEna;
        case INT_ENA: return m_intEna;
        case CTRL:    return m_ctrl;
        case DATE:    return 0x19072601;
    }
    return 0;
}

void Esp32Pcnt::write( uint32_t offset, uint32_t value )
{
    if( offset < U0_CNT ){ m_conf[offset/CONF_STRIDE][(offset%CONF_STRIDE)/4] = value; return; }
    switch( offset )
    {
        case INT_ENA: m_intEna = value & 0xF; updateIrq(); break;
        case INT_CLR: m_intRaw &= ~value; updateIrq(); break;
        case CTRL:
            m_ctrl = value;
            for( int u=0; u<4; ++u ) if( value & CTRL_RST( u ) ) m_cnt[u] = 0;
            break;
    }
}
