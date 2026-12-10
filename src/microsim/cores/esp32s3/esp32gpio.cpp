/***************************************************************************
 *   Copyright (C) 2026 by SimulIDE contributors                           *
 *                                                                         *
 ***( see copyright.txt file at root folder )*******************************/

// ESP32-S3 TRM chapter 6, "IO MUX and GPIO Matrix": register summary (§6.13) and
// IO_MUX pad list (§6.12); pad functions from the Datasheet, Table 2-4 "IO MUX Pin Functions".

#include "esp32gpio.h"
#include "esp32pin.h"
#include "esp32s3.h"
#include "simulator.h"

// GPIO register offsets
enum {
    BT_SELECT = 0x00, OUT = 0x04, OUT_W1TS = 0x08, OUT_W1TC = 0x0C,
    OUT1 = 0x10, OUT1_W1TS = 0x14, OUT1_W1TC = 0x18, SDIO_SELECT = 0x1C,
    ENABLE = 0x20, ENABLE_W1TS = 0x24, ENABLE_W1TC = 0x28,
    ENABLE1 = 0x2C, ENABLE1_W1TS = 0x30, ENABLE1_W1TC = 0x34,
    STRAP = 0x38, IN = 0x3C, IN1 = 0x40,
    STATUS = 0x44, STATUS_W1TS = 0x48, STATUS_W1TC = 0x4C,
    STATUS1 = 0x50, STATUS1_W1TS = 0x54, STATUS1_W1TC = 0x58,
    PCPU_INT = 0x5C, PCPU_NMI_INT = 0x60, CPUSDIO_INT = 0x64,
    PCPU_INT1 = 0x68, PCPU_NMI_INT1 = 0x6C, CPUSDIO_INT1 = 0x70,
    PIN0 = 0x74, STATUS_NEXT = 0x14C, STATUS_NEXT1 = 0x150,
    FUNC0_IN_SEL = 0x154, FUNC0_OUT_SEL = 0x554,
    CLOCK_GATE = 0x62C, DATE = 0x6FC,
};
// GPIO_PINn_REG fields
#define PIN_PAD_DRIVER(r) (((r) >> 2) & 1)
#define PIN_INT_TYPE(r)   (((r) >> 7) & 7)
#define PIN_INT_ENA(r)    (((r) >> 13) & 0x1F)   // bit13: CPU interrupt, bit14: CPU NMI
// GPIO_FUNCy_IN_SEL_CFG_REG fields
#define IN_SEL(r)         ((r) & 0x3F)
#define IN_INV(r)         (((r) >> 6) & 1)
#define IN_MATRIX(r)      (((r) >> 7) & 1)       // 1: via GPIO matrix, 0: IO_MUX direct
// GPIO_FUNCx_OUT_SEL_CFG_REG fields
#define OUT_SEL(r)        ((r) & 0x1FF)
#define OUT_INV(r)        (((r) >> 9) & 1)
#define OEN_SEL(r)        (((r) >> 10) & 1)      // 1: output enable from GPIO_ENABLE
#define OEN_INV(r)        (((r) >> 11) & 1)
// IO_MUX_GPIOn_REG fields
#define MUX_FUN_WPD(r)    (((r) >> 7) & 1)
#define MUX_FUN_WPU(r)    (((r) >> 8) & 1)
#define MUX_FUN_IE(r)     (((r) >> 9) & 1)
#define MUX_FUN_DRV(r)    (((r) >> 10) & 3)
#define MUX_MCU_SEL(r)    (((r) >> 12) & 7)

static constexpr int kSigGpioOut = 256;  // FUNCx_OUT_SEL: plain GPIO output

// Peripheral signal numbers (TRM Table 6-2, ESP-IDF soc/gpio_sig_map.h)
enum {
    SIG_U0TXD = 12, SIG_U0RXD = 12, SIG_U1TXD = 15, SIG_U1RXD = 15,
    SIG_FSPICLK = 101, SIG_FSPIQ = 102, SIG_FSPID = 103, SIG_FSPIHD = 104, SIG_FSPIWP = 105,
    SIG_FSPICS0 = 110,
};

static bool padExists( int n ) { return n >= 0 && n < Esp32Gpio::kPads && (n < 22 || n > 25); }

