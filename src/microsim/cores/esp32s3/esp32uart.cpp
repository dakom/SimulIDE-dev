/***************************************************************************
 *   Copyright (C) 2026 by SimulIDE contributors                           *
 *                                                                         *
 ***( see copyright.txt file at root folder )*******************************/

// ESP32-S3 TRM chapter 26 "UART Controller": register summary (§26.6), FIFOs (§26.4.3),
// baud rate generation (§26.4.2) and interrupts (§26.5).

#include "esp32uart.h"
#include "esp32gpio.h"
#include "esp32pin.h"
#include "esp32s3.h"
#include "usarttx.h"
#include "usartrx.h"
#include "iopin.h"
#include "simulator.h"

enum {
    FIFO = 0x00, INT_RAW = 0x04, INT_ST = 0x08, INT_ENA = 0x0C, INT_CLR = 0x10,
    CLKDIV = 0x14, STATUS = 0x1C, CONF0 = 0x20, CONF1 = 0x24,
    MEM_CONF = 0x60, MEM_TX_STATUS = 0x64, MEM_RX_STATUS = 0x68, FSM_STATUS = 0x6C,
    CLK_CONF = 0x78, DATE = 0x7C, ID = 0x80,
};
enum { // INT_RAW bits
    INT_RXFIFO_FULL = 1<<0, INT_TXFIFO_EMPTY = 1<<1, INT_PARITY_ERR = 1<<2, INT_FRM_ERR = 1<<3,
    INT_RXFIFO_OVF = 1<<4, INT_RXFIFO_TOUT = 1<<8, INT_TX_DONE = 1<<14,
};
// Peripheral signals (TRM Table 6-2): UnTXD out / UnRXD in
static const int kTxSig[3] = { 12, 15, 18 };
static const int kRxSig[3] = { 12, 15, 18 };
static const uint32_t kBase[3] = { 0x60000000, 0x60010000, 0x6002E000 };

Esp32Uart::Esp32Uart( Esp32S3* chip, QString id, int num )
         : Esp32Module( chip, "UART"+QString::number( num ), kBase[num], 0x1000 )
         , UsartModule( nullptr, id+"-uart"+QString::number( num ) )
         , eElement( id+"-uart"+QString::number( num )+"-tout" )
{
    m_num = num;
    m_dummyTx = new IoPin( 0, QPoint( 0, 0 ), id+"-uart"+QString::number( num )+"-txint", 0, chip, output );
    m_dummyTx->setVisible( false );
    m_txPin = m_dummyTx;
    m_txPad = m_rxPad = -1;
    m_sender->setPins( { m_txPin } );
    reset();
}
Esp32Uart::~Esp32Uart()
{
    delete m_dummyTx;
}

void Esp32Uart::reset()
{
    m_intRaw = 0;
    m_intEna = 0;
    m_clkDiv = 0x2B6;
    m_conf0  = 0x1000001C;   // 8 data bits, 1 stop bit, no parity
    m_conf1  = (0x60 << 10) | 0x60;
    m_clkConf = 0x03701000;  // XTAL_CLK, SCLK_DIV_NUM = 1
    m_memConf = (0xA << 17) | (1 << 4) | (1 << 1);
    for( uint32_t& r : m_regs ) r = 0;
    m_txFifo.clear();
    m_rxFifo.clear();
    m_txBusy = false;
    m_rxPad = -1;                // updateRouting() (re)starts the receiver on its pad
    m_receiver->enable( false );
    if( Simulator::self() ) Simulator::self()->cancelEvents( this );
    m_sender->enable( false );
    m_sender->enable( true );    // Idle: line high
    applyFormat();
    updateIrq();
}

uint32_t Esp32Uart::bitTimePs()
{
    return m_baudRate ? (uint32_t)(1e12/m_baudRate) : 0;
}

