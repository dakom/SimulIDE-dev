/***************************************************************************
 *   Copyright (C) 2016 by Santiago González                               *
 *                                                                         *
 ***( see copyright.txt file at root folder )*******************************/

#pragma once

#include "e-clocked_device.h"
#include "component.h"

class LibraryItem;
class Pin;
class ePin;
class eResistor;

class WS2812 : public Component, public eClockedDevice
{
    public:
        WS2812( QString type, QString id );
        ~WS2812();

 static Component* construct( QString type, QString id );
 static LibraryItem *libraryItem();

        int  rows() { return m_rows; }
        void setRows( int rows );

        int  cols() { return m_cols; }
        void setCols( int cols );

        int resetPulse() { return m_RES; }
        void setResetPulse( int r ) { m_RES = r; }

        int t0H() { return m_T0H; }
        void setT0H( int t0h ) { m_T0H = t0h; }

        int t0L() { return m_T0L; }
        void setT0L( int t0l ) { m_T0L = t0l; }

        int t1H() { return m_T1H; }
        void setT1H( int t1h ) { m_T1H = t1h; }

        int t1L() { return m_T1L; }
        void setT1L( int t1l ) { m_T1L = t1l; }

        double idleCurrent() { return m_idleCurrent; }
        void setIdleCurrent( double c ) { m_idleCurrent = c > 0 ? c : 0; }

        double channelCurrent() { return m_chanCurrent; }
        void setChannelCurrent( double c ) { m_chanCurrent = c > 0 ? c : 0; }

        double supplyCurrent();        // Drawn now (A), 0 without a supply

        virtual void initialize() override;
        virtual void stamp() override;
        virtual void updateStep() override;
        virtual void voltChanged() override;
        virtual void runEvent() override;       // Applies the supply current

        virtual void paint( QPainter* p, const QStyleOptionGraphicsItem* o, QWidget* w ) override;

    private:
        void setOut( bool state );
        void saveBit( bool bit );
        void updateLeds();
        void updateSupply();
        void currentChanged();

        int m_state;
        int m_word;
        int m_byte;
        int m_bit;
        int m_data;

        int m_rows;
        int m_cols;
        int m_leds;

        uint64_t m_RES;
        uint64_t m_T0H;
        uint64_t m_T0L;
        uint64_t m_T1H;
        uint64_t m_T1L;

        double m_stepsPerus;

        bool m_lastHstate;
        bool m_newWord;

        uint64_t m_lastTime;

        std::vector<int> m_rgb;
        std::vector<QColor> m_led;

        IoPin* m_output;

        // Power: with VDD connected the strip needs 3.5 V or more, switches its input at
        // 0.7/0.3 VDD and drives DOUT at VDD, and draws current from VDD to GND. With VDD
        // unconnected it works as before (an ideal supply: 2.5 V threshold, 5 V out, no current).
        Pin* m_vdd;
        Pin* m_gnd;
        eResistor* m_load;
        ePin* m_loadPin[2];
        bool   m_powered;
        double m_supplyV;
        double m_idleCurrent;          // A per LED
        double m_chanCurrent;          // A per colour channel at full brightness
        double m_current;              // A drawn at the colours shown

        // DIN pulses that rise but never reach the high threshold (3.3 V data on a 5 V strip)
        bool   m_inPulse;
        bool   m_reachedHigh;
        double m_weakMax;
        bool   m_weakWarned;
};
