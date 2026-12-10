/***************************************************************************
 *   Copyright (C) 2026 by SimulIDE contributors                           *
 *                                                                         *
 ***( see copyright.txt file at root folder )*******************************/

#pragma once

#include "component.h"
#include "e-element.h"

class LibraryItem;
class IoPin;
class Pin;

// SN74AHCT125: quad buffer with 3-state outputs, active-low output enables, DIP-14.
// TI datasheet (SCLS263): VCC 4.5..5.5 V; TTL inputs, VIH 2.0 V, VIL 0.8 V, so a 3.3 V signal
// drives it; outputs swing rail to rail at VCC; tpd about 5 ns at 5 V.
// Pins: 1OE 1A 1Y 2OE 2A 2Y GND | 3Y 3A 3OE 4Y 4A 4OE VCC (1..7 down the left, 8..14 up the right).
// Below about 2 V on VCC the outputs are off (high impedance).
class Ahct125 : public Component, public eElement
{
    public:
        Ahct125( QString type, QString id );
        ~Ahct125();

 static Component* construct( QString type, QString id );
 static LibraryItem* libraryItem();

        void stamp() override;
        void voltChanged() override;

        double inputHighV() { return m_inHighV; }
        void setInputHighV( double v ) { m_inHighV = v; updateThresholds(); }
        double inputLowV() { return m_inLowV; }
        void setInputLowV( double v ) { m_inLowV = v; updateThresholds(); }
        double propDelay() { return m_tpd*1e-12; }
        void setPropDelay( double s ) { m_tpd = s > 0 ? (uint64_t)(s*1e12) : 0; }

        void paint( QPainter* p, const QStyleOptionGraphicsItem* o, QWidget* w ) override;

    private:
        void updateThresholds();
        void update4();

        IoPin* m_a[4];
        IoPin* m_oe[4];
        IoPin* m_y[4];
        Pin* m_vcc;
        Pin* m_gnd;

        double m_inHighV;
        double m_inLowV;
        uint64_t m_tpd;        // ps
        double m_vccV;
        bool m_powered;
        bool m_enabled[4];
};