Esp32Gpio::Esp32Gpio( Esp32S3* chip, QString id )
         : Esp32Module( chip, "GPIO", kGpioBase, 0x1000 )
         , eElement( id+"-gpio" )
{
    for( int n=0; n<kPads; ++n ) m_pad[n] = nullptr;
    reset();
}
Esp32Gpio::~Esp32Gpio(){}

void Esp32Gpio::reset()
{
    for( int n=0; n<kPads; ++n ) m_pad[n] = m_chip->pad( n );

    m_out = m_enable = m_status = 0;
    m_pinCtrl   = 0x7FF;   // IO_MUX_PIN_CTRL reset value
    m_clockGate = 1;
    m_misc[0] = m_misc[1] = m_misc[2] = 0;
    m_strap = 0;
    m_strapLatched = false;

    for( int y=0; y<256; ++y ) m_inSel[y] = 0;
    m_overWarned = 0;
    for( int n=0; n<kPads; ++n )
    {
        m_pinReg[n] = 0;
        m_outSel[n] = kSigGpioOut;
        m_ioMux[n]  = 0;
        Esp32Pin* pad = m_pad[n];
        if( !pad ) continue;
        pad->resetPad();                     // Datasheet "At Reset" pulls and input enable
        m_ioMux[n] = (2 << 10)               // FUN_DRV = 2 (20 mA)
                   | (pad->inputEnabled() ? 1 << 9 : 0);
        if( n == 0 || (n >= 26 && n <= 32) || n == 43 || n == 44 ) m_ioMux[n] |= 1 << 8; // FUN_WPU
        if( n == 45 || n == 46 ) m_ioMux[n] |= 1 << 7;                                   // FUN_WPD
    }
    m_lastIn = 0;                  // Edge detection starts from the pads' levels now
    for( int n=0; n<kPads; ++n )
        if( m_pad[n] && m_pad[n]->readInput() ) m_lastIn |= 1ull << n;
    updateIrq();                   // Status is 0: the interrupt line goes low
}

void Esp32Gpio::stamp()
{
    for( int n=0; n<kPads; ++n ) if( m_pad[n] ) m_pad[n]->changeCallBack( this );
}

// ---------------------------------------------------------------------------
// Pad routing

bool Esp32Gpio::padIsGpio( int n )
{
    int fun = MUX_MCU_SEL( m_ioMux[n] );
    if( fun == 1 ) return true;                // PIN_FUNC_GPIO on every pad
    if( fun != 0 ) return false;
    // Function 0 is GPIO too, except on these pads (Datasheet Table 2-4, column F0)
    bool f0NotGpio = (n >= 26 && n <= 32) || (n >= 39 && n <= 44) || n == 47 || n == 48;
    return !f0NotGpio;
}

int Esp32Gpio::ioMuxOutSignal( int n )
{
    int fun = MUX_MCU_SEL( m_ioMux[n] );
    if( n == 43 && fun == 0 ) return SIG_U0TXD;
    if( n == 17 && fun == 2 ) return SIG_U1TXD;
    if( n >= 9 && n <= 14 && fun == 4 ){
        static const int sig[] = { SIG_FSPIHD, SIG_FSPICS0, SIG_FSPID, SIG_FSPICLK, SIG_FSPIQ, SIG_FSPIWP };
        return sig[n-9];
    }
    if( n >= 33 && n <= 38 && fun == 2 ){
        static const int sig[] = { SIG_FSPIHD, SIG_FSPICS0, SIG_FSPID, SIG_FSPICLK, SIG_FSPIQ, SIG_FSPIWP };
        return sig[n-33];
    }
    return -1;
}

int Esp32Gpio::ioMuxInSignal( int n )
{
    int fun = MUX_MCU_SEL( m_ioMux[n] );
    if( n == 44 && fun == 0 ) return SIG_U0RXD;
    if( n == 18 && fun == 2 ) return SIG_U1RXD;
    int out = ioMuxOutSignal( n );             // FSPI pads are bidirectional
    if( out >= SIG_FSPICLK && out <= SIG_FSPIWP ) return out;
    return -1;
}

