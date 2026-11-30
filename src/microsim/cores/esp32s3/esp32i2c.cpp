/***************************************************************************
 *   Copyright (C) 2026 by SimulIDE contributors                           *
 *                                                                         *
 ***( see copyright.txt file at root folder )*******************************/

// ESP32-S3 TRM chapter 27 "I2C Controller": master command list (§27.4.6), FIFOs (§27.4.4),
// SCL clock (§27.4.8), interrupts (§27.6) and register summary (§27.7).

#include "esp32i2c.h"
#include "esp32gpio.h"
#include "esp32pin.h"
#include "esp32s3.h"
#include "iopin.h"
#include "simulator.h"
#include <QDebug>

enum {
    SCL_LOW_PERIOD = 0x00, CTR = 0x04, SR = 0x08, FIFO_ST = 0x14, FIFO_CONF = 0x18, DATA = 0x1C,
    INT_RAW = 0x20, INT_CLR = 0x24, INT_ENA = 0x28, INT_STATUS = 0x2C,
    SCL_HIGH_PERIOD = 0x38, CLK_CONF = 0x54, COMD0 = 0x58, SCL_SP_CONF = 0x80, DATE = 0xF8,
    TXFIFO_MEM = 0x100, RXFIFO_MEM = 0x180,
};
// CTR
#define CTR_TRANS_START  (1u << 5)
#define CTR_FSM_RST      (1u << 10)
#define CTR_CONF_UPGATE  (1u << 11)
// FIFO_CONF
#define FIFO_RX_WM(r)    ((r) & 0x1F)
#define FIFO_TX_WM(r)    (((r) >> 5) & 0x1F)
#define FIFO_RX_RST      (1u << 12)
#define FIFO_TX_RST      (1u << 13)
// COMDn
#define CMD_BYTES(c)     ((c) & 0xFF)
#define CMD_ACK_CHECK(c) (((c) >> 8) & 1)
#define CMD_ACK_EXP(c)   (((c) >> 9) & 1)
#define CMD_ACK_VAL(c)   (((c) >> 10) & 1)
#define CMD_OP(c)        (((c) >> 11) & 7)
#define CMD_DONE         (1u << 31)
enum { OP_WRITE = 1, OP_STOP = 2, OP_READ = 3, OP_END = 4, OP_RSTART = 6 };
// INT bits
enum {
    INT_RXFIFO_WM = 1<<0, INT_TXFIFO_WM = 1<<1, INT_RXFIFO_OVF = 1<<2, INT_END_DETECT = 1<<3,
    INT_BYTE_DONE = 1<<4, INT_TRANS_COMPLETE = 1<<7, INT_TRANS_START = 1<<9, INT_NACK = 1<<10,
    INT_TXFIFO_OVF = 1<<11, INT_RXFIFO_UDF = 1<<12,
};
// Peripheral signals (TRM Table 6-2): I2CEXTn_SCL / SDA, in and out
static const int kSclSig[2] = { 89, 91 };
static const int kSdaSig[2] = { 90, 92 };
static const uint32_t kBase[2] = { 0x60013000, 0x60027000 };

Esp32I2c::Esp32I2c( Esp32S3* chip, QString id, int num )
        : Esp32Module( chip, "I2C"+QString::number( num ), kBase[num], 0x1000 )
        , TwiModule( id+"-i2c"+QString::number( num ) )
{
    m_num = num;
    m_sclPad = m_sdaPad = -1;
    reset();
}
Esp32I2c::~Esp32I2c(){}

void Esp32I2c::reset()
{
    for( uint32_t& r : m_regs ) r = 0;
    for( uint32_t& c : m_comd ) c = 0;
    m_regs[SCL_LOW_PERIOD/4]  = 0;
    m_regs[CTR/4]             = 0x20B;   // TRM reset: SDA/SCL force out, clk_en, ...
    m_regs[FIFO_CONF/4]       = 0x408B;  // RX WM 0xB, TX WM 0x4, FIFO_PRT_EN
    m_regs[CLK_CONF/4]        = 0x200000;
    m_intRaw = m_intEna = 0;
    m_txFifo.clear();
    m_rxFifo.clear();
    m_busy = false;
    m_cmd = 0;
    m_bytesLeft = 0;
    m_addrNext = false;
    m_lastAck = false;
    m_advancePending = false;
    m_clockRunning = false;
    if( Simulator::self() ) Simulator::self()->cancelEvents( this );
    if( m_scl && m_sda ) setMode( TWI_MASTER );
    applyClock();
    updateIrq();
}

