/***************************************************************************
 *   Copyright (C) 2026 by SimulIDE contributors                           *
 *                                                                         *
 ***( see copyright.txt file at root folder )*******************************/

#include <QPainter>
#include <cmath>

#include "fuse.h"
#include "itemlibrary.h"
#include "simulator.h"
#include "simwarning.h"
#include "pin.h"

#include "doubleprop.h"

#define tr(str) simulideTr("Fuse",str)

static constexpr uint64_t kSamplePs = 20000000;   // Integrate the current every 20 us

Component* Fuse::construct( QString type, QString id )
{ return new Fuse( type, id ); }

LibraryItem* Fuse::libraryItem()
{
    return new LibraryItem(
        tr("Fuse"),
        "Resistors",
        "resistor.png",
        "Fuse",
        Fuse::construct );
}

Fuse::Fuse( QString type, QString id )
    : Comp2Pin( type, id )
    , eResistor( id )
{
    m_ePin[0] = m_pin[0];
    m_ePin[1] = m_pin[1];
    m_pin[0]->setLength( 4.4 );
    m_pin[1]->setLength( 4.4 );

    m_rated   = 2;
    m_i2t     = 1.6;
    m_coldRes = 0.05;
    m_heat = m_peak = 0;
    m_blown = m_shownBlown = false;
    eResistor::setResistance( m_coldRes );

    Simulator::self()->addToUpdateList( this );

    addPropGroup( { tr("Main"), {
        new DoubProp<Fuse>("Rated", tr("Rated current"), "A"
                          , this, &Fuse::rated, &Fuse::setRated ),
        new DoubProp<Fuse>("I2t", tr("Melting I²t (A²s)"), ""
                          , this, &Fuse::i2t, &Fuse::setI2t ),
        new DoubProp<Fuse>("Resistance", tr("Resistance"), "Ω"
                          , this, &Fuse::coldRes, &Fuse::setColdRes ),
    }, 0 } );
    setShowProp("Rated");
}
Fuse::~Fuse(){}

void Fuse::setColdRes( double r )
{
    m_coldRes = r > 1e-6 ? r : 1e-6;
    if( !m_blown ) eResistor::setResistance( m_coldRes );
}

void Fuse::initialize()   // No stamping here: the nodes aren't initialized yet
{
    m_heat = m_peak = 0;
    m_blown = false;
    m_admit = 1/m_coldRes;
}

void Fuse::stamp()
{
    eResistor::stamp();
    Simulator::self()->addEvent( kSamplePs, this );
}

void Fuse::runEvent()
{
    if( m_blown ) return;
    double i = fabs( m_pin[0]->getVoltage() - m_pin[1]->getVoltage() )/m_coldRes;
    if( i > m_peak ) m_peak = i;
    double dt = kSamplePs*1e-12;
    m_heat += (i*i - m_rated*m_rated)*dt;       // Heats above the rating, cools below
    if( m_heat < 0 ) m_heat = 0;
    if( m_heat >= m_i2t )
    {
        m_blown = true;
        eResistor::setAdmit( 0 );
        simWarning( idLabel(), QString("blew at %1 ms: %2 A through a %3 A fuse.")
                    .arg( Simulator::self()->circTime()/1e9, 0, 'f', 3 )
                    .arg( i, 0, 'f', 2 ).arg( m_rated ) );
        return;
    }
    Simulator::self()->addEvent( kSamplePs, this );
}

void Fuse::updateStep()
{
    if( m_blown != m_shownBlown ){ m_shownBlown = m_blown; update(); }
}

void Fuse::paint( QPainter* p, const QStyleOptionGraphicsItem* o, QWidget* w )
{
    Component::paint( p, o, w );
    p->setBrush( QColor( 235, 235, 225 ) );
    p->drawRoundedRect( m_area, 2, 2 );
    QPen pen = p->pen();
    pen.setWidthF( 1.2 );
    if( m_shownBlown ){                    // A broken element
        pen.setColor( QColor( 200, 30, 30 ) );
        p->setPen( pen );
        p->drawLine( QPointF(-8, 0 ), QPointF(-2, 0 ) );
        p->drawLine( QPointF( 2, 0 ), QPointF( 8, 0 ) );
        p->drawLine( QPointF(-2, 0 ), QPointF( 0,-2 ) );
        p->drawLine( QPointF( 2, 0 ), QPointF( 0, 2 ) );
    }else{
        p->setPen( pen );
        p->drawLine( QPointF(-8, 0 ), QPointF( 8, 0 ) );
    }
    Component::paintSelected( p );
}
