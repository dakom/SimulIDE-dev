/***************************************************************************
 *   Copyright (C) 2026 by SimulIDE contributors                           *
 *                                                                         *
 ***( see copyright.txt file at root folder )*******************************/

#include <QPainter>
#include <QGraphicsProxyWidget>
#include <QToolButton>
#include <QDebug>

#include "rotaryencoder.h"
#include "contactbounce.h"
#include "inputscript.h"
#include "customdial.h"
#include "custombutton.h"
#include "itemlibrary.h"
#include "simulator.h"
#include "circuit.h"
#include "circuitwidget.h"
#include "e-resistor.h"
#include "e-led.h"
#include "e-pin.h"
#include "pin.h"

#include "intprop.h"
#include "doubleprop.h"
#include "stringprop.h"

#define tr(str) simulideTr("RotaryEncoder",str)

enum { PIN_A=0, PIN_C, PIN_B, PIN_R, PIN_G, PIN_SW, PIN_BL, PIN_PLUS, NUM_PINS };

static constexpr double kClosedAdmit = 1e3;    // Contact: 1 mΩ, like MechContact

Component* RotaryEncoder::construct( QString type, QString id )
{ return new RotaryEncoder( type, id ); }

LibraryItem* RotaryEncoder::libraryItem()
{
    return new LibraryItem(
        tr("Rotary Encoder (mechanical)"),
        "Switches",
        "ky-040.png",
        "RotaryEncoder",
        RotaryEncoder::construct );
}