QList<int> Esp32Gpio::outPads( int sig )
{
    QList<int> pads;
    for( int n=0; n<kPads; ++n )
    {
        if( !m_pad[n] ) continue;
        if( padIsGpio( n ) ){ if( OUT_SEL( m_outSel[n] ) == sig ) pads.append( n ); }
        else if( ioMuxOutSignal( n ) == sig ) pads.append( n );
    }
    return pads;
}

int Esp32Gpio::inPad( int sig )
{
    if( sig < 0 || sig > 255 ) return -1;
    uint32_t cfg = m_inSel[sig];
    if( IN_MATRIX( cfg ) ){
        int n = IN_SEL( cfg );
        return padExists( n ) ? n : -1;
    }
    for( int n=0; n<kPads; ++n )                 // IO_MUX direct
        if( m_pad[n] && ioMuxInSignal( n ) == sig ) return n;
    return -1;
}

int Esp32Gpio::inSource( int sig )
{
    if( sig < 0 || sig > 255 ) return -1;
    uint32_t cfg = m_inSel[sig];
    if( IN_MATRIX( cfg ) && (IN_SEL( cfg ) == 0x38 || IN_SEL( cfg ) == 0x3C) ) return IN_SEL( cfg );
    return inPad( sig );
}

bool Esp32Gpio::inInverted( int sig )
{
    if( sig < 0 || sig > 255 ) return false;
    return IN_MATRIX( m_inSel[sig] ) && IN_INV( m_inSel[sig] );
}

void Esp32Gpio::releasePads()
{
    for( int n=0; n<kPads; ++n ) if( m_pad[n] ) m_pad[n]->setPeriphOwned( false );
}

void Esp32Gpio::updatePads()
{
    for( int n=0; n<kPads; ++n ) if( m_pad[n] ) updatePad( n );
}

void Esp32Gpio::updatePad( int n )
{
    Esp32Pin* pad = m_pad[n];
    if( !pad ) return;

    uint32_t mux = m_ioMux[n];
    pad->setPullUp(   MUX_FUN_WPU( mux ) );
    pad->setPullDown( MUX_FUN_WPD( mux ) );
    pad->setInputEnable( MUX_FUN_IE( mux ) );
    pad->setDrive( MUX_FUN_DRV( mux ) );
    pad->setOpenDrain( PIN_PAD_DRIVER( m_pinReg[n] ) );
    if( pad->periphOwned() ){ pad->update(); return; }   // Pulls only

    bool oe = false, level = false;
    if( padIsGpio( n ) )
    {
        uint32_t cfg = m_outSel[n];
        int sel = OUT_SEL( cfg );
        if( sel == kSigGpioOut ){
            oe = (m_enable >> n) & 1;
            level = (m_out >> n) & 1;
            if( OEN_INV( cfg ) ) oe = !oe;
        }
        // else: a peripheral signal no modelled block claimed: leave the pad undriven
        if( OUT_INV( cfg ) ) level = !level;
    }
    pad->setOutputEnable( oe );
    pad->setOutLevel( level );
    pad->update();
}

// ---------------------------------------------------------------------------
// Inputs, straps and interrupts

uint32_t Esp32Gpio::readIn( int word )
{
    uint32_t in = 0;
    int first = word*32;
    int last  = word ? kPads : 32;
    for( int n=first; n<last; ++n )
        if( m_pad[n] && m_pad[n]->readInput() ) in |= 1u << (n-first);
    return in;
}

void Esp32Gpio::latchStraps() // TRM GPIO_STRAPPING: bit2 GPIO46, bit3 GPIO0, bit4 GPIO45, bit5 GPIO3
{
    // By voltage against VDD/2: a strap pin can sit between VIL and VIH (on the Nano ESP32,
    // GPIO46 has its 45k pull-down against the red LED from 3V3), where the input buffer would
    // just keep its last state.
    auto lvl = [&]( int n ){ return m_pad[n] && m_pad[n]->getVoltage() > Esp32Pin::kVdd/2; };
    m_strap = (lvl(46) << 2) | (lvl(0) << 3) | (lvl(45) << 4) | (lvl(3) << 5);
    m_strapLatched = true;
}

