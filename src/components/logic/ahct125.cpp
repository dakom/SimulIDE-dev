/***************************************************************************
 *   Copyright (C) 2026 by SimulIDE contributors                           *
 *                                                                         *
 ***( see copyright.txt file at root folder )*******************************/

#include <QPainter>
#include <cmath>

#include "ahct125.h"
#include "itemlibrary.h"
#include "simulator.h"
#include "circuit.h"
#include "iopin.h"
#include "pin.h"

#include "doubleprop.h"

#define tr(str) simulideTr("Ahct125",str)

static constexpr double kPowerOnV = 2.0;   // Below this VCC the outputs stay off
static constexpr double kOutImp   = 40;    // Ω: about 0.5 V drop at the rated 8 mA (datasheet VOH)

Component* Ahct125::construct( QString type, QString id )
{ return new Ahct125( type, id ); }

LibraryItem* Ahct125::libraryItem()
{
    return new LibraryItem(
        tr("74AHCT125 (quad 3-state buffer)"),
        "Gates",
        "ic2.png",
        "74AHCT125",
        Ahct125::construct );
}

Ahct125::Ahct125( QString type, QString id )
       : Component( type, id )
       , eElement( id )
{
    m_area = QRect(-16,-32, 32, 64 );
    m_inHighV = 2.0;
    m_inLowV  = 0.8;
    m_tpd     = 5000;
    m_vccV    = 0;
    m_powered = false;

    // DIP-14: pin n at the left (1..7, top down) or right (8..14, bottom up)
    auto pos = []( int n ){
        return n <= 7 ? QPoint(-24, -24+8*(n-1) ) : QPoint( 24, -24+8*(14-n) );
    };
    auto angle = []( int n ){ return n <= 7 ? 180 : 0; };

    m_pin.resize( 14 );
    struct { int oe, a, y; } unit[4] = { {1,2,3}, {4,5,6}, {10,9,8}, {13,12,11} };
    for( int u=0; u<4; ++u )
    {
        QString n = QString::number( u+1 );
        int pins[3] = { unit[u].oe, unit[u].a, unit[u].y };
        IoPin* io[3];
        for( int k=0; k<3; ++k ){
            int p = pins[k];
            io[k] = new IoPin( angle(p), pos(p), id+"-Pin"+QString::number( p ), p-1, this, k < 2 ? input : output );
            m_pin[p-1] = io[k];
        }
        m_oe[u] = io[0]; m_oe[u]->setLabelText( "~"+n+"OE" );
        m_a[u]  = io[1]; m_a[u]->setLabelText( n+"A" );
        m_y[u]  = io[2]; m_y[u]->setLabelText( n+"Y" );
        m_y[u]->setOutputImp( kOutImp );
        m_enabled[u] = false;
    }
    m_pin[6]  = m_gnd = new Pin( angle(7),  pos(7),  id+"-Pin7",  6,  this );
    m_gnd->setLabelText("GND");
    m_pin[13] = m_vcc = new Pin( angle(14), pos(14), id+"-Pin14", 13, this );
    m_vcc->setLabelText("VCC");
    updateThresholds();

    addPropGroup( { tr("Electric"), {
        new DoubProp<Ahct125>("Input_High_V", tr("Low to High Threshold"), "V"
                             , this, &Ahct125::inputHighV, &Ahct125::setInputHighV ),
        new DoubProp<Ahct125>("Input_Low_V", tr("High to Low Threshold"), "V"
                             , this, &Ahct125::inputLowV, &Ahct125::setInputLowV ),
        new DoubProp<Ahct125>("Tpd", tr("Propagation delay"), "s"
                             , this, &Ahct125::propDelay, &Ahct125::setPropDelay ),
    }, 0 } );
}
Ahct125::~Ahct125(){}

void Ahct125::updateThresholds()
{
    for( int u=0; u<4; ++u ){
        m_a[u]->setInputHighV( m_inHighV );   m_a[u]->setInputLowV( m_inLowV );
        m_oe[u]->setInputHighV( m_inHighV );  m_oe[u]->setInputLowV( m_inLowV );
    }
}

void Ahct125::stamp()
{
    for( int u=0; u<4; ++u ){
        m_a[u]->changeCallBack( this );
        m_oe[u]->changeCallBack( this );
        m_y[u]->setStateZ( true );
        m_enabled[u] = false;
    }
    if( m_vcc->isConnected() ) m_vcc->changeCallBack( this );
    if( m_gnd->isConnected() ) m_gnd->changeCallBack( this );
    m_vccV = 0;
    m_powered = false;
}

void Ahct125::voltChanged()
{
    double gnd = m_gnd->isConnected() ? m_gnd->getVoltage() : 0;
    double vcc = m_vcc->isConnected() ? m_vcc->getVoltage() : 0;
    if( fabs( vcc - gnd - m_vccV ) > 0.01 )   // The supply: VCC - GND
    {
        m_vccV = vcc - gnd;
        m_powered = m_vccV >= kPowerOnV;
        for( int u=0; u<4; ++u ){
            m_y[u]->setOutHighV( vcc );
            m_y[u]->setOutLowV( gnd );
            m_y[u]->setOutState( m_y[u]->getOutState() );   // At the new levels
        }
    }
    update4();
}

void Ahct125::update4()
{
    for( int u=0; u<4; ++u )
    {
        bool enabled = m_powered && !m_oe[u]->getInpState();   // ~OE low: driving
        if( enabled != m_enabled[u] ){
            m_enabled[u] = enabled;
            m_y[u]->setStateZ( !enabled );
        }
        if( enabled ) m_y[u]->scheduleState( m_a[u]->getInpState(), m_tpd );
    }
}

void Ahct125::paint( QPainter* p, const QStyleOptionGraphicsItem* o, QWidget* w )
{
    Component::paint( p, o, w );
    p->setBrush( QColor( 50, 50, 70 ) );
    p->drawRoundedRect( m_area, 1, 1 );
    p->setBrush( QColor( 200, 200, 200 ) );
    p->drawChord( QRectF(-5,-37, 10, 10 ), -180*16, 180*16 );   // Pin 1 notch

    QFont font = p->font();
    font.setPixelSize( 5 );
    p->setFont( font );
    p->setPen( QColor( 230, 230, 230 ) );
    p->save();
    p->rotate(-90);
    p->drawText( QRectF(-30,-4, 60, 8 ), Qt::AlignCenter, "74AHCT125" );
    p->restore();

    Component::paintSelected( p );
}
