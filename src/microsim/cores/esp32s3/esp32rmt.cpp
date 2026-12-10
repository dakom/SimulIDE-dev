/***************************************************************************
 *   Copyright (C) 2026 by SimulIDE contributors                           *
 *                                                                         *
 ***( see copyright.txt file at root folder )*******************************/

// ESP32-S3 TRM chapter 37 "Remote Control Peripheral (RMT)"; register layout from ESP-IDF
// soc/esp32s3/register/soc/rmt_struct.h, as used by esp_driver_rmt (rmt_tx.c) and hal/rmt_ll.h.

#include "esp32rmt.h"
#include "esp32gpio.h"
#include "esp32pin.h"
#include "esp32s3.h"
#include "simulator.h"

enum {
    CH0DATA = 0x00, CH0CONF0 = 0x20, CH4CONF0 = 0x30, CH0STATUS = 0x50, CH4STATUS = 0x60,
    INT_RAW = 0x70, INT_ST = 0x74, INT_ENA = 0x78, INT_CLR = 0x7C,
    CH0CARRIER = 0x80, CH4RXCARRIER = 0x90, CH0TXLIM = 0xA0, CH4RXLIM = 0xB0,
    SYS_CONF = 0xC0, TX_SIM = 0xC4, REF_CNT_RST = 0xC8, DATE = 0xCC,
    RAM = 0x800,
};
// CHnCONF0
#define C0_TX_START      (1u << 0)
#define C0_MEM_RD_RST    (1u << 1)
#define C0_APB_MEM_RST   (1u << 2)
#define C0_CONTI(r)      (((r) >> 3) & 1)
#define C0_WRAP(r)       (((r) >> 4) & 1)
#define C0_IDLE_LV(r)    (((r) >> 5) & 1)
#define C0_IDLE_EN(r)    (((r) >> 6) & 1)
#define C0_TX_STOP       (1u << 7)
#define C0_DIV(r)        (((r) >> 8) & 0xFF)
#define C0_MEM_SIZE(r)   (((r) >> 16) & 0xF)
#define C0_CARRIER_EN(r) (((r) >> 21) & 1)
#define C0_AFIFO_RST     (1u << 23)
#define C0_CONF_UPDATE   (1u << 24)
#define C0_DMA_EN(r)     (((r) >> 25) & 1)
#define C0_SELF_CLEAR    (C0_TX_START | C0_MEM_RD_RST | C0_APB_MEM_RST | C0_TX_STOP | C0_AFIFO_RST | C0_CONF_UPDATE)
// CHn_TX_LIM
#define LIM_TX_LIM(r)    ((r) & 0x1FF)
#define LIM_LOOP_NUM(r)  (((r) >> 9) & 0x3FF)
#define LIM_LOOP_CNT_EN(r) (((r) >> 19) & 1)
#define LIM_LOOP_RST     (1u << 20)
#define LIM_LOOP_STOP(r) (((r) >> 21) & 1)
// INT bits
#define INT_TX_END(n)    (1u << (n))
#define INT_ERR(n)       (1u << (4+(n)))
#define INT_TX_THR(n)    (1u << (8+(n)))
#define INT_TX_LOOP(n)   (1u << (12+(n)))
// SYS_CONF
#define SC_DIV_NUM(r)    (((r) >> 4) & 0xFF)
#define SC_DIV_A(r)      (((r) >> 12) & 0x3F)
#define SC_DIV_B(r)      (((r) >> 18) & 0x3F)
#define SC_SEL(r)        (((r) >> 24) & 3)

// ---------------------------------------------------------------------------

Esp32RmtTx::Esp32RmtTx( Esp32Rmt* rmt, QString id, int num )
           : eElement( id+"-rmt"+QString::number( num ) )
{
    m_rmt = rmt;
    m_num = num;
}

int Esp32RmtTx::memEnd()
{
    int blocks = C0_MEM_SIZE( m_conf0 );
    if( blocks < 1 ) blocks = 1;
    int end = memStart() + 48*blocks;
    return end > Esp32Rmt::kRamWords ? Esp32Rmt::kRamWords : end;
}

void Esp32RmtTx::setOutput( bool level )
{
    m_level = level;
    for( int n : m_pads ) m_rmt->m_chip->pad( n )->setOutState( level );
}

void Esp32RmtTx::idleOutput()
{
    if( C0_IDLE_EN( m_conf0 ) ) setOutput( C0_IDLE_LV( m_conf0 ) );
}

