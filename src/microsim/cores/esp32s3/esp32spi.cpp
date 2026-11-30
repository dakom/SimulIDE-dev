/***************************************************************************
 *   Copyright (C) 2026 by SimulIDE contributors                           *
 *                                                                         *
 ***( see copyright.txt file at root folder )*******************************/

// ESP32-S3 TRM chapter 30 "SPI Controller (SPI)", GP-SPI master: transaction phases (§30.5.8),
// clock (§30.7), CPU-controlled data buffer W0..W15 (§30.5.3), register summary (§30.9).

#include "esp32spi.h"
#include "esp32gpio.h"
#include "esp32pin.h"
#include "esp32s3.h"
#include "simulator.h"
#include <QDebug>
#include "circuitwidget.h"
#include "utils.h"

enum {
    CMD = 0x00, ADDR = 0x04, CTRL = 0x08, CLOCK = 0x0C, USER = 0x10, USER1 = 0x14, USER2 = 0x18,
    MS_DLEN = 0x1C, MISC = 0x20, DMA_INT_ENA = 0x34, DMA_INT_CLR = 0x38, DMA_INT_RAW = 0x3C,
    DMA_INT_ST = 0x40, DMA_INT_SET = 0x44, W0 = 0x98, W15 = 0xD4, CLK_GATE = 0xE8, DATE = 0xF0,
};
#define CMD_UPDATE   (1u << 23)
#define CMD_USR      (1u << 24)
#define INT_TRANS_DONE (1u << 12)
#define REG(o)       m_regs[(o)/4]
#define BIT(r,n)     (((r) >> (n)) & 1)

// Peripheral signals (TRM Table 6-2): CLK, Q (MISO), D (MOSI), CS0..CS5 (-1: none)
static const int kSigClk[2]  = { 101, 66 };
static const int kSigQ[2]    = { 102, 67 };
static const int kSigD[2]    = { 103, 68 };
static const int kSigCs[2][6] = { { 110, 111, 112, 113, 114, 115 }, { 71, 72, 127, -1, -1, -1 } };

Esp32Spi::Esp32Spi( Esp32S3* chip, QString id, int num )
        : Esp32Module( chip, "SPI"+QString::number( num ), num == 2 ? 0x60024000 : 0x60025000, 0x1000 )
        , eElement( id+"-spi"+QString::number( num ) )
{
    m_num = num;
    m_sck = m_mosi = m_miso = nullptr;
    for( Esp32Pin*& cs : m_cs ) cs = nullptr;
    reset();
}
Esp32Spi::~Esp32Spi(){}

void Esp32Spi::reset()
{
    for( uint32_t& r : m_regs ) r = 0;
    REG( CLOCK ) = 0x80003043;   // CLK_EQU_SYSCLK, CLKCNT_N 3, H 1, L 3
    REG( USER )  = 0x800000C0;   // USR_COMMAND, CS_SETUP, CS_HOLD
    REG( USER1 ) = 0xB8410000;
    REG( USER2 ) = 0x70000000;   // 8-bit command
    REG( MISC )  = 0x0000003E;   // CS1..CS5 disabled
    m_intRaw = m_intEna = 0;
    m_busy = false;
    m_csActive = false;
    m_dmaWarned = false;
    m_sck = m_mosi = m_miso = nullptr;        // Re-claimed with idle levels by updateRouting()
    for( Esp32Pin*& cs : m_cs ) cs = nullptr;
    m_bits.clear();
    if( Simulator::self() ) Simulator::self()->cancelEvents( this );
    updateIrq();
}

// CS line i's level: MISC.CSi_DIS keeps it inactive, MASTER_CS_POL bit i makes it active high
bool Esp32Spi::csLevel( int i, bool active )
{
    uint32_t misc = REG( MISC );
    if( (misc >> i) & 1 ) active = false;
    bool activeHigh = (misc >> (7+i)) & 1;
    return active == activeHigh;
}

void Esp32Spi::updateRouting()
{
    Esp32Gpio* gpio = m_chip->gpio();
    int h = m_num - 2;
    // Take over the pads; set a level only on pads that are new to us, so a routing change
    // elsewhere (another pin's gpio_config) doesn't glitch a transfer in progress
    auto claim = [&]( int sig, Esp32Pin* old, bool level ) -> Esp32Pin* {
        if( sig < 0 ) return nullptr;
        QList<int> pads = gpio->outPads( sig );
        if( pads.isEmpty() ) return nullptr;
        Esp32Pin* pad = m_chip->pad( pads.first() );
        pad->setPeriphOwned( true );
        pad->setPinMode( output );
        if( pad != old ) pad->setOutState( level );
        return pad;
    };
    m_sck  = claim( kSigClk[h], m_sck, BIT( REG( MISC ), 29 ) );   // Idle: CK_IDLE_EDGE
    m_mosi = claim( kSigD[h], m_mosi, false );
    for( int i=0; i<6; ++i ) m_cs[i] = claim( kSigCs[h][i], m_cs[i], csLevel( i, m_csActive ) );
    int q = gpio->inPad( kSigQ[h] );
    m_miso = q >= 0 ? m_chip->pad( q ) : nullptr;
}

