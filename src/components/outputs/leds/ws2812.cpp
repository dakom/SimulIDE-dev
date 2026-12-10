/***************************************************************************
 *   Copyright (C) 2016 by Santiago González                               *
 *                                                                         *
 ***( see copyright.txt file at root folder )*******************************/

#include <QPainter>
#include <cmath>

#include "ws2812.h"
#include "itemlibrary.h"
#include "simulator.h"
#include "circuit.h"
#include "iopin.h"
#include "pin.h"
#include "e-pin.h"
#include "e-resistor.h"
#include "simwarning.h"

#include "intprop.h"
#include "doubleprop.h"

#define tr(str) simulideTr("WS2812",str)

Component* WS2812::construct( QString type, QString id )
{ return new WS2812( type, id ); }

LibraryItem* WS2812::libraryItem()
{
    return new LibraryItem(
        tr("WS2812 Led"),
        "Leds",
        "ws2812.png",
        "WS2812",
        WS2812::construct );
}

WS2812::WS2812( QString type, QString id )
      : Component( type, id )
      , eClockedDevice( id )
{
    m_graphical = true;

    // WS2812B-V2
    m_RES = 50;  // us
    m_T0H = 400; // ns
    m_T1H = 850; // ns
    m_T0L = 850; // ns
    m_T1L = 400; // ns

    m_rgb.resize( 3 );
    m_pin.resize( 4 );

    m_pin[0] = m_clkPin = new IoPin( 180, QPoint(-12,0), id+"-InPin", 0, this, input );
    m_pin[1] = m_output = new IoPin(   0, QPoint( 12,0), id+"-OutPin",1, this, output );
    m_output->setOutHighV( 5 );

    m_pin[2] = m_vdd = new Pin( 90, QPoint( 0,-16 ), id+"-VddPin", 2, this );
    m_vdd->setColor( QColor( 200, 40, 40 ) );
    m_vdd->setLabelText("+");
    m_pin[3] = m_gnd = new Pin( 90, QPoint( 8,-16 ), id+"-GndPin", 3, this );
    m_gnd->setLabelText("-");

    m_load = new eResistor( id+"-load" );
    m_loadPin[0] = new ePin( id+"-load-ePin0", 0 );
    m_loadPin[1] = new ePin( id+"-load-ePin1", 1 );
    m_load->setEpin( 0, m_loadPin[0] );
    m_load->setEpin( 1, m_loadPin[1] );
    m_load->setAdmit( 0 );

    m_powered = true;
    m_supplyV = 5;
    m_idleCurrent = 1e-3;
    m_chanCurrent = 20e-3;
    m_current = 0;

    m_cols = 1;
    m_rows = 1;
    updateLeds();

    Simulator::self()->addToUpdateList( this );

    addPropGroup( { tr("Main"), {
        new IntProp<WS2812>("Rows", tr("Rows"),""
                           , this, &WS2812::rows, &WS2812::setRows ),

        new IntProp<WS2812>("Cols", tr("Columns"),""
                           , this, &WS2812::cols, &WS2812::setCols,0,"uint" ),
    }, groupNoCopy} );

    addPropGroup( { tr("Timing"), {
        new IntProp<WS2812>("RstTime", tr("Minimum Reset pulse"),"_µs"
                            , this, &WS2812::resetPulse, &WS2812::setResetPulse ),

        new IntProp<WS2812>("T0H", tr("0, High time"),"_ns"
                           , this, &WS2812::t0H, &WS2812::setT0H ),

        new IntProp<WS2812>("T0L", tr("0, Low time"),"_ns"
                            , this, &WS2812::t0L, &WS2812::setT0L ),

        new IntProp<WS2812>("T1H", tr("1, High time"),"_ns"
                            , this, &WS2812::t1H, &WS2812::setT1H ),

        new IntProp<WS2812>("T1L", tr("1, Low time"),"_ns"
                            , this, &WS2812::t1L, &WS2812::setT1L ),
    }, groupNoCopy} );

    addPropGroup( { tr("Power"), {
        new ComProperty("", tr("Connect + (VDD) and - (GND) to use these"),"","",0),
        new DoubProp<WS2812>("IdleCurrent", tr("Current per LED, dark"), "A"
                            , this, &WS2812::idleCurrent, &WS2812::setIdleCurrent ),
        new DoubProp<WS2812>("ChannelCurrent", tr("Current per colour at full brightness"), "A"
                            , this, &WS2812::channelCurrent, &WS2812::setChannelCurrent ),
    }, groupNoCopy} );
}
WS2812::~WS2812()
{
    delete m_load;
    delete m_loadPin[0];
    delete m_loadPin[1];
}