void Esp32RmtTx::start()
{
    Esp32S3* chip = m_rmt->m_chip;
    if( C0_DMA_EN( m_conf0 ) )
        chip->warning("RMT DMA", "RMT: transmitting through DMA isn't simulated, so this channel sends "
                      "whatever is in RMT RAM. Don't set with_dma (led_strip: flags.with_dma).");
    if( C0_CARRIER_EN( m_conf0 ) )
        chip->warning("RMT carrier", "RMT: carrier modulation (IR) isn't simulated: the output is "
                      "the unmodulated pulses.");
    if( m_rmt->tickPs( m_num ) <= 0 ){
        chip->warning("RMT clock", "RMT: the channel's clock source is off, so it sends nothing.");
        return;
    }
    Simulator::self()->cancelEvents( this );
    m_running = true;
    m_restart = false;
    m_wrapped = false;
    m_half = 0;
    m_sent = 0;
    if( m_rd < memStart() || m_rd >= memEnd() ) m_rd = memStart();

    // QEMU may already be up to a quantum ahead (its last grant), and it only sees our
    // interrupts when it syncs. Sending at once, the first refill interrupt (30 us into a WS2812
    // frame) could reach the firmware too late. So the data starts when QEMU next syncs, at
    // most a quantum later (interrupts here come up to a quantum late anyway); from then on
    // syncStepNs() keeps QEMU within a microsecond. So a transmission starts up to a quantum
    // after the firmware asked for it (only when it will need refills; the pulses are exact).
    uint64_t now = Simulator::self()->circTime();
    uint64_t granted = chip->qemuGrantedPs();
    m_delayed = needsFastSync() && granted > now;
    if( m_delayed ) Simulator::self()->addEventAt( granted+1, this );
    else            step();
}

void Esp32RmtTx::stop( bool idle )
{
    Simulator::self()->cancelEvents( this );
    m_running = false;
    m_restart = false;
    m_delayed = false;
    if( idle ) idleOutput();
}

void Esp32RmtTx::step()   // Begin the current half of word m_rd
{
    uint32_t word = m_rmt->m_ram[m_rd];
    if( m_half == 0 )
    {
        // In wrap mode the firmware refills the RAM behind the transmitter (the threshold
        // interrupt). Coming round to a word it hasn't rewritten since: an underrun.
        if( m_wrapped && !C0_CONTI( m_conf0 ) && !m_rmt->m_written[m_rd] )
            m_rmt->m_chip->warning("RMT underrun "+QString::number( m_num ),
                QString("RMT channel %1 ran into RAM the firmware hadn't refilled yet, so it sent "
                        "old data (an underrun): the threshold interrupt was handled too late. "
                        "If this doesn't happen on the real chip, try a smaller sync quantum.").arg( m_num ));
        m_rmt->m_written[m_rd] = false;
    }
    uint32_t duration = m_half ? (word >> 16) & 0x7FFF : word & 0x7FFF;
    bool level        = m_half ? (word >> 31) & 1      : (word >> 15) & 1;

    if( duration == 0 ){ endOfData( level ); return; }

    setOutput( level );
    uint64_t ps = (uint64_t)(duration*m_rmt->tickPs( m_num ) + 0.5);
    Simulator::self()->addEvent( ps ? ps : 1, this );
}

void Esp32RmtTx::runEvent()
{
    if( !m_running ) return;
    if( m_delayed ){ m_delayed = false; step(); return; }
    if( m_restart ){            // Loop mode: the data again
        m_restart = false;
        m_rd = memStart();
        m_half = 0;
        m_wrapped = false;
        step();
        return;
    }
    if( m_half == 0 ){ m_half = 1; step(); return; }

    m_half = 0;                         // Word done
    if( ++m_rd >= memEnd() )
    {
        if( !C0_WRAP( m_conf0 ) ){      // Ran off the end of its RAM without an end marker
            m_rmt->raise( INT_ERR( m_num ) );
            m_rmt->m_chip->warning("RMT end "+QString::number( m_num ),
                QString("RMT channel %1 reached the end of its RAM without an end marker (a zero "
                        "duration) and wrap mode is off.").arg( m_num ));
            stop();
            return;
        }
        m_rd = memStart();
        m_wrapped = true;
    }
    uint32_t lim = LIM_TX_LIM( m_lim );
    if( lim && ++m_sent >= lim ){
        m_sent = 0;
        m_rmt->raise( INT_TX_THR( m_num ) );
    }
    step();
}

