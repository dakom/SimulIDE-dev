/***************************************************************************
 *   Copyright (C) 2026 by SimulIDE contributors                           *
 *                                                                         *
 ***( see copyright.txt file at root folder )*******************************/

#include "esp32stub.h"
#include "esp32s3.h"

Esp32Stub::Esp32Stub( Esp32S3* chip, QString name, QString what, uint32_t base, uint32_t size,
                      QList<uint32_t> quiet )
         : Esp32Module( chip, name, base, size )
{
    m_what = what;
    for( uint32_t addr : quiet ) m_quiet.append( addr - base );
    reset();
}

void Esp32Stub::reset()
{
    m_quietValue.clear();
    for( int i=0; i<m_quiet.size(); ++i ) m_quietValue.append( 0 );
}

void Esp32Stub::warn( uint32_t offset )   // Once per run and name (Esp32S3::warning)
{
    if( m_chip->warned( m_name ) ) return;   // Firmware touches it thousands of times
    m_chip->warning( m_name, QString("The firmware uses the %1 (%2, register 0x%3), which isn't simulated. "
                                     "Its registers read 0 and ignore writes, so code waiting on it may hang.")
                             .arg( m_name, m_what ).arg( m_base + offset, 8, 16, QChar('0') ) );
}

uint32_t Esp32Stub::read( uint32_t offset )
{
    int q = m_quiet.indexOf( offset );
    if( q >= 0 ) return m_quietValue.at( q );
    warn( offset );
    return 0;
}

void Esp32Stub::write( uint32_t offset, uint32_t value )
{
    int q = m_quiet.indexOf( offset );
    if( q >= 0 ){ m_quietValue[q] = value; return; }
    warn( offset );
}
