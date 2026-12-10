/***************************************************************************
 *   Copyright (C) 2026 by SimulIDE contributors                           *
 *                                                                         *
 ***( see copyright.txt file at root folder )*******************************/

#include <cstdio>

#include "simwarning.h"
#include "circuitwidget.h"

void simWarning( QString source, QString text )
{
    QString line = "WARNING "+source+": "+text.simplified();
    fprintf( stderr, "%s\n", line.toLocal8Bit().constData() );
    QMetaObject::invokeMethod( CircuitWidget::self(), [line](){
        CircuitWidget::self()->simDebugMessage( line );
    }, Qt::QueuedConnection );
}
