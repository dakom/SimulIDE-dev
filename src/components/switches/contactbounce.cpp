/***************************************************************************
 *   Copyright (C) 2026 by SimulIDE contributors                           *
 *                                                                         *
 ***( see copyright.txt file at root folder )*******************************/

#include <algorithm>
#include <QHash>

#include "contactbounce.h"
#include "simulator.h"

ContactBounce::ContactBounce( QString id, std::function<void(bool)> apply )
             : eElement( id )
{
    m_apply  = apply;
    m_time   = 0;
    m_count  = 3;
    m_target = -1;
    m_state  = false;
    m_next   = 0;
}
ContactBounce::~ContactBounce(){}

void ContactBounce::initialize()
{
    m_target = -1;
    m_toggles.clear();
    m_next = 0;
    m_rng.seed( qHash( m_elmId ) );
}

void ContactBounce::reset( bool closed )
{
    Simulator::self()->cancelEvents( this );
    m_toggles.clear();
    m_next   = 0;
    m_target = closed;
    m_state  = closed;
    m_apply( closed );
}

void ContactBounce::set( bool closed )
{
    if( m_target == (int)closed ) return;

    Simulator* sim = Simulator::self();
    if( m_time <= 0 || m_count <= 0 || !sim->isRunning() ){ reset( closed ); return; }

    sim->cancelEvents( this );
    m_target = closed;
    m_state  = closed;          // First touch (or break)
    m_apply( closed );

    // 2*count toggles at random moments within the bounce time: an even number,
    // so the contact ends in its new state
    uint64_t span = (uint64_t)(m_time*1e12);
    if( span < 2 ) span = 2;
    std::uniform_int_distribution<uint64_t> dist( 1, span );
    uint64_t now = sim->circTime();
    m_toggles.resize( 2*m_count );
    for( uint64_t& t : m_toggles ) t = now + dist( m_rng );
    std::sort( m_toggles.begin(), m_toggles.end() );
    m_next = 0;
    sim->addEventAt( m_toggles[0], this );
}

void ContactBounce::runEvent()
{
    if( m_next >= m_toggles.size() ) return;
    m_state = !m_state;
    m_apply( m_state );

    uint64_t now = m_toggles[ m_next++ ];
    while( m_next < m_toggles.size() && m_toggles[m_next] <= now )  // Same instant: cancels out
    {
        m_state = !m_state;
        m_apply( m_state );
        m_next++;
    }
    if( m_next < m_toggles.size() ) Simulator::self()->addEventAt( m_toggles[m_next], this );
    else if( m_state != (bool)m_target ){ m_state = m_target; m_apply( m_state ); }
}
