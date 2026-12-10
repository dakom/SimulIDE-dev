/***************************************************************************
 *   Copyright (C) 2026 by SimulIDE contributors                           *
 *                                                                         *
 ***( see copyright.txt file at root folder )*******************************/

#pragma once

#include "e-resistor.h"
#include "comp2pin.h"

class LibraryItem;

// A fuse: a small resistance that opens for good when it has taken too much current for too
// long. Melting follows the I²t rating: above the rated current, (I² - In²)·dt accumulates and
// the fuse blows when it reaches the melting I²t; below it, the element cools at the same
// rate. Defaults: a 2 A fast-acting 5x20 mm glass fuse (Littelfuse 217 series, about 1.6 A²s).
// A blown fuse stays open until the simulation restarts.
class Fuse : public Comp2Pin, public eResistor
{
    public:
        Fuse( QString type, QString id );
        ~Fuse();

 static Component* construct( QString type, QString id );
 static LibraryItem* libraryItem();

        void initialize() override;
        void stamp() override;
        void runEvent() override;
        void updateStep() override;

        double rated() { return m_rated; }
        void setRated( double i ) { m_rated = i > 0 ? i : 1e-3; }
        double i2t() { return m_i2t; }
        void setI2t( double e ) { m_i2t = e > 0 ? e : 1e-6; }
        double coldRes() { return m_coldRes; }
        void setColdRes( double r );

        bool blown() { return m_blown; }

        void paint( QPainter* p, const QStyleOptionGraphicsItem* o, QWidget* w ) override;

    private:
        double m_rated;      // A
        double m_i2t;        // A²s
        double m_coldRes;    // Ω
        double m_heat;       // A²s accumulated above the rating
        double m_peak;       // Highest current this run
        bool   m_blown;
        bool   m_shownBlown;
};
