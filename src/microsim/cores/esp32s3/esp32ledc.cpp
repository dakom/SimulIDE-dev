/***************************************************************************
 *   Copyright (C) 2026 by SimulIDE contributors                           *
 *                                                                         *
 ***( see copyright.txt file at root folder )*******************************/

// ESP32-S3 TRM chapter 36 "LED PWM Controller (LEDC)": timers (§36.3.2), PWM generators and
// duty fading (§36.3.3), interrupts (§36.4) and register summary (§36.5).
//
// A timer counts ticks of LEDC_PWM_CLK / (CLK_DIV/256) from 0 to 2^DUTY_RES - 1. A channel's
// output goes high when the count reaches HPOINT and low DUTY counts later. New HPOINT/DUTY
// values (PARA_UP) and fade steps take effect at the start of a timer cycle, as in hardware.

#include "esp32ledc.h"
#include "esp32gpio.h"
#include "esp32pin.h"
#include "esp32s3.h"
#include "simulator.h"

enum {
    CH0_CONF0 = 0x00, CH_STRIDE = 0x14,     // CONF0, HPOINT, DUTY, CONF1, DUTY_R
    TIMER0_CONF = 0xA0, TIMER0_VALUE = 0xA4, TIMER_STRIDE = 0x08,
    INT_RAW = 0xC0, INT_ST = 0xC4, INT_ENA = 0xC8, INT_CLR = 0xCC,
    CONF = 0xD0, DATE = 0xFC,
};
// CHn_CONF0
#define C0_TIMER_SEL(r)  ((r) & 3)
#define C0_SIG_OUT_EN(r) (((r) >> 2) & 1)
#define C0_IDLE_LV(r)    (((r) >> 3) & 1)
#define C0_PARA_UP       (1u << 4)
#define C0_OVF_NUM(r)    (((r) >> 5) & 0x3FF)
#define C0_OVF_CNT_EN(r) (((r) >> 15) & 1)
#define C0_OVF_CNT_RST   (1u << 16)
// CHn_CONF1
#define C1_SCALE(r)      ((r) & 0x3FF)
#define C1_CYCLE(r)      (((r) >> 10) & 0x3FF)
#define C1_NUM(r)        (((r) >> 20) & 0x3FF)
#define C1_INC(r)        (((r) >> 30) & 1)
#define C1_START         (1u << 31)
// TIMERx_CONF
#define T_CLK_DIV(r)     (((r) >> 4) & 0x3FFFF)
#define T_PAUSE(r)       (((r) >> 22) & 1)
#define T_RST(r)         (((r) >> 23) & 1)
#define T_PARA_UP        (1u << 25)
// INT bits
#define INT_TIMER_OVF(t)   (1u << (t))
#define INT_DUTY_END(n)    (1u << (4+(n)))
#define INT_OVF_CNT(n)     (1u << (12+(n)))

static constexpr int kSigOut0 = 73;   // LEDC_LS_SIG_OUT0_IDX (TRM Table 6-2)

// ---------------------------------------------------------------------------

Esp32LedcChannel::Esp32LedcChannel( Esp32Ledc* ledc, QString id, int num )
                : eElement( id+"-ledc"+QString::number( num ) )
{
    m_ledc = ledc;
    m_num = num;
}

void Esp32LedcChannel::setOutput( bool level )
{
    m_level = level;
    for( int n : m_pads ) m_ledc->m_chip->pad( n )->setOutState( level );
}

void Esp32LedcChannel::stop()
{
    if( Simulator::self() ) Simulator::self()->cancelEvents( this );
    m_next = idle;
}

void Esp32LedcChannel::start()
{
    stop();
    int t = C0_TIMER_SEL( m_conf0 );
    Esp32Ledc::Timer& timer = m_ledc->m_timer[t];

    if( !C0_SIG_OUT_EN( m_conf0 ) ){ setOutput( C0_IDLE_LV( m_conf0 ) ); return; }
    if( !timer.running ){                       // Reset: counter 0, output low. Paused: frozen.
        if( T_RST( timer.conf ) ) setOutput( false );
        return;
    }

    // Wait for the next cycle start on this timer's grid (a channel joins at an overflow)
    uint64_t now = Simulator::self()->circTime();
    uint64_t period = m_ledc->periodPs( t );
    if( period == 0 ){ setOutput( false ); return; }
    uint64_t elapsed = now > timer.start ? now - timer.start : 0;
    m_cycleStart = timer.start + (elapsed/period + 1)*period;
    if( now <= timer.start ) m_cycleStart = timer.start;
    m_next = cycleEnd;
    Simulator::self()->addEventAt( m_cycleStart, this );
}

