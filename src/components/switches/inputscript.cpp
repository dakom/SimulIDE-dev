/***************************************************************************
 *   Copyright (C) 2026 by SimulIDE contributors                           *
 *                                                                         *
 ***( see copyright.txt file at root folder )*******************************/

#include <algorithm>
#include <QRegularExpression>
#include <QDebug>

#include "inputscript.h"
#include "simulator.h"

InputScript::InputScript( QString id, std::function<void(QString)> action )
           : eElement( id )
{
    m_action = action;
    m_next = 0;
}
InputScript::~InputScript(){}

bool InputScript::parse( QString script, std::vector<std::pair<uint64_t,QString>>* items, QString* error )
{
    static const QRegularExpression item("^\\s*([0-9]*\\.?[0-9]+)\\s*(s|ms|us|µs)\\s+(\\S+)\\s*$");
    items->clear();
    for( QString part : script.split( QRegularExpression("[;,]"), Qt::SkipEmptyParts ) )
    {
        if( part.trimmed().isEmpty() ) continue;
        QRegularExpressionMatch m = item.match( part );
        if( !m.hasMatch() ){
            *error = "can't read \""+part.trimmed()+"\" (expected \"<time><s|ms|us> <action>\")";
            return false;
        }
        double t = m.captured(1).toDouble();
        QString unit = m.captured(2);
        double scale = unit == "s" ? 1e12 : unit == "ms" ? 1e9 : 1e6;
        items->push_back( { (uint64_t)(t*scale + 0.5), m.captured(3) } );
    }
    std::stable_sort( items->begin(), items->end(),
                      []( const std::pair<uint64_t,QString>& a, const std::pair<uint64_t,QString>& b ){ return a.first < b.first; } );
    return true;
}

void InputScript::stamp()
{
    m_next = 0;
    m_items.clear();
    if( m_script.trimmed().isEmpty() ) return;

    QString error;
    if( !parse( m_script, &m_items, &error ) ){
        qDebug() << "Error: script of" << m_elmId << ":" << error;
        m_items.clear();
        return;
    }
    schedule();
}

void InputScript::schedule()  // Time 0 means "no event" to the simulator, and it starts at 1
{
    if( m_next >= m_items.size() ) return;
    uint64_t t = std::max( m_items[m_next].first, Simulator::self()->circTime()+1 );
    Simulator::self()->addEventAt( t, this );
}

void InputScript::runEvent()
{
    while( m_next < m_items.size() && m_items[m_next].first <= Simulator::self()->circTime() )
        m_action( m_items[m_next++].second );

    schedule();
}