void Esp32Uart::applyFormat()
{
    // §26.4.2: baud = f_sclk / ((SCLK_DIV_NUM + 1) * (CLKDIV + CLKDIV_FRAG/16))
    static const double sclk[4] = { 80e6, 80e6, 17.5e6, 40e6 };  // SCLK_SEL: 1 APB, 2 RC_FAST, 3 XTAL
    double fsclk = sclk[(m_clkConf >> 20) & 3];
    double divNum = ((m_clkConf >> 12) & 0xFF) + 1;
    double div = (m_clkDiv & 0xFFF) + ((m_clkDiv >> 20) & 0xF)/16.0;
    if( div < 1 ) div = 1;
    int baud = (int)(fsclk/divNum/div + 0.5);
    if( baud < 1 ) baud = 1;
    setBaudRate( baud );

    setDataBits( 5 + ((m_conf0 >> 2) & 3) );
    int stop = (m_conf0 >> 4) & 3;                   // 1: 1 bit, 2: 1.5 bits, 3: 2 bits
    setStopBits( stop >= 2 ? 2 : 1 );
    if( m_conf0 & 2 ) setParity( (m_conf0 & 1) ? parODD : parEVEN );
    else              setParity( parNONE );

    if( m_rxPad >= 0 ){          // The receiver takes the frame format when enabled
        m_receiver->enable( false );
        m_receiver->enable( true );
    }
}

void Esp32Uart::updateRouting()
{
    Esp32Gpio* gpio = m_chip->gpio();

    QList<int> txPads = gpio->outPads( kTxSig[m_num] );
    m_txPad = txPads.isEmpty() ? -1 : txPads.first();
    if( m_txPad >= 0 ){
        Esp32Pin* pad = m_chip->pad( m_txPad );
        pad->setPeriphOwned( true );
        pad->setPinMode( output );
        if( !m_txBusy ) pad->setOutState( true );    // Idle line
        m_txPin = pad;
    }
    else m_txPin = m_dummyTx;
    m_sender->setPins( { m_txPin } );

    int rxPad = gpio->inPad( kRxSig[m_num] );
    if( rxPad != m_rxPad || (m_rxPad >= 0 && !m_receiver->isEnabled()) )
    {
        if( m_rxPad >= 0 ) m_receiver->enable( false );
        m_rxPad = rxPad;
        if( m_rxPad >= 0 ){
            m_receiver->setPins( { m_chip->pad( m_rxPad ) } );
            m_receiver->enable( true );
        }
    }
}

void Esp32Uart::startTx()
{
    if( m_txBusy || m_txFifo.empty() ) return;
    uint8_t data = m_txFifo.front();
    m_txFifo.pop_front();
    m_txBusy = true;
    int bits = 1 + dataBits() + (parity() != parNONE ? 1 : 0) + stopBits();
    m_txEnd = Simulator::self()->circTime() + (uint64_t)bits*bitTimePs();
    sendByte( data );
}

void Esp32Uart::frameSent( uint8_t data )
{
    printOut( data );               // Serial monitor
    esp32TraceLine( m_name, &m_traceLine, data );
    m_txBusy = false;
    if( m_txFifo.empty() ) m_intRaw |= INT_TX_DONE;
    startTx();
    updateIrq();
}

void Esp32Uart::byteReceived( uint8_t data )
{
    m_receiver->getData();          // Keep the engine's own 2-byte FIFO empty
    printIn( data );
    if( m_rxFifo.size() >= kFifoLen ) m_intRaw |= INT_RXFIFO_OVF;
    else                              m_rxFifo.push_back( data );

    if( m_conf1 & (1 << 23) )       // RX_TOUT_EN: timeout after RX_TOUT_THRHD bit times idle
    {
        uint32_t thrhd = (m_memConf >> 17) & 0x3FF;
        Simulator::self()->cancelEvents( this );
        if( thrhd ) Simulator::self()->addEvent( (uint64_t)thrhd*bitTimePs(), this );
    }
    updateIrq();
}

