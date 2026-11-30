/***************************************************************************
 *   Copyright (C) 2026 by SimulIDE contributors                           *
 *                                                                         *
 ***( see copyright.txt file at root folder )*******************************/

#include <QDebug>

#include "esp32stub.h"
#include "esp32s3.h"
#include "circuitwidget.h"
#include "simulator.h"
#include "utils.h"

Esp32Stub::Esp32Stub( Esp32S3* chip, QString name, QString what, uint32_t base, uint32_t size )
         : Esp32Module( chip, name, base, size )
{
    m_what = what;
    m_warned = false;
}

void Esp32Stub::warn( uint32_t offset )
{
    if( m_warned ) return;
    m_warned = true;
    QString msg = QString("The firmware uses the %1 (%2, register 0x%3), which isn't simulated.\n"
                          "Its registers read 0 and ignore writes, so code waiting on it may hang.")
                  .arg( m_name, m_what ).arg( m_base + offset, 8, 16, QChar('0') );
    esp32Message( m_chip->idLabel(), msg );
}

uint32_t Esp32Stub::read( uint32_t offset )
{
    warn( offset );
    return 0;
}

void Esp32Stub::write( uint32_t offset, uint32_t )
{
    warn( offset );
}