void WS2812::stamp()
{
    eClockedDevice::stamp();
    m_loadPin[0]->setEnode( m_vdd->getEnode() );
    m_loadPin[1]->setEnode( m_gnd->getEnode() );
    m_load->setAdmit( 0 );
    if( m_vdd->isConnected() ) m_vdd->changeCallBack( this );
    if( m_gnd->isConnected() ) m_gnd->changeCallBack( this );
    m_powered = !m_vdd->isConnected();   // Powered: wait for the supply to come up
    m_inPulse = m_reachedHigh = m_weakWarned = false;
    m_weakMax = 0;
    m_supplyV = 0;
    updateSupply();
}

void WS2812::updateSupply()
{
    if( !m_vdd->isConnected() ){          // As before: an ideal supply
        m_powered = true;
        m_clkPin->setInputHighV( 2.5 );
        m_clkPin->setInputLowV( 2.5 );
        m_output->setOutHighV( 5 );
        return;
    }
    double gnd = m_gnd->isConnected() ? m_gnd->getVoltage() : 0;
    double vdd = m_vdd->getVoltage();
    m_supplyV = vdd - gnd;

    // WS2812B datasheet: VDD 3.5..5.3 V, VIH 0.7 VDD, VIL 0.3 VDD
    m_clkPin->setInputHighV( gnd + 0.7*m_supplyV );
    m_clkPin->setInputLowV(  gnd + 0.3*m_supplyV );
    m_output->setOutHighV( vdd );
    m_output->setOutLowV( gnd );

    bool powered = m_supplyV >= 3.5;
    if( powered != m_powered )
    {
        m_powered = powered;              // Power on or brown-out: LEDs off, data from scratch
        for( int i=0; i<m_leds; i++ ) m_led[i] = QColor( 0, 0, 0 );
        m_data = m_word = m_byte = 0;
        m_bit  = 7;
        m_output->scheduleState( false, 0 );
    }
    currentChanged();
}

double WS2812::supplyCurrent()
{
    if( !m_vdd->isConnected() || !m_powered ) return 0;
    double sum = 0;
    for( int i=0; i<m_leds; i++ )
        sum += m_led[i].red() + m_led[i].green() + m_led[i].blue();
    return m_leds*m_idleCurrent + sum/255.0*m_chanCurrent;
}

void WS2812::currentChanged()   // Apply the new load soon: a frame changes many LEDs at once
{
    if( !m_vdd->isConnected() || !m_gnd->isConnected() ) return;
    if( !eventTime ) Simulator::self()->addEvent( 1000000, this );   // 1 us
}

void WS2812::runEvent()
{
    m_current = supplyCurrent();
    double v = m_supplyV > 0.5 ? m_supplyV : 0.5;   // A load that draws m_current at this voltage
    m_load->setAdmit( m_current/v );
}

void WS2812::updateStep() { update(); }

void WS2812::initialize()
{
    m_current = 0;
    for( int i=0; i<m_leds; i++ ) m_led[i] = QColor( 0, 0, 0 );
    m_lastTime = 0;
    m_data = 0;
    m_word = 0;
    m_byte = 0;
    m_bit  = 7;
}