void Esp32I2c::applyClock()   // §27.4.8: SCL period = LOW + HIGH + WAIT_HIGH cycles of I2C_SCLK
{
    uint32_t clkConf = m_regs[CLK_CONF/4];
    double fsclk = ((clkConf >> 20) & 1) ? 17.5e6 : 40e6;      // SCLK_SEL: RC_FAST or XTAL
    double div = (clkConf & 0xFF) + 1;                          // SCLK_DIV_NUM
    uint32_t low  = (m_regs[SCL_LOW_PERIOD/4] & 0x1FF) + 1;
    uint32_t high = m_regs[SCL_HIGH_PERIOD/4] & 0x1FF;
    uint32_t wait = (m_regs[SCL_HIGH_PERIOD/4] >> 9) & 0x7F;
    uint32_t cycles = low + high + wait;
    if( cycles < 4 ) cycles = 400;                             // Not configured yet: 100 kHz
    setFreqKHz( fsclk/div/cycles/1e3 );
}

void Esp32I2c::updateRouting()
{
    Esp32Gpio* gpio = m_chip->gpio();
    QList<int> scl = gpio->outPads( kSclSig[m_num] );
    QList<int> sda = gpio->outPads( kSdaSig[m_num] );
    m_sclPad = scl.isEmpty() ? -1 : scl.first();
    m_sdaPad = sda.isEmpty() ? -1 : sda.first();

    if( m_sclPad < 0 || m_sdaPad < 0 )
    {
        if( m_scl && m_sda ) setMode( TWI_OFF );
        m_scl = m_sda = nullptr;
        m_clkPin = nullptr;
        return;
    }
    Esp32Pin* sclPin = m_chip->pad( m_sclPad );
    Esp32Pin* sdaPin = m_chip->pad( m_sdaPad );
    for( Esp32Pin* pad : { sclPin, sdaPin } )
    {
        bool isNew = pad != m_scl && pad != m_sda;  // Pads in use keep their level mid-byte
        pad->setPeriphOwned( true );
        pad->setPinMode( openCo );         // I2C is open drain
        if( isNew ) pad->setOutState( true );  // Released
    }
    if( m_scl != sclPin || m_sda != sdaPin || m_mode != TWI_MASTER )
    {
        setPins( sclPin, sdaPin );
        setMode( TWI_MASTER );
    }
}

// ---------------------------------------------------------------------------
// Command list

void Esp32I2c::execCommand()
{
    while( m_busy )
    {
        if( m_cmd >= 8 ){ m_busy = false; return; }   // Ran off the list without STOP/END
        uint32_t c = m_comd[m_cmd];
        switch( CMD_OP( c ) )
        {
            case OP_RSTART:
                m_addrNext = true;
                m_clockRunning = true;
                masterStart();              // Done in setTwiState( TWI_(REP_)START )
                return;
            case OP_WRITE:
                m_bytesLeft = CMD_BYTES( c );
                nextWrite();
                return;
            case OP_READ:
                m_bytesLeft = CMD_BYTES( c );
                nextRead();
                return;
            case OP_STOP:
                if( !m_clockRunning ){      // Bus already idle (STOP sent after a NACK): done
                    commandDone();
                    return;
                }
                masterStop();               // Done in setTwiState( TWI_NO_STATE )
                return;
            case OP_END:                    // Pause: the firmware refills and restarts
                m_comd[m_cmd] |= CMD_DONE;
                m_busy = false;
                raise( INT_END_DETECT );
                return;
            default:                        // Unknown op: skip it
                m_comd[m_cmd] |= CMD_DONE;
                m_cmd++;
        }
    }
}

void Esp32I2c::commandDone()
{
    uint32_t op = CMD_OP( m_comd[m_cmd] );
    m_comd[m_cmd] |= CMD_DONE;
    m_cmd++;
    if( op == OP_STOP ){
        m_busy = false;
        raise( INT_TRANS_COMPLETE );
        return;
    }
    execCommand();
}