RotaryEncoder::RotaryEncoder( QString type, QString id )
             : Component( type, id )
             , eElement( id )
{
    m_graphical = true;
    m_area = QRect(-24,-28, 48, 56 );

    m_detents  = 24;
    m_edges    = 4;
    m_turnTime = 10e-3;
    m_phase    = 0;
    m_pending  = 0;
    m_stepPs   = 0;
    m_prevDial = 0;
    m_swChanged = false;
    m_swPressed = false;
    for( double& b : m_bright ) b = 0;

    m_dial = new CustomDial();
    m_dial->setFixedSize( 36, 36 );
    m_dial->setWrapping( true );
    m_dial->setSingleStep( 1 );
    m_dial->setMinimum( 0 );
    setDetents( 24 );
    m_proxy = Circuit::self()->addWidget( m_dial );
    m_proxy->setParentItem( this );
    m_proxy->setPos(-18,-22 );

    m_button = new CustomButton();
    m_button->setMaximumSize( 10, 10 );
    m_button->setGeometry(-10,-10, 10, 10 );
    m_proxyButton = Circuit::self()->addWidget( m_button );
    m_proxyButton->setParentItem( this );
    m_proxyButton->setPos( 11, 15 );
    QObject::connect( m_button, &QToolButton::pressed,  [=](){ m_swPressed = true;  m_swChanged = true; } );
    QObject::connect( m_button, &QToolButton::released, [=](){ m_swPressed = false; m_swChanged = true; } );

    // Pins: A C B along the bottom, R G SW B + along the top
    m_pin.resize( NUM_PINS );
    struct { int n; int x; bool top; const char* label; QColor color; } pins[] = {
        { PIN_A,   -8, false, "A",  QColor() },
        { PIN_C,    0, false, "C",  QColor() },
        { PIN_B,    8, false, "B",  QColor() },
        { PIN_R,  -16, true,  "R",  QColor( 180, 0, 0 ) },
        { PIN_G,   -8, true,  "G",  QColor( 0, 120, 0 ) },
        { PIN_SW,   0, true,  "SW", QColor() },
        { PIN_BL,   8, true,  "B",  QColor( 0, 0, 160 ) },
        { PIN_PLUS,16, true,  "+",  QColor() },
    };
    for( auto& p : pins ){
        Pin* pin = new Pin( p.top ? 90 : 270, QPoint( p.x, p.top ? -36 : 36 )
                          , id+"-Pin"+QString::number( p.n ), p.n, this );
        pin->setLabelText( p.label );
        if( p.color.isValid() ) pin->setColor( p.color );
        m_pin[p.n] = pin;
    }

    // Inner elements, each end on a pin of its own, joined to our pins at stamp
    auto innerPin = [&]( QString pid, int n, int pinN ){
        ePin* ep = new ePin( pid, n );
        m_innerPins.push_back( ep );
        m_pinOf.push_back( pinN );
        return ep;
    };
    auto contact = [&]( QString name, int pin0, int pin1 ){
        eResistor* res = new eResistor( id+"-"+name );
        res->setEpin( 0, innerPin( id+"-"+name+"-ePin0", 0, pin0 ) );
        res->setEpin( 1, innerPin( id+"-"+name+"-ePin1", 1, pin1 ) );
        res->setAdmit( 0 );
        return res;
    };
    m_resA  = contact("contactA",  PIN_A,  PIN_C );
    m_resB  = contact("contactB",  PIN_B,  PIN_C );
    m_resSw = contact("contactSW", PIN_SW, PIN_PLUS );
    m_bounceA  = new ContactBounce( id+"-bounceA",  [this]( bool c ){ setContact( m_resA,  c ); } );
    m_bounceB  = new ContactBounce( id+"-bounceB",  [this]( bool c ){ setContact( m_resB,  c ); } );
    m_bounceSw = new ContactBounce( id+"-bounceSW", [this]( bool c ){ setContact( m_resSw, c ); } );

    const int cathode[3] = { PIN_R, PIN_G, PIN_BL };
    for( int i=0; i<3; ++i ){
        QString ledId = id+"-led"+QString::number( i );
        m_led[i] = new eLed( ledId );
        m_led[i]->setEpin( 0, innerPin( ledId+"-ePin0", 0, PIN_PLUS ) );    // Anode
        m_led[i]->setEpin( 1, innerPin( ledId+"-ePin1", 1, cathode[i] ) );
        if( i > 0 ) m_led[i]->setThreshold( 3.0 );   // Green and blue: higher forward voltage
    }

    m_script = new InputScript( id+"-script", [this]( QString a ){ scriptAction( a ); } );

    Simulator::self()->addToUpdateList( this );

    addPropGroup( { tr("Main"), {
        new IntProp<RotaryEncoder>("Detents", tr("Detents per turn"), ""
                                  , this, &RotaryEncoder::detents, &RotaryEncoder::setDetents, 0, "uint" ),
        new IntProp<RotaryEncoder>("EdgesPerDetent", tr("Edges per detent (1, 2, 4)"), ""
                                  , this, &RotaryEncoder::edgesPerDetent, &RotaryEncoder::setEdgesPerDetent, 0, "uint" ),
    }, 0 } );
    addPropGroup( { tr("Bounce"), {
        new DoubProp<RotaryEncoder>("BounceTime", tr("Bounce time (0: none)"), "s"
                                   , this, &RotaryEncoder::bounceTime, &RotaryEncoder::setBounceTime ),
        new IntProp <RotaryEncoder>("Bounces", tr("Bounces"), ""
                                   , this, &RotaryEncoder::bounces, &RotaryEncoder::setBounces, 0, "uint" ),
    }, 0 } );
    addPropGroup( { tr("Test"), {
        new StrProp <RotaryEncoder>("Script", tr("Script (e.g. 10ms +3; 100ms -1; 200ms press)"), ""
                                   , this, &RotaryEncoder::script, &RotaryEncoder::setScript ),
        new DoubProp<RotaryEncoder>("TurnTime", tr("Script: time per detent"), "s"
                                   , this, &RotaryEncoder::turnTime, &RotaryEncoder::setTurnTime ),
    }, 0 } );
}
RotaryEncoder::~RotaryEncoder()
{
    delete m_script;
    delete m_bounceA;
    delete m_bounceB;
    delete m_bounceSw;
    delete m_resA;
    delete m_resB;
    delete m_resSw;
    for( eLed* led : m_led ) delete led;
    for( ePin* ep : m_innerPins ) delete ep;
}

void RotaryEncoder::setDetents( int d )
{
    if( d < 1 ) d = 1;
    m_detents = d;
    m_dial->setMaximum( d-1 );
    m_dial->setValue( 0 );
    m_prevDial = 0;
}

void RotaryEncoder::setEdgesPerDetent( int e )
{
    if     ( e <= 1 ) e = 1;
    else if( e <= 2 ) e = 2;
    else              e = 4;
    m_edges = e;
}

