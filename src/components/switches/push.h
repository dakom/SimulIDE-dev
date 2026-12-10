/***************************************************************************
 *   Copyright (C) 2016 by Santiago González                               *
 *                                                                         *
 ***( see copyright.txt file at root folder )*******************************/

#pragma once

#include "push_base.h"

class LibraryItem;
class InputScript;

class Push : public PushBase
{
    public:
        Push( QString type, QString id );
        ~Push();

        void stamp() override;

        QString script();
        void setScript( QString s );

        void  SetupSwitches( int poles, int throws ) override;

 static Component* construct( QString type, QString id );
 static LibraryItem* libraryItem();

        void paint( QPainter* p, const QStyleOptionGraphicsItem* option, QWidget* widget ) override;

    private:
        void scriptAction( QString action );

        InputScript* m_script;
};