void Esp32Gpio::voltChanged()
{
    uint64_t in = 0;
    for( int n=0; n<kPads; ++n )
        if( m_pad[n] && m_pad[n]->readInput() ) in |= 1ull << n;   // Needs FUN_IE

    // Datasheet "Absolute Maximum Ratings": a pad takes -0.3 V to VDD + 0.3 V. Once per pin and run.
    for( int n=0; n<kPads; ++n )
    {
        if( !m_pad[n] || (m_overWarned & (1ull << n)) ) continue;
        double v = m_pad[n]->getVoltage();
        if( v > Esp32Pin::kVdd + 0.3 || v < -0.3 ){
            m_overWarned |= 1ull << n;          // Format the message once, not at every pad edge
            m_chip->warning( "overvoltage "+QString::number( n ),
                QString("GPIO%1 is at %2 V, outside its absolute maximum ratings (-0.3 V to 3.6 V). "
                        "A real ESP32-S3 can be damaged. Is a 5 V signal connected to it?")
                    .arg( n ).arg( v, 0, 'f', 2 ) );
        }
    }

    m_chip->padsChanged();

    uint64_t rose = in & ~m_lastIn;
    uint64_t fell = ~in & m_lastIn;
    m_lastIn = in;

    for( int n=0; n<kPads; ++n )
    {
        if( !m_pad[n] ) continue;
        uint64_t bit = 1ull << n;
        if( esp32Trace() && PIN_INT_TYPE( m_pinReg[n] ) && ((rose|fell) & bit) )
            qDebug().noquote() << "ESP32" << QString::number( Simulator::self()->circTime()/1e9, 'f', 6 )
                               << "ms" << "GPIO"+QString::number( n ) << ((rose & bit) ? "in rising" : "in falling");
        switch( PIN_INT_TYPE( m_pinReg[n] ) )
        {
            case 1: if( rose & bit ) m_status |= bit; break;
            case 2: if( fell & bit ) m_status |= bit; break;
            case 3: if( (rose|fell) & bit ) m_status |= bit; break;
            default: break;   // Levels: see updateIrq()
        }
    }
    updateIrq();
}

void Esp32Gpio::updateIrq()
{
    uint64_t ena = 0;
    for( int n=0; n<kPads; ++n )
    {
        uint64_t bit = 1ull << n;
        uint32_t type = PIN_INT_TYPE( m_pinReg[n] );
        bool high = (m_lastIn & bit) != 0;
        if( (type == 4 && !high) || (type == 5 && high) ) m_status |= bit; // Level: stays set
        if( PIN_INT_ENA( m_pinReg[n] ) & 1 ) ena |= bit;
    }
    m_chip->setIrqSource( kIrqSource, (m_status & ena) != 0 );
}

// ---------------------------------------------------------------------------
// Register access

uint32_t Esp32Gpio::read( uint32_t offset )
{
    auto pcpu = [&]( int word ) -> uint32_t {
        uint64_t ena = 0;
        for( int n=0; n<kPads; ++n ) if( PIN_INT_ENA( m_pinReg[n] ) & 1 ) ena |= 1ull << n;
        uint64_t v = m_status & ena;
        return word ? (uint32_t)(v >> 32) : (uint32_t)v;
    };
    switch( offset )
    {
        case BT_SELECT:   return m_misc[0];
        case OUT:         return (uint32_t)m_out;
        case OUT1:        return (uint32_t)(m_out >> 32);
        case SDIO_SELECT: return m_misc[1];
        case ENABLE:      return (uint32_t)m_enable;
        case ENABLE1:     return (uint32_t)(m_enable >> 32);
        case STRAP:       if( !m_strapLatched ) latchStraps(); return m_strap;
        case IN:          return readIn( 0 );
        case IN1:         return readIn( 1 );
        case STATUS:      return (uint32_t)m_status;
        case STATUS1:     return (uint32_t)(m_status >> 32);
        case PCPU_INT:    return pcpu( 0 );
        case PCPU_INT1:   return pcpu( 1 );
        case PCPU_NMI_INT: case PCPU_NMI_INT1: return 0;
        case CPUSDIO_INT: case CPUSDIO_INT1:   return m_misc[2];
        case STATUS_NEXT: case STATUS_NEXT1:   return 0;
        case CLOCK_GATE:  return m_clockGate;
        case DATE:        return 0x1907040;  // GPIO_DATE reset value
    }
    if( offset >= PIN0 && offset < PIN0+4*kPads )            return m_pinReg[(offset-PIN0)/4];
    if( offset >= FUNC0_IN_SEL && offset < FUNC0_IN_SEL+4*256 ) return m_inSel[(offset-FUNC0_IN_SEL)/4];
    if( offset >= FUNC0_OUT_SEL && offset < FUNC0_OUT_SEL+4*kPads ) return m_outSel[(offset-FUNC0_OUT_SEL)/4];
    return 0;
}