double RotaryEncoder::bounceTime() { return m_bounceA->bounceTime(); }
void RotaryEncoder::setBounceTime( double t )
{
    m_bounceA->setBounceTime( t );
    m_bounceB->setBounceTime( t );
    m_bounceSw->setBounceTime( t );
}
int  RotaryEncoder::bounces() { return m_bounceA->bounces(); }
void RotaryEncoder::setBounces( int n )
{
    m_bounceA->setBounces( n );
    m_bounceB->setBounces( n );
    m_bounceSw->setBounces( n );
}

QString RotaryEncoder::script() { return m_script->script(); }
void RotaryEncoder::setScript( QString s ) { m_script->setScript( s ); }

void RotaryEncoder::setContact( eResistor* res, bool closed )
{
    res->setAdmit( closed ? kClosedAdmit : 0 );
}

void RotaryEncoder::stamp()
{
    for( size_t i=0; i<m_innerPins.size(); ++i )
        m_innerPins[i]->setEnode( m_pin[ m_pinOf[i] ]->getEnode() );

    m_phase   = 0;
    m_pending = 0;
    m_prevDial = m_dial->value();
    m_swPressed = m_button->isDown();
    m_swChanged = false;
    m_bounceA->reset( false );
    m_bounceB->reset( false );
    m_bounceSw->reset( m_swPressed );
}

void RotaryEncoder::turn( int edges, uint64_t stepPs )
{
    if( edges == 0 ) return;
    m_pending += edges;
    m_stepPs = stepPs ? stepPs : 1;
    if( !eventTime ) Simulator::self()->addEvent( m_stepPs, this );
}

void RotaryEncoder::runEvent()
{
    if( m_pending == 0 ) return;
    int dir = m_pending > 0 ? 1 : -1;
    m_pending -= dir;
    m_phase = (m_phase + dir) & 3;
    applyPhase();
    if( m_pending ) Simulator::self()->addEvent( m_stepPs, this );
}

void RotaryEncoder::applyPhase()
{
    m_bounceA->set( m_phase == 1 || m_phase == 2 );
    m_bounceB->set( m_phase == 2 || m_phase == 3 );
}

void RotaryEncoder::scriptAction( QString action )  // Runs in the simulation: no widgets here
{
    uint64_t perDetent = (uint64_t)(m_turnTime*1e12);
    if( action == "press" || action == "release" ){
        m_bounceSw->set( action == "press" );
        return;
    }
    bool ok = false;
    int detents = 0;
    if     ( action == "cw"  ){ detents =  1; ok = true; }
    else if( action == "ccw" ){ detents = -1; ok = true; }
    else if( action.startsWith('+') || action.startsWith('-') ) detents = action.toInt( &ok );
    if( !ok ){
        qDebug() << "Error: script of" << m_id << ": unknown action" << action
                 << "(+N, -N, cw, ccw, press, release)";
        return;
    }
    turn( detents*m_edges, perDetent/m_edges );
}

void RotaryEncoder::updateStep()
{
    int val = m_dial->value();
    if( val != m_prevDial )   // Turned in the GUI: spread its edges over this frame
    {
        int delta = val - m_prevDial;
        if     ( delta >  m_detents/2 ) delta -= m_detents;   // Wrapped
        else if( delta < -m_detents/2 ) delta += m_detents;
        m_prevDial = val;
        int edges = delta*m_edges;
        turn( edges, Simulator::self()->psPerFrame()/std::abs( edges ) );
    }
    if( m_swChanged ){
        m_swChanged = false;
        m_bounceSw->set( m_swPressed );
    }

    bool changed = false;
    for( int i=0; i<3; ++i ){
        m_led[i]->updateBright();
        double b = m_led[i]->brightness();
        if( b > 1 ) b = 1;
        if( b != m_bright[i] ){ m_bright[i] = b; changed = true; }
    }
    if( changed ) update();
}

void RotaryEncoder::paint( QPainter* p, const QStyleOptionGraphicsItem* o, QWidget* w )
{
    Component::paint( p, o, w );

    p->setBrush( QColor( 58, 60, 52 ) );
    p->drawRoundedRect( m_area, 2, 2 );

    // The light, as a ring around the knob
    QColor light( 40+215*m_bright[0], 40+215*m_bright[1], 40+215*m_bright[2] );
    p->setPen( Qt::NoPen );
    p->setBrush( light );
    p->drawEllipse( QRectF(-21,-25, 42, 42 ) );

    Component::paintSelected( p );
}
