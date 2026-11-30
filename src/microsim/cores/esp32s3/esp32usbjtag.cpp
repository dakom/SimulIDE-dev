/***************************************************************************
 *   Copyright (C) 2026 by SimulIDE contributors                           *
 *                                                                         *
 ***( see copyright.txt file at root folder )*******************************/

// ESP32-S3 TRM chapter 33 "USB Serial/JTAG Controller", register summary.

#include "esp32usbjtag.h"
#include "esp32s3.h"
#include "simulator.h"

enum {
    EP1 = 0x00, EP1_CONF = 0x04, INT_RAW = 0x08, INT_ST = 0x0C, INT_ENA = 0x10, INT_CLR = 0x14,
    FRAM_NUM = 0x24, DATE = 0x80,
};
enum { // EP1_CONF bits
    WR_DONE = 1<<0, IN_EP_DATA_FREE = 1<<1, OUT_EP_DATA_AVAIL = 1<<2,
};
enum { // INT_RAW bits
    INT_SOF = 1<<1, INT_SERIAL_OUT_RECV_PKT = 1<<2, INT_SERIAL_IN_EMPTY = 1<<3,
};

Esp32UsbJtag::Esp32UsbJtag( Esp32S3* chip, QString /*id*/ )
            : Esp32Module( chip, "USB_SERIAL_JTAG", 0x60038000, 0x1000 )
            , TransModule( "USB Serial/JTAG" )
{
    reset();
}
Esp32UsbJtag::~Esp32UsbJtag()
{
    closeMonitor();
}

void Esp32UsbJtag::reset()
{
    m_intRaw = INT_SERIAL_IN_EMPTY;   // The IN FIFO is empty: the host took everything
    m_sofClearedFrame = frame();
    m_intEna = 0;
    for( uint32_t& r : m_regs ) r = 0;
    updateIrq();
}

uint32_t Esp32UsbJtag::frame()
{
    return Simulator::self() ? (uint32_t)(Simulator::self()->circTime()/1000000000ull) : 0;
}

// A host is attached: SOF is raised each 1 ms frame. ESP-IDF's connection monitor clears it
// every tick and calls the port unplugged if it doesn't come back.
uint32_t Esp32UsbJtag::intRaw()
{
    return m_intRaw | (frame() != m_sofClearedFrame ? INT_SOF : 0);
}

int64_t Esp32UsbJtag::readLease( uint32_t offset )
{
    if( offset != INT_RAW && offset != INT_ST && offset != FRAM_NUM ) return -1;
    uint64_t now = Simulator::self()->circTime();      // Valid until the next frame
    return (int64_t)(1000000000ull - now % 1000000000ull);
}

void Esp32UsbJtag::updateIrq()
{
    m_chip->setIrqSource( 96, (intRaw() & m_intEna) != 0 );
}

uint32_t Esp32UsbJtag::read( uint32_t offset )
{
    switch( offset )
    {
        case EP1:      return 0;                    // Nothing received from the host
        case EP1_CONF: return IN_EP_DATA_FREE;      // Always room: the host reads at once
        case INT_RAW:  return intRaw();
        case INT_ST:   return intRaw() & m_intEna;
        case INT_ENA:  return m_intEna;
        case FRAM_NUM: return frame() & 0x7FF;
        case DATE:     return 0x2101200;
    }
    if( offset < sizeof( m_regs ) ) return m_regs[offset/4];
    return 0;
}

void Esp32UsbJtag::write( uint32_t offset, uint32_t value )
{
    switch( offset )
    {
        case EP1:
            printOut( value & 0xFF );
            esp32TraceLine( "USB", &m_traceLine, value & 0xFF );
            m_intRaw |= INT_SERIAL_IN_EMPTY;
            break;
        case EP1_CONF: break;                       // WR_DONE: data already sent
        case INT_ENA:  m_intEna = value; break;
        case INT_CLR:
            m_intRaw &= ~value;
            m_intRaw |= INT_SERIAL_IN_EMPTY;
            if( value & INT_SOF ) m_sofClearedFrame = frame();
            break;
        default:
            if( offset < sizeof( m_regs ) ) m_regs[offset/4] = value;
            return;
    }
    updateIrq();
}