void WS2812::voltChanged()
{
    if( m_vdd->isConnected() )
    {
        double gnd = m_gnd->isConnected() ? m_gnd->getVoltage() : 0;
        if( fabs( m_vdd->getVoltage() - gnd - m_supplyV ) > 0.01 ) updateSupply();
        if( !m_powered ) return;

        double gndV = m_gnd->isConnected() ? m_gnd->getVoltage() : 0;
        double din = m_clkPin->getVoltage() - gndV;
        double high = 0.7*m_supplyV;
        if( din > 0.2*m_supplyV ){                     // In a pulse
            if( !m_inPulse ){ m_inPulse = true; m_reachedHigh = false; m_weakMax = 0; }
            if( din >= high ) m_reachedHigh = true;
            if( din > m_weakMax ) m_weakMax = din;
        }
        else if( m_inPulse ){                          // It ended
            m_inPulse = false;
            if( !m_reachedHigh && !m_weakWarned ){     // ...without ever being a high
                m_weakWarned = true;
                simWarning( idLabel(), QString("DIN only reaches %1 V, below the %2 V the strip needs "
                    "for a high (0.7 x VDD at %3 V), so it ignores the data. Drive it through a 5 V "
                    "buffer like the 74AHCT125.").arg( m_weakMax, 0, 'f', 2 ).arg( high, 0, 'f', 2 )
                    .arg( m_supplyV, 0, 'f', 2 ) );
            }
        }
    }
    updateClock();
    // Only edges count: callbacks from VDD and GND (the supply moving with the load) must not
    // restart the pulse timing
    if( m_clkState != Clock_Rising && m_clkState != Clock_Falling ) return;

    uint64_t CircTime = Simulator::self()->circTime();
    uint64_t time = CircTime - m_lastTime;
    m_lastTime = CircTime;

    if( m_clkState == Clock_Rising )    // Input Rising edge
    {
        if( time > m_RES*1e6 )             // Time >  -> Reset
        {
            m_data = 0;
            m_word = 0;
            m_byte = 0;
            m_bit  = 7;
        }
        else if(( time > (m_T1L-150)*1e3 )&&( time < (m_T0L+150)*1e3 )) // Valid L State Time
        {
            if( m_word >= m_leds ) setOut( true );
            else if( m_newWord )
            {
                if( m_lastHstate  ) { if( time < (m_T1L+150)*1e3 ) saveBit( 1 );} // Valid bit = 1
                else                  if( time > (m_T0L-150)*1e3 ) saveBit( 0 );  // Valid bit = 0
        }   }
        m_newWord = true;
    }
    else if( m_clkState == Clock_Falling )              // Input Falling edge
    {
        if( m_word >= m_leds ) setOut( false );
        else if(( time > (m_T0H-150)*1e3 )&&( time < (m_T1H+150)*1e3 )) // Valid H State Time
        {
            if     ( time > (m_T1H-150)*1e3 ) m_lastHstate = true;
            else                              m_lastHstate = false;

            if(( m_byte == 2 )&&( m_bit == 0 )) // Low time for last bit can be anything?
            {                                   // so save it here and skip saving
                saveBit( m_lastHstate );        // at next Rising Edge Using m_newWord
                m_newWord = false;
}   }   }   }

void WS2812::setOut( bool state )
{
    m_output->scheduleState( state, 0 );
    /// Simulator::self()->addEvent( 1, NULL );
}

void WS2812::saveBit( bool bit )
{
    if( bit ) m_data |=  (1 << m_bit);
    else      m_data &= ~(1 << m_bit);

    if( --m_bit < 0 )
    {
        m_rgb[ m_byte ] = m_data;
        m_data = 0;
        m_bit  = 7;

        if( ++m_byte > 2 )
        {
            QColor c( m_rgb[1], m_rgb[0], m_rgb[2] );
            if( c != m_led[ m_word ] ){ m_led[ m_word ] = c; currentChanged(); }
            m_byte = 0;
            m_word++;
}   }   }

void WS2812::setRows( int rows )
{
    if( rows == m_rows ) return;
    if( rows < 1 ) rows = 1;
    m_rows = rows;
    updateLeds();
}

void WS2812::setCols( int cols )
{
    if( cols == m_cols ) return;
    if( cols < 1 ) cols = 1;
    m_cols = cols;
    updateLeds();
}

void WS2812::updateLeds()
{
    m_leds = m_rows*m_cols;
    m_led.resize( m_leds );
    m_area = QRect( -7, -7, m_cols*12+2, m_rows*12+2 );
    m_output->setPos( 12*m_cols, 12*m_rows-12);
    Circuit::self()->update();
}

void WS2812::paint( QPainter* p, const QStyleOptionGraphicsItem* o, QWidget* w )
{
    Component::paint( p, o, w );

    p->setBrush( QColor(Qt::black) );
    p->drawRect( m_area );

    if( !m_hidden )
    {
        p->setBrush( QColor( *m_foreColor ) );
        QPointF points[3] = {
        QPointF( -9,-2 ),
        QPointF( -9+3,0 ),
        QPointF( -9, 2 )     };
        p->drawPolygon(points, 3);
    }
    QPen pen( Qt::black, 1.5, Qt::SolidLine, Qt::RoundCap, Qt::RoundJoin );
    p->setPen( pen );
    for( int row=0; row<m_rows; row++ ){
        for( int col=0; col<m_cols; col++ ){
            p->setBrush( m_led[row*m_cols+col] );
            p->drawEllipse( -6+col*12, -6+row*12, 12, 12 );
    }   }

    Component::paintSelected( p );
}