uint8_t Esp32Spi::bufByte( int i )
{
    return (uint8_t)(m_regs[(W0 + (i & ~3))/4] >> ((i & 3)*8));
}

void Esp32Spi::setBufBit( int i, bool bit )   // i-th received data bit, in buffer bit order
{
    bool lsbFirst = BIT( REG( CTRL ), 23 );     // RD_BIT_ORDER
    int byte = i/8;
    int pos = lsbFirst ? i%8 : 7 - i%8;
    uint32_t& w = m_regs[(W0 + (byte & ~3))/4];
    uint32_t mask = 1u << ((byte & 3)*8 + pos);
    if( bit ) w |= mask; else w &= ~mask;
}

void Esp32Spi::setCs( bool active )
{
    m_csActive = active;
    for( int i=0; i<6; ++i ) if( m_cs[i] ) m_cs[i]->setOutState( csLevel( i, active ) );
}

void Esp32Spi::startTransaction()
{
    uint32_t user = REG( USER );
    bool lsbFirst = BIT( REG( CTRL ), 25 );     // WR_BIT_ORDER
    m_bits.clear();

    if( BIT( user, 31 ) ){                      // COMMAND: USER2 value, byte 0 first
        int n = ((REG( USER2 ) >> 28) & 0xF) + 1;
        uint32_t v = REG( USER2 ) & 0xFFFF;
        for( int i=0; i<n; ++i ){
            int pos = (i/8)*8 + (lsbFirst ? i%8 : 7 - i%8);
            m_bits.push_back( { (int8_t)((v >> pos) & 1), false } );
        }
    }
    if( BIT( user, 30 ) ){                      // ADDRESS: from bit 31 down
        int n = ((REG( USER1 ) >> 27) & 0x1F) + 1;
        uint32_t v = REG( ADDR );
        for( int i=0; i<n; ++i ){   // LSB first: bytes from the top (bits 24..31, then 16..23, ...)
            int pos = lsbFirst ? (3 - i/8)*8 + i%8 : 31 - i;
            m_bits.push_back( { (int8_t)((v >> pos) & 1), false } );
        }
    }
    if( BIT( user, 29 ) ){                      // DUMMY cycles
        int n = (REG( USER1 ) & 0xFF) + 1;
        for( int i=0; i<n; ++i ) m_bits.push_back( { -1, false } );
    }
    if( (REG( 0x30 ) & (3u << 27)) && !m_dmaWarned ){   // DMA_CONF: DMA_RX_ENA / DMA_TX_ENA
        m_dmaWarned = true;
        QString msg = m_name+": SPI with DMA is not simulated, so this transfer is wrong.\n"
                      "Use SPI_DMA_DISABLED in spi_bus_initialize() (transfers up to 64 bytes).";
        esp32Message( m_chip->idLabel(), msg );
    }
    int dataBits = (REG( MS_DLEN ) & 0x3FFFF) + 1;
    if( dataBits > 512 ) dataBits = 512;        // The buffer: no DMA here
    bool mosi = BIT( user, 27 ), miso = BIT( user, 28 ), fullDuplex = BIT( user, 0 );
    auto dataOut = [&]( int i ) -> int8_t {
        int pos = lsbFirst ? i%8 : 7 - i%8;
        return (int8_t)((bufByte( i/8 ) >> pos) & 1);
    };
    if( fullDuplex ){
        if( mosi || miso )
            for( int i=0; i<dataBits; ++i ) m_bits.push_back( { mosi ? dataOut( i ) : (int8_t)-1, miso } );
    }else{
        if( mosi ) for( int i=0; i<dataBits; ++i ) m_bits.push_back( { dataOut( i ), false } );
        if( miso ) for( int i=0; i<dataBits; ++i ) m_bits.push_back( { -1, true } );
    }

    // SPI clock: f_src / ((CLKDIV_PRE+1) * (CLKCNT_N+1)), or f_src (CLK_EQU_SYSCLK)
    uint32_t clk = REG( CLOCK );
    double fsrc = BIT( REG( CLK_GATE ), 2 ) ? 80e6 : 40e6;   // MST_CLK_SEL: PLL_F80M or XTAL
    double f = BIT( clk, 31 ) ? fsrc : fsrc/((((clk >> 18) & 0xF)+1)*(((clk >> 12) & 0x3F)+1));
    m_halfPs = (uint64_t)(1e12/f/2 + 0.5);
    if( m_halfPs == 0 ) m_halfPs = 1;

    m_cpol = BIT( REG( MISC ), 29 );                     // CK_IDLE_EDGE
    m_cpha = m_cpol != (bool)BIT( user, 9 );             // CK_OUT_EDGE (ESP-IDF spi_ll_master_set_mode)
    m_bit = 0;
    m_inCount = 0;
    m_busy = true;

    if( m_bits.empty() ){ endTransaction(); return; }
    if( m_sck ) m_sck->setOutState( m_cpol );
    setCs( true );
    if( !m_cpha && m_mosi && m_bits[0].out >= 0 ) m_mosi->setOutState( m_bits[0].out );
    m_half = 0;
    Simulator::self()->addEvent( m_halfPs, this );       // CS setup: half a clock
}