void Esp32RmtTx::endOfData( bool level )
{
    if( C0_CONTI( m_conf0 ) )           // Loop mode: send the data again
    {
        m_loops++;
        if( LIM_LOOP_CNT_EN( m_lim ) && m_loops >= LIM_LOOP_NUM( m_lim ) )
        {
            m_loops = 0;                // The counter restarts: ESP-IDF sends long loops in batches
            m_rmt->raise( INT_TX_LOOP( m_num ) );
            if( LIM_LOOP_STOP( m_lim ) ){ stop(); return; }
        }
        // Start again from the first word, one tick later (the end marker's cycle)
        m_restart = true;
        uint64_t ps = (uint64_t)(m_rmt->tickPs( m_num ) + 0.5);
        Simulator::self()->addEvent( ps ? ps : 1, this );
        return;
    }
    m_running = false;
    if( C0_IDLE_EN( m_conf0 ) ) setOutput( C0_IDLE_LV( m_conf0 ) );
    else                        setOutput( level );
    m_rmt->raise( INT_TX_END( m_num ) );
}

// ---------------------------------------------------------------------------

Esp32Rmt::Esp32Rmt( Esp32S3* chip, QString id )
        : Esp32Module( chip, "RMT", 0x60016000, 0x1000 )
{
    for( int n=0; n<4; ++n ) m_tx[n] = new Esp32RmtTx( this, id, n );
    reset();
}
Esp32Rmt::~Esp32Rmt()
{
    for( int n=0; n<4; ++n ) delete m_tx[n];
}

void Esp32Rmt::reset()
{
    m_intRaw = m_intEna = 0;
    m_sysConf = (1u << 24) | (1u << 4);   // APB clock, divider 1 + 1 (TRM reset values)
    m_txSim = 0;
    for( uint32_t& r : m_rxConf ) r = 0;
    for( int i=0; i<kRamWords; ++i ){ m_ram[i] = 0; m_written[i] = false; }
    for( Esp32RmtTx* tx : m_tx )
    {
        tx->stop( false );
        tx->m_conf0 = (1u << 16) | (2u << 8) | (1u << 21) | (1u << 20);  // MEM_SIZE 1, DIV 2, carrier on
        tx->m_lim = 0x80;
        tx->m_carrier = 0x00400040;
        tx->m_level = false;
        tx->m_restart = false;
        tx->m_delayed = false;
        tx->m_wrapped = false;
        tx->m_rd = tx->m_apbWr = tx->memStart();
        tx->m_half = 0;
        tx->m_sent = tx->m_loops = 0;
    }
    updateIrq();
}

double Esp32Rmt::tickPs( int ch )
{
    static const double fclk[4] = { 0, 80e6, 17.5e6, 40e6 };   // SCLK_SEL: APB, RC_FAST, XTAL
    double f = fclk[SC_SEL( m_sysConf )];
    if( f == 0 ) return 0;
    double div = 1 + SC_DIV_NUM( m_sysConf );
    if( SC_DIV_B( m_sysConf ) ) div += (double)SC_DIV_A( m_sysConf )/SC_DIV_B( m_sysConf );
    uint32_t chDiv = C0_DIV( m_tx[ch]->m_conf0 );
    if( chDiv == 0 ) chDiv = 256;
    return 1e12*div*chDiv/f;
}

bool Esp32RmtTx::needsFastSync()
{
    return C0_WRAP( m_conf0 ) && !C0_CONTI( m_conf0 ) && (m_rmt->m_intEna & INT_TX_THR( m_num ));
}

uint64_t Esp32Rmt::syncStepNs()   // Refilling: the threshold interrupt can't wait a quantum
{
    for( Esp32RmtTx* tx : m_tx ) if( tx->m_running && tx->needsFastSync() ) return 1000;
    return 0;
}

void Esp32Rmt::updateRouting()
{
    Esp32Gpio* gpio = m_chip->gpio();
    for( Esp32RmtTx* tx : m_tx )
    {
        tx->m_pads = gpio->outPads( kSigOut0 + tx->m_num );
        for( int n : tx->m_pads )
        {
            Esp32Pin* pad = m_chip->pad( n );
            pad->setPeriphOwned( true );
            pad->setPinMode( output );
            pad->setOutState( tx->m_level );
        }
    }
}