void Esp32LedcChannel::beginCycle()
{
    int t = C0_TIMER_SEL( m_conf0 );
    uint64_t period = m_ledc->periodPs( t );
    uint32_t max = m_ledc->timerMax( t );
    uint32_t raised = INT_TIMER_OVF( t );

    if( m_updatePending )                     // PARA_UP: values written since the last cycle
    {
        m_updatePending = false;
        m_hpointR = m_hpoint & 0x3FFF;
        m_dutyR   = m_duty & 0x7FFFF;
        if( m_conf1 & C1_START ){
            m_fadeNum = C1_NUM( m_conf1 );
            m_fadeCycles = 0;
            m_conf1 &= ~C1_START;
        }
    }
    else if( m_fadeNum )                      // Fading: one step every DUTY_CYCLE cycles
    {
        uint32_t cycles = C1_CYCLE( m_conf1 ) ? C1_CYCLE( m_conf1 ) : 1;
        if( ++m_fadeCycles >= cycles )
        {
            m_fadeCycles = 0;
            int64_t step = (int64_t)C1_SCALE( m_conf1 ) << 4;
            int64_t duty = (int64_t)m_dutyR + (C1_INC( m_conf1 ) ? step : -step);
            if( duty < 0 ) duty = 0;
            if( duty > ((int64_t)max << 4) ) duty = (int64_t)max << 4;
            m_dutyR = (uint32_t)duty;
            if( --m_fadeNum == 0 ) raised |= INT_DUTY_END( m_num );
        }
    }
    if( C0_OVF_CNT_EN( m_conf0 ) && ++m_ovfCount > C0_OVF_NUM( m_conf0 ) )
    {
        m_ovfCount = 0;
        raised |= INT_OVF_CNT( m_num );
    }
    m_ledc->raise( raised );

    uint32_t duty = m_dutyR >> 4;
    double tick = m_ledc->tickPs( t );
    m_next = cycleEnd;
    if( duty == 0 ) setOutput( false );
    else if( m_hpointR == 0 ){
        setOutput( true );
        if( duty < max ){
            m_next = fall;
            Simulator::self()->addEventAt( m_cycleStart + (uint64_t)(duty*tick), this );
            return;
        }
    }else{
        setOutput( false );
        if( m_hpointR < max ){
            m_next = rise;
            Simulator::self()->addEventAt( m_cycleStart + (uint64_t)(m_hpointR*tick), this );
            return;
        }
    }
    Simulator::self()->addEventAt( m_cycleStart + period, this );
}

void Esp32LedcChannel::runEvent()
{
    int t = C0_TIMER_SEL( m_conf0 );
    uint64_t period = m_ledc->periodPs( t );
    double tick = m_ledc->tickPs( t );
    uint32_t max = m_ledc->timerMax( t );

    switch( m_next )
    {
        case rise:{
            setOutput( true );
            uint32_t end = m_hpointR + (m_dutyR >> 4);
            if( end < max ){
                m_next = fall;
                Simulator::self()->addEventAt( m_cycleStart + (uint64_t)(end*tick), this );
            }else{
                m_next = cycleEnd;
                Simulator::self()->addEventAt( m_cycleStart + period, this );
            }
        } break;
        case fall:
            setOutput( false );
            m_next = cycleEnd;
            Simulator::self()->addEventAt( m_cycleStart + period, this );
            break;
        case cycleEnd:
            m_cycleStart = Simulator::self()->circTime();
            beginCycle();
            break;
        case idle: break;
    }
}

// ---------------------------------------------------------------------------

Esp32Ledc::Esp32Ledc( Esp32S3* chip, QString id )
         : Esp32Module( chip, "LEDC", 0x60019000, 0x1000 )
{
    for( int n=0; n<8; ++n ) m_ch[n] = new Esp32LedcChannel( this, id, n );
    reset();
}
Esp32Ledc::~Esp32Ledc()
{
    for( int n=0; n<8; ++n ) delete m_ch[n];
}

void Esp32Ledc::reset()
{
    m_intRaw = m_intEna = 0;
    m_conf = 0;
    for( Timer& t : m_timer ){ t.conf = 0; t.start = 0; t.running = false; t.tick = 0; t.res = 0; }
    for( Esp32LedcChannel* ch : m_ch )
    {
        ch->stop();
        ch->m_conf0 = ch->m_hpoint = ch->m_duty = ch->m_conf1 = 0;
        ch->m_dutyR = ch->m_hpointR = 0;
        ch->m_updatePending = false;
        ch->m_fadeNum = ch->m_fadeCycles = 0;
        ch->m_ovfCount = 0;
        ch->m_level = false;
    }
    updateIrq();
}

double Esp32Ledc::tickPs( int t )
{
    static const double fclk[4] = { 0, 80e6, 17.5e6, 40e6 };  // CONF.APB_CLK_SEL: APB, RC_FAST, XTAL
    double f = fclk[m_conf & 3];
    double div = T_CLK_DIV( m_timer[t].conf )/256.0;          // 10.8 fixed point
    if( f == 0 || div < 1 ) return 0;
    return 1e12*div/f;
}