void Esp32Spi::runEvent()
{
    if( !m_busy ) return;
    if( m_bit >= m_bits.size() ){ endTransaction(); return; }   // CS hold done
    Bit& b = m_bits[m_bit];

    if( m_half == 0 )                                  // Leading edge
    {
        if( m_sck ) m_sck->setOutState( !m_cpol );
        if( m_cpha ){ if( m_mosi && b.out >= 0 ) m_mosi->setOutState( b.out ); }
        else if( b.in ) setBufBit( m_inCount++, m_miso && m_miso->getInpState() );
        m_half = 1;
    }else{                                             // Trailing edge
        if( m_sck ) m_sck->setOutState( m_cpol );
        if( m_cpha && b.in ) setBufBit( m_inCount++, m_miso && m_miso->getInpState() );
        m_bit++;
        if( !m_cpha && m_bit < m_bits.size() && m_mosi && m_bits[m_bit].out >= 0 )
            m_mosi->setOutState( m_bits[m_bit].out );
        m_half = 0;
    }
    Simulator::self()->addEvent( m_halfPs, this );
}

void Esp32Spi::endTransaction()
{
    m_busy = false;
    if( !BIT( REG( MISC ), 30 ) ) setCs( false );     // CS_KEEP_ACTIVE
    raise( INT_TRANS_DONE );
}

void Esp32Spi::raise( uint32_t bits )
{
    m_intRaw |= bits;
    updateIrq();
}

void Esp32Spi::updateIrq()
{
    m_chip->setIrqSource( m_num == 2 ? 21 : 22, (m_intRaw & m_intEna) != 0 );
}

uint32_t Esp32Spi::read( uint32_t offset )
{
    switch( offset )
    {
        case CMD:        return (REG( CMD ) & ~(CMD_UPDATE | CMD_USR)) | (m_busy ? CMD_USR : 0);
        case DMA_INT_RAW: return m_intRaw;
        case DMA_INT_ST:  return m_intRaw & m_intEna;
        case DMA_INT_ENA: return m_intEna;
        case DATE:        return 0x2101190;
    }
    if( offset < sizeof( m_regs ) ) return m_regs[offset/4];
    return 0;
}

void Esp32Spi::write( uint32_t offset, uint32_t value )
{
    switch( offset )
    {
        case CMD:
            REG( CMD ) = value & ~(CMD_UPDATE | CMD_USR);
            if( (value & CMD_USR) && !m_busy ) startTransaction();
            return;
        case DMA_INT_ENA: m_intEna = value; break;
        case DMA_INT_CLR: m_intRaw &= ~value; break;
        case DMA_INT_SET: m_intRaw |= value; break;
        case DMA_INT_RAW: m_intRaw = value; break;
        default:
            if( offset >= W0 && offset <= W15 && m_busy ) return;  // Buffer is in use
            if( offset < sizeof( m_regs ) ) m_regs[offset/4] = value;
            if( offset == MISC && !m_busy ){                        // CS polarity, enables
                for( int i=0; i<6; ++i ) if( m_cs[i] ) m_cs[i]->setOutState( csLevel( i, m_csActive ) );
                if( m_sck ) m_sck->setOutState( BIT( value, 29 ) );   // CK_IDLE_EDGE
            }
            return;
    }
    updateIrq();
}