void Esp32Gpio::write( uint32_t offset, uint32_t value )
{
    const uint64_t mask0 = 0xFFFFFFFFull;
    const uint64_t v0 = value, v1 = (uint64_t)(value & 0x1FFFF) << 32;
    bool padsChanged = false;
    bool routing = false;

    switch( offset )
    {
        case BT_SELECT:   m_misc[0] = value; return;
        case SDIO_SELECT: m_misc[1] = value; return;
        case OUT:         m_out = (m_out & ~mask0) | v0;  padsChanged = true; break;
        case OUT_W1TS:    m_out |= v0;   padsChanged = true; break;
        case OUT_W1TC:    m_out &= ~v0;  padsChanged = true; break;
        case OUT1:        m_out = (m_out & mask0) | v1;   padsChanged = true; break;
        case OUT1_W1TS:   m_out |= v1;   padsChanged = true; break;
        case OUT1_W1TC:   m_out &= ~v1;  padsChanged = true; break;
        case ENABLE:      m_enable = (m_enable & ~mask0) | v0; padsChanged = true; break;
        case ENABLE_W1TS: m_enable |= v0;  padsChanged = true; break;
        case ENABLE_W1TC: m_enable &= ~v0; padsChanged = true; break;
        case ENABLE1:     m_enable = (m_enable & mask0) | v1; padsChanged = true; break;
        case ENABLE1_W1TS: m_enable |= v1;  padsChanged = true; break;
        case ENABLE1_W1TC: m_enable &= ~v1; padsChanged = true; break;
        case STATUS:      m_status = (m_status & ~mask0) | v0; updateIrq(); return;
        case STATUS_W1TS: m_status |= v0;  updateIrq(); return;
        case STATUS_W1TC: m_status &= ~v0; updateIrq(); return;
        case STATUS1:     m_status = (m_status & mask0) | v1; updateIrq(); return;
        case STATUS1_W1TS: m_status |= v1;  updateIrq(); return;
        case STATUS1_W1TC: m_status &= ~v1; updateIrq(); return;
        case CPUSDIO_INT: m_misc[2] = value; return;
        case CLOCK_GATE:  m_clockGate = value & 1; return;
        default:
            if( offset >= PIN0 && offset < PIN0+4*kPads ){
                int n = (offset-PIN0)/4;
                m_pinReg[n] = value;
                updatePad( n );            // PAD_DRIVER (open drain)
                updateIrq();               // INT_TYPE / INT_ENA
                return;
            }
            if( offset >= FUNC0_IN_SEL && offset < FUNC0_IN_SEL+4*256 ){
                m_inSel[(offset-FUNC0_IN_SEL)/4] = value & 0xFF;
                routing = true;
                break;
            }
            if( offset >= FUNC0_OUT_SEL && offset < FUNC0_OUT_SEL+4*kPads ){
                m_outSel[(offset-FUNC0_OUT_SEL)/4] = value & 0xFFF;
                routing = true;
                break;
            }
            return;
    }
    if( routing ) m_chip->routingChanged();
    else if( padsChanged ) updatePads();
}

uint32_t Esp32Gpio::ioMuxRead( uint32_t offset )
{
    if( offset == 0 ) return m_pinCtrl;
    if( offset >= 4 && offset < 4+4*kPads ) return m_ioMux[(offset-4)/4];
    return 0;
}

void Esp32Gpio::ioMuxWrite( uint32_t offset, uint32_t value )
{
    if( offset == 0 ){ m_pinCtrl = value; return; }
    if( offset < 4 || offset >= 4+4*kPads ) return;
    int n = (offset-4)/4;
    uint32_t old = m_ioMux[n];
    m_ioMux[n] = value & 0xFFFF;
    if( MUX_MCU_SEL( old ) != MUX_MCU_SEL( value ) ) m_chip->routingChanged();
    else updatePad( n );
}
