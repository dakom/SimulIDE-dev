/***************************************************************************
 *   Copyright (C) 2026 by SimulIDE contributors                           *
 *                                                                         *
 ***( see copyright.txt file at root folder )*******************************/

#pragma once

#include "component.h"
#include "e-element.h"

class LibraryItem;
class QToolButton;
class QGraphicsProxyWidget;
class CustomDial;
class ContactBounce;
class InputScript;
class eResistor;
class eLed;
class ePin;

// A mechanical quadrature rotary encoder with an RGB light and a push switch, like SparkFun's
// RGB illuminated encoders (COM-15141): passive contacts, no supply.
//   A, C, B:        A and B close to the common C in quadrature (A leads clockwise).
//   R, G, B, +:     common-anode RGB LED; the push switch closes SW to +.
// At a detent A and B are both open (and, with 2 edges per detent, every other detent both
// closed). Contacts can bounce. A script turns and presses it, for headless tests.
class RotaryEncoder : public Component, public eElement
{
    public:
        RotaryEncoder( QString type, QString id );
        ~RotaryEncoder();

 static Component* construct( QString type, QString id );
 static LibraryItem* libraryItem();

        void stamp() override;
        void updateStep() override;
        void runEvent() override;

        int  detents() { return m_detents; }
        void setDetents( int d );

        int  edgesPerDetent() { return m_edges; }
        void setEdgesPerDetent( int e );

        double turnTime() { return m_turnTime; }
        void setTurnTime( double t ) { m_turnTime = t > 0 ? t : 1e-3; }

        double bounceTime();
        void setBounceTime( double t );
        int  bounces();
        void setBounces( int n );

        QString script();
        void setScript( QString s );

        void paint( QPainter* p, const QStyleOptionGraphicsItem* o, QWidget* w ) override;

    private:
        void turn( int edges, uint64_t stepPs );  // Queue quadrature edges (sign: direction)
        void applyPhase();
        void scriptAction( QString action );
        void setContact( eResistor* res, bool closed );

        int m_detents;
        int m_edges;          // Quadrature edges per detent: 1, 2 or 4
        double m_turnTime;    // Script: seconds per detent

        int m_phase;          // 0..3: A closed in 1,2; B closed in 2,3
        int m_pending;        // Edges still to make (sign: direction)
        uint64_t m_stepPs;    // Time between them

        int  m_prevDial;
        bool m_swChanged;
        bool m_swPressed;

        double m_bright[3];

        CustomDial* m_dial;
        QGraphicsProxyWidget* m_proxy;
        QToolButton* m_button;
        QGraphicsProxyWidget* m_proxyButton;

        eResistor* m_resA;
        eResistor* m_resB;
        eResistor* m_resSw;
        ContactBounce* m_bounceA;
        ContactBounce* m_bounceB;
        ContactBounce* m_bounceSw;
        eLed* m_led[3];
        std::vector<ePin*> m_innerPins;   // Our elements' pins: m_innerPins[i] goes to m_pin[m_pinOf[i]]
        std::vector<int>   m_pinOf;

        InputScript* m_script;
};