void Esp32Uart::runEvent()          // RX line idle for RX_TOUT_THRHD bit times
{
    if( !m_rxFifo.empty() ) m_intRaw |= INT_RXFIFO_TOUT;
    updateIrq();
}

int64_t Esp32Uart::readLease( uint32_t offset )
{
    if( offset == STATUS && m_txBusy ){     // FIFO counts change when this frame ends
        uint64_t now = Simulator::self()->circTime();
        return m_txEnd > now ? (int64_t)(m_txEnd - now) : 0;
    }
    return -1;
}

void Esp32Uart::updateIrq()
{
    uint32_t rxFull  = m_conf1 & 0x3FF;
    uint32_t txEmpty = (m_conf1 >> 10) & 0x3FF;
    if( m_rxFifo.size() >= rxFull && rxFull ) m_intRaw |= INT_RXFIFO_FULL;
    if( m_txFifo.size() < txEmpty )           m_intRaw |= INT_TXFIFO_EMPTY;
    m_chip->setIrqSource( 27+m_num, (m_intRaw & m_intEna) != 0 );
}

uint32_t Esp32Uart::read( uint32_t offset )
{
    switch( offset )
    {
        case FIFO:{
            if( m_rxFifo.empty() ) return 0;
            uint8_t data = m_rxFifo.front();
            m_rxFifo.pop_front();
            updateIrq();
            return data;
        }
        case INT_RAW: return m_intRaw;
        case INT_ST:  return m_intRaw & m_intEna;
        case INT_ENA: return m_intEna;
        case CLKDIV:  return m_clkDiv;
        case STATUS:{
            bool rxd = m_rxPad >= 0 ? m_chip->pad( m_rxPad )->getInpState() : true;
            bool txd = m_txPin->getOutState();
            return (uint32_t)m_rxFifo.size()
                 | (1u << 13) | (1u << 14)          // DSRN, CTSN: not asserted
                 | (rxd ? 1u << 15 : 0)
                 | ((uint32_t)m_txFifo.size() << 16)
                 | (txd ? 1u << 31 : 0);
        }
        case CONF0:    return m_conf0;
        case CONF1:    return m_conf1;
        case MEM_CONF: return m_memConf;
        case MEM_TX_STATUS: case MEM_RX_STATUS: return 0;
        case FSM_STATUS: return m_txBusy ? (1u << 4) : 0;  // ST_UTX_OUT: 0 = idle
        case CLK_CONF: return m_clkConf;
        case DATE:     return 0x2008270;
        case ID:       return 0x40000500;     // HIGH_SPEED, REG_UPDATE done
    }
    if( offset < sizeof( m_regs ) ) return m_regs[offset/4];
    return 0;
}

void Esp32Uart::write( uint32_t offset, uint32_t value )
{
    switch( offset )
    {
        case FIFO:
            if( m_txFifo.size() < kFifoLen ) m_txFifo.push_back( value & 0xFF );
            m_intRaw &= ~INT_TX_DONE;
            startTx();
            break;
        case INT_RAW: m_intRaw = value; break;
        case INT_ENA: m_intEna = value; break;
        case INT_CLR: m_intRaw &= ~value; break;
        case CLKDIV:  m_clkDiv = value; applyFormat(); break;
        case CONF0:
            m_conf0 = value;
            if( value & (1 << 17) ) m_rxFifo.clear();    // RXFIFO_RST
            if( value & (1 << 18) ) m_txFifo.clear();    // TXFIFO_RST
            applyFormat();
            break;
        case CONF1:    m_conf1 = value; break;
        case MEM_CONF: m_memConf = value; break;
        case CLK_CONF: m_clkConf = value; applyFormat(); break;
        case ID:       break;
        default:
            if( offset < sizeof( m_regs ) ) m_regs[offset/4] = value;
            return;
    }
    updateIrq();
}