void Esp32Rmt::raise( uint32_t bits )
{
    m_intRaw |= bits;
    updateIrq();
}

void Esp32Rmt::updateIrq()
{
    m_chip->setIrqSource( kIrqSource, (m_intRaw & m_intEna) != 0 );
}

uint32_t Esp32Rmt::read( uint32_t offset )
{
    if( offset >= RAM && offset < RAM + 4*kRamWords ) return m_ram[(offset-RAM)/4];
    if( offset >= CH0CONF0 && offset < CH4CONF0 ) return m_tx[(offset-CH0CONF0)/4]->m_conf0;
    if( offset >= CH4CONF0 && offset < CH0STATUS ) return m_rxConf[(offset-CH4CONF0)/4];
    if( offset >= CH0STATUS && offset < CH4STATUS )
    {
        Esp32RmtTx* tx = m_tx[(offset-CH0STATUS)/4];
        uint32_t state = tx->m_running ? 2 : 0;          // 2: sending
        return (uint32_t)tx->m_rd | ((uint32_t)tx->m_apbWr << 11) | (state << 22);
    }
    if( offset >= CH0CARRIER && offset < CH4RXCARRIER ) return m_tx[(offset-CH0CARRIER)/4]->m_carrier;
    if( offset >= CH0TXLIM && offset < CH4RXLIM ) return m_tx[(offset-CH0TXLIM)/4]->m_lim & ~LIM_LOOP_RST;
    switch( offset )
    {
        case INT_RAW:  return m_intRaw;
        case INT_ST:   return m_intRaw & m_intEna;
        case INT_ENA:  return m_intEna;
        case SYS_CONF: return m_sysConf;
        case TX_SIM:   return m_txSim;
        case DATE:     return 0x2101181;
    }
    return 0;
}

void Esp32Rmt::write( uint32_t offset, uint32_t value )
{
    if( offset >= RAM && offset < RAM + 4*kRamWords ){
        int i = (offset-RAM)/4;
        m_ram[i] = value;
        m_written[i] = true;
        return;
    }
    if( offset < 0x10 )                       // CHnDATA: the RAM through the APB FIFO
    {
        Esp32RmtTx* tx = m_tx[offset/4];
        if( tx->m_apbWr < kRamWords ){
            m_ram[tx->m_apbWr] = value;
            m_written[tx->m_apbWr] = true;
            tx->m_apbWr++;
        }
        return;
    }
    if( offset >= CH0CONF0 && offset < CH4CONF0 )
    {
        Esp32RmtTx* tx = m_tx[(offset-CH0CONF0)/4];
        uint32_t old = tx->m_conf0;
        tx->m_conf0 = value & ~C0_SELF_CLEAR;
        if( value & C0_MEM_RD_RST ){ tx->m_rd = tx->memStart(); tx->m_half = 0; }
        if( value & C0_APB_MEM_RST ) tx->m_apbWr = tx->memStart();
        if( value & C0_TX_STOP ) tx->stop();
        if( value & C0_TX_START ) tx->start();
        else if( !tx->m_running && ((old ^ value) & (3u << 5)) ) tx->idleOutput();   // Idle level
        return;
    }
    if( offset >= CH4CONF0 && offset < CH0STATUS ){
        m_rxConf[(offset-CH4CONF0)/4] = value;
        if( (offset-CH4CONF0) % 8 == 4 && (value & 1) )   // CHmCONF1.RX_EN
            m_chip->warning("RMT RX", "RMT: receive channels aren't simulated.");
        return;
    }
    if( offset >= CH0CARRIER && offset < CH4RXCARRIER ){ m_tx[(offset-CH0CARRIER)/4]->m_carrier = value; return; }
    if( offset >= CH0TXLIM && offset < CH4RXLIM ){
        Esp32RmtTx* tx = m_tx[(offset-CH0TXLIM)/4];
        tx->m_lim = value & 0x3FFFFF;
        if( value & LIM_LOOP_RST ) tx->m_loops = 0;
        return;
    }
    switch( offset )
    {
        case INT_ENA:  m_intEna = value; updateIrq(); break;
        case INT_CLR:  m_intRaw &= ~value; updateIrq(); break;
        case SYS_CONF: m_sysConf = value; break;
        case TX_SIM:   m_txSim = value; break;
        case REF_CNT_RST: break;              // Dividers restart: our ticks have no phase
    }
}
