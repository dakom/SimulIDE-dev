/***************************************************************************
 *   Copyright (C) 2026 by SimulIDE contributors                           *
 *                                                                         *
 ***( see copyright.txt file at root folder )*******************************/

#include "esp32pin.h"
#include "simulator.h"
#include "esp32module.h"

// Datasheet Table 5-4: VIH min 0.75*VDD, VIL max 0.25*VDD, VOH min 0.8*VDD, VOL max 0.1*VDD.
// Output resistance from the drive strength: at VOH = 0.8*VDD the pad still sources its rated
// current, so R = 0.2*VDD / I. FUN_DRV 0..3 = 5/10/20/40 mA (GPIO17/18: 5/20/10/40 mA).

Esp32Pin::Esp32Pin( int angle, const QPoint pos, QString id, int gpio, Component* parent )
        : IoPin( angle, pos, id, 0, parent, input )
{
    m_gpio = gpio;
    m_inpHighV = 0.75*kVdd;
    m_inpLowV  = 0.25*kVdd;
    m_outHighV = kVdd;
    m_outLowV  = 0;
    setInputImp( 66e6 );     // I_IH/I_IL: 50 nA max at 3.3 V
    resetPad();
}
Esp32Pin::~Esp32Pin(){}

void Esp32Pin::resetPad() // Datasheet Table 2-1, column "At Reset"
{
    int g = m_gpio;
    m_pullUp   = (g == 0) || (g >= 26 && g <= 32) || g == 43 || g == 44;
    m_pullDown = (g == 45) || (g == 46);
    m_inputEn  = (g <= 3) || (g >= 26 && g <= 32) || (g >= 43);
    m_outEn     = false;
    m_openDrain = false;
    m_outLevel  = false;
    m_periphOwned = false;
    m_traced = -1;
    setDrive( 2 );
}

void Esp32Pin::setDrive( int drv )
{
    static const double mA[4]     = { 5, 10, 20, 40 };
    static const double mA1718[4] = { 5, 20, 10, 40 };
    drv &= 3;
    double current = (m_gpio == 17 || m_gpio == 18) ? mA1718[drv] : mA[drv];
    m_outputImp = 0.2*kVdd/(current*1e-3);
}

void Esp32Pin::update()
{
    setPullup(   m_pullUp   ? kPullRes : 0 );   // IO_MUX pulls apply whoever drives the pad
    setPulldown( m_pullDown ? kPullRes : 0 );

    if( m_periphOwned ) return;  // The peripheral sets mode and level itself

    if( m_outEn ){
        pinMode_t mode = m_openDrain ? openCo : output;
        if( m_pinMode != mode ) setPinMode( mode );
        else                    IoPin::setOutputImp( m_outputImp );
        setOutState( m_outLevel );
    }
    else if( m_pinMode != input ) setPinMode( input );
}

void Esp32Pin::setOutState( bool high )
{
    IoPin::setOutState( high );
    if( !esp32Trace() || m_pinMode < openCo || (int)high == m_traced ) return;
    m_traced = high;
    if( Simulator::self()->isRunning() )
        qDebug().noquote() << "ESP32" << QString::number( Simulator::self()->circTime()/1e9, 'f', 6 )
                           << "ms" << "GPIO"+QString::number( m_gpio ) << (high ? "high" : "low");
}

bool Esp32Pin::readInput()
{
    if( !m_inputEn && !m_periphOwned ) return false;
    return getInpState();
}