// Restart this timer's channels only when what they output changes: the counter's tick,
// resolution or run state. A write that changes none of them (ESP-IDF configuring another
// timer, or rewriting the same values) must not disturb a running PWM.
void Esp32Ledc::timerChanged( int t )
{
    Timer& timer = m_timer[t];
    bool running = !T_PAUSE( timer.conf ) && !T_RST( timer.conf ) && tickPs( t ) > 0;
    double tick = tickPs( t );
    uint32_t res = timer.conf & 0xF;
    bool restart = T_RST( timer.conf ) || running != timer.running
                || tick != timer.tick || res != timer.res;
    if( !restart ) return;
    if( running && (!timer.running || T_RST( timer.conf ) || tick != timer.tick || res != timer.res) )
        timer.start = Simulator::self()->circTime();
    timer.running = running;
    timer.tick = tick;
    timer.res = res;
    for( Esp32LedcChannel* ch : m_ch )
        if( C0_TIMER_SEL( ch->m_conf0 ) == t ) ch->start();
}

void Esp32Ledc::updateRouting()
{
    Esp32Gpio* gpio = m_chip->gpio();
    for( Esp32LedcChannel* ch : m_ch )
    {
        ch->m_pads = gpio->outPads( kSigOut0 + ch->m_num );
        for( int n : ch->m_pads )
        {
            Esp32Pin* pad = m_chip->pad( n );
            pad->setPeriphOwned( true );
            pad->setPinMode( output );
            pad->setOutState( ch->m_level );
        }
    }
}

void Esp32Ledc::raise( uint32_t bits )
{
    if( !bits ) return;
    m_intRaw |= bits;
    updateIrq();
}

void Esp32Ledc::updateIrq()
{
    m_chip->setIrqSource( kIrqSource, (m_intRaw & m_intEna) != 0 );
}

uint32_t Esp32Ledc::read( uint32_t offset )
{
    if( offset < 8*CH_STRIDE )
    {
        Esp32LedcChannel* ch = m_ch[offset/CH_STRIDE];
        switch( offset % CH_STRIDE )
        {
            case 0x00: return ch->m_conf0 & ~(C0_PARA_UP | C0_OVF_CNT_RST);
            case 0x04: return ch->m_hpoint;
            case 0x08: return ch->m_duty;
            case 0x0C: return ch->m_conf1;
            case 0x10: return ch->m_dutyR;
        }
    }
    if( offset >= TIMER0_CONF && offset < TIMER0_CONF+4*TIMER_STRIDE )
    {
        int t = (offset-TIMER0_CONF)/TIMER_STRIDE;
        if( (offset-TIMER0_CONF) % TIMER_STRIDE == 0 ) return m_timer[t].conf & ~T_PARA_UP;
        double tick = tickPs( t );          // TIMERx_VALUE: the counter now
        if( !m_timer[t].running || tick <= 0 ) return 0;
        uint64_t elapsed = Simulator::self()->circTime() - m_timer[t].start;
        return (uint32_t)((uint64_t)(elapsed/tick) % timerMax( t ));
    }
    switch( offset )
    {
        case INT_RAW: return m_intRaw;
        case INT_ST:  return m_intRaw & m_intEna;
        case INT_ENA: return m_intEna;
        case CONF:    return m_conf;
        case DATE:    return 0x2104130;
    }
    return 0;
}

void Esp32Ledc::write( uint32_t offset, uint32_t value )
{
    if( offset < 8*CH_STRIDE )
    {
        Esp32LedcChannel* ch = m_ch[offset/CH_STRIDE];
        switch( offset % CH_STRIDE )
        {
            case 0x00:{
                uint32_t old = ch->m_conf0;
                ch->m_conf0 = value & 0x1FFFF;
                if( value & C0_OVF_CNT_RST ) ch->m_ovfCount = 0;
                if( value & C0_PARA_UP ) ch->m_updatePending = true;
                // Output enable, idle level or timer changed: restart on the timer's grid
                if( (old ^ value) & 0xF ) ch->start();
                else if( ch->m_next == Esp32LedcChannel::idle && C0_SIG_OUT_EN( value ) ) ch->start();
            } break;
            case 0x04: ch->m_hpoint = value & 0x3FFF; break;
            case 0x08: ch->m_duty   = value & 0x7FFFF; break;
            case 0x0C: ch->m_conf1  = value; break;
        }
        return;
    }
    if( offset >= TIMER0_CONF && offset < TIMER0_CONF+4*TIMER_STRIDE )
    {
        int t = (offset-TIMER0_CONF)/TIMER_STRIDE;
        if( (offset-TIMER0_CONF) % TIMER_STRIDE ) return;    // TIMERx_VALUE is read only
        m_timer[t].conf = value & 0x3FFFFFF;
        timerChanged( t );
        return;
    }
    switch( offset )
    {
        case INT_RAW: m_intRaw = value; break;
        case INT_ENA: m_intEna = value; break;
        case INT_CLR: m_intRaw &= ~value; break;
        case CONF:
            m_conf = value;
            for( int t=0; t<4; ++t ) timerChanged( t );
            return;
        default: return;
    }
    updateIrq();
}