void Esp32I2c::nextWrite()
{
    if( m_bytesLeft <= 0 ){ commandDone(); return; }
    uint8_t byte = 0;
    if( m_txFifo.empty() ) raise( 1<<6 );      // MST_TXFIFO_UDF
    else { byte = m_txFifo.front(); m_txFifo.pop_front(); }
    bool isAddr = m_addrNext;
    m_addrNext = false;
    masterWrite( byte, isAddr, (byte & 1) == 0 );
    updateIrq();
}

void Esp32I2c::nextRead()
{
    if( m_bytesLeft <= 0 ){ commandDone(); return; }
    masterRead( CMD_ACK_VAL( m_comd[m_cmd] ) == 0 );   // ACK_VALUE 0: ACK, 1: NACK
}

void Esp32I2c::abort( uint32_t intBits )
{
    m_busy = false;
    raise( intBits );
    masterStop();                               // Release the bus
}

// TwiModule reports each bus event here, then sets its own state (to idle) right after, so the
// next step can't start from inside this call: it runs at the engine's next clock event
// (runEvent), which TwiModule always schedules, except after a STOP.
void Esp32I2c::setTwiState( twiState_t state )
{
    TwiModule::setTwiState( state );
    if( esp32Trace() )
        qDebug().noquote() << "ESP32" << QString::number( Simulator::self()->circTime()/1e9, 'f', 6 ) << "ms"
                           << m_name << "state" << QString::number( state, 16 ) << "cmd" << m_cmd;
    if( state == TWI_NO_STATE ) m_clockRunning = false;
    if( !m_busy ) return;
    if( state == TWI_NO_STATE ){ advance( state ); return; }   // STOP sent: the clock stops
    m_pendingState = state;
    m_advancePending = true;
}

void Esp32I2c::runEvent()
{
    if( m_advancePending ){
        m_advancePending = false;
        advance( m_pendingState );
        // A START or READ just restarted the engine's clock (and scheduled its event): don't
        // step it twice at this instant
        if( eventTime != 0 ) return;
    }
    TwiModule::runEvent();
}

void Esp32I2c::advance( twiState_t state )
{
    if( !m_busy ) return;
    uint32_t c = m_comd[m_cmd];

    switch( state )
    {
        case TWI_START: case TWI_REP_START:
            if( CMD_OP( c ) == OP_RSTART ) commandDone();
            break;
        case TWI_MTX_ADR_ACK:  case TWI_MTX_ADR_NACK:
        case TWI_MRX_ADR_ACK:  case TWI_MRX_ADR_NACK:
        case TWI_MTX_DATA_ACK: case TWI_MTX_DATA_NACK:
        {
            bool nack = state == TWI_MTX_ADR_NACK || state == TWI_MRX_ADR_NACK || state == TWI_MTX_DATA_NACK;
            m_lastAck = nack;
            raise( INT_BYTE_DONE );
            if( CMD_ACK_CHECK( c ) && (uint32_t)nack != CMD_ACK_EXP( c ) ){ abort( INT_NACK ); return; }
            m_bytesLeft--;
            nextWrite();
        } break;
        case TWI_MRX_DATA_ACK: case TWI_MRX_DATA_NACK:
            if( m_rxFifo.size() < kFifoLen ) m_rxFifo.push_back( m_rxReg );
            else raise( INT_RXFIFO_OVF );
            raise( INT_BYTE_DONE );
            m_bytesLeft--;
            nextRead();
            break;
        case TWI_NO_STATE:                      // STOP condition sent
            if( CMD_OP( c ) == OP_STOP ) commandDone();
            break;
        default: break;
    }
    updateIrq();
}

// ---------------------------------------------------------------------------

void Esp32I2c::raise( uint32_t bits )
{
    m_intRaw |= bits;
    updateIrq();
}

void Esp32I2c::updateIrq()
{
    uint32_t fifoConf = m_regs[FIFO_CONF/4];
    if( m_rxFifo.size() >= FIFO_RX_WM( fifoConf ) && FIFO_RX_WM( fifoConf ) ) m_intRaw |= INT_RXFIFO_WM;
    if( m_txFifo.size() <= FIFO_TX_WM( fifoConf ) ) m_intRaw |= INT_TXFIFO_WM;
    m_chip->setIrqSource( 42+m_num, (m_intRaw & m_intEna) != 0 );
}

int64_t Esp32I2c::readLease( uint32_t offset )
{
    if( offset == DATA ) return 0;                 // Reading pops the RX FIFO
    return -1;
}

uint32_t Esp32I2c::read( uint32_t offset )
{
    switch( offset )
    {
        case SR:
            return (m_lastAck ? 1u : 0)                       // RESP_REC
                 | ((m_busy || m_clockRunning) ? 1u << 4 : 0) // BUS_BUSY: until the STOP is out
                 | ((uint32_t)m_rxFifo.size() << 8)           // RXFIFO_CNT
                 | ((uint32_t)m_txFifo.size() << 18);         // TXFIFO_CNT
        case DATA:{
            if( m_rxFifo.empty() ){ raise( INT_RXFIFO_UDF ); return 0; }
            uint8_t b = m_rxFifo.front();
            m_rxFifo.pop_front();
            updateIrq();
            return b;
        }
        case INT_RAW:    return m_intRaw;
        case INT_ENA:    return m_intEna;
        case INT_STATUS: return m_intRaw & m_intEna;
        case DATE:       return 0x20070201;
        case CTR:        return m_regs[CTR/4] & ~(CTR_TRANS_START | CTR_FSM_RST | CTR_CONF_UPGATE);
        case SCL_SP_CONF: return m_regs[SCL_SP_CONF/4] & ~1u;  // SCL_RST_SLV_EN: done at once
    }
    if( offset >= COMD0 && offset < COMD0+32 ) return m_comd[(offset-COMD0)/4];
    if( offset >= TXFIFO_MEM && offset < TXFIFO_MEM+0x80 ){
        size_t i = (offset-TXFIFO_MEM)/4;
        return i < m_txFifo.size() ? m_txFifo[i] : 0;
    }
    if( offset >= RXFIFO_MEM && offset < RXFIFO_MEM+0x80 ){
        size_t i = (offset-RXFIFO_MEM)/4;
        return i < m_rxFifo.size() ? m_rxFifo[i] : 0;
    }
    if( offset < sizeof( m_regs ) ) return m_regs[offset/4];
    return 0;
}

void Esp32I2c::write( uint32_t offset, uint32_t value )
{
    switch( offset )
    {
        case DATA:
            if( m_txFifo.size() < kFifoLen ) m_txFifo.push_back( value & 0xFF );
            else m_intRaw |= INT_TXFIFO_OVF;
            break;
        case INT_CLR: m_intRaw &= ~value; break;
        case INT_ENA: m_intEna = value; break;
        case FIFO_CONF:
            m_regs[FIFO_CONF/4] = value;
            if( value & FIFO_RX_RST ) m_rxFifo.clear();
            if( value & FIFO_TX_RST ) m_txFifo.clear();
            break;
        case CTR:
            m_regs[CTR/4] = value & ~(CTR_TRANS_START | CTR_FSM_RST | CTR_CONF_UPGATE);
            if( value & CTR_CONF_UPGATE ) applyClock();
            if( value & CTR_FSM_RST ){              // Stop whatever the controller was doing
                m_busy = false;
                m_advancePending = false;
                m_clockRunning = false;
                if( m_scl && m_sda ) setMode( TWI_MASTER );
            }
            if( value & CTR_TRANS_START )
            {
                if( !m_scl || !m_sda ) { raise( INT_NACK ); break; }  // No pins: nobody answers
                if( !m_busy ){                      // A fresh list, or resume after END
                    if( m_cmd >= 8 || CMD_OP( m_comd[m_cmd] ) != OP_END ) m_cmd = 0;
                    else m_cmd = 0;                 // After END the list restarts at COMD0
                    m_busy = true;
                    raise( INT_TRANS_START );
                    execCommand();
                }
            }
            break;
        default:
            if( offset >= COMD0 && offset < COMD0+32 ){ m_comd[(offset-COMD0)/4] = value; break; }
            if( offset >= TXFIFO_MEM && offset < TXFIFO_MEM+0x80 ) break;   // Non-FIFO mode: unused by ESP-IDF masters
            if( offset < sizeof( m_regs ) ) m_regs[offset/4] = value;
            return;
    }
    updateIrq();
}
