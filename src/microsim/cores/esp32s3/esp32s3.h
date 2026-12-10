/***************************************************************************
 *   Copyright (C) 2026 by SimulIDE contributors                           *
 *                                                                         *
 ***( see copyright.txt file at root folder )*******************************/

#pragma once

#include <vector>
#include <QTemporaryDir>
#include <QSet>

#include "chip.h"

class LibraryItem;
class IoPin;
class Esp32Pin;
class Esp32Module;
class Esp32Gpio;
class Esp32Uart;
class Esp32UsbJtag;
class Esp32Pcnt;
class QemuLink;

// Espressif ESP32-S3 (as in the u-blox NORA-W106 on the Arduino Nano ESP32).
//
// Pins are the chip's GPIO0..GPIO48 (GPIO22..25 don't exist) plus EN, 3V3 and GND, with the
// datasheet's 3.3 V electrical values (see Esp32Pin). The firmware runs in QEMU (Espressif's
// fork plus SimulIDE's bridge, tools/qemu/); the pin-facing peripherals are modelled here, at
// register level, from the ESP32-S3 Technical Reference Manual. See docs/plans/esp32/.
class Esp32S3 : public Chip
{
    public:
        Esp32S3( QString type, QString id );
        ~Esp32S3();

 static Component* construct( QString type, QString id );
 static LibraryItem* libraryItem();

        static constexpr int kGpioCount = 49;

        // Properties
        QString firmware() { return m_firmware; }
        void setFirmware( QString f );

        QString qemuPath() { return m_qemuPath; }
        void setQemuPath( QString p ) { m_qemuPath = p; }

        double quantum() { return m_quantum; }    // Seconds
        void setQuantum( double q );

        bool psram() { return m_psram; }
        void setPsram( bool p ) { m_psram = p; }

        int serialMon() { return m_serialMon; }
        void setSerialMon( int s );

        void initialize() override;
        void stamp() override;
        void voltChanged() override;   // EN pin

        // Used by the peripheral modules and QemuLink
        Esp32Gpio* gpio() { return m_gpio; }
        Esp32Pin* pad( int gpio ) { return (gpio >= 0 && gpio < kGpioCount) ? m_pads[gpio] : nullptr; }
        uint32_t busRead( uint32_t addr, uint32_t size );
        void busWrite( uint32_t addr, uint32_t size, uint32_t value );
        int64_t readLease( uint32_t addr );
        bool readHasSideEffects( uint32_t addr );
        void qemuReset();          // QEMU reset the SoC (it tells us at the exact time)
        void qemuStarted();        // QEMU is about to run the first instruction
        void qemuPc( uint32_t pc ) // CPU 0's PC, every quantum
        { if( m_booting && pc >= kFlashCodeStart && pc < kFlashCodeEnd ){ m_booting = false; updateStatus(); } }
        void setIrqSource( int source, bool level );
        void routingChanged();
        uint64_t syncStepNs();     // 0, or the shortest Esp32Module::syncStepNs() now
        uint64_t qemuGrantedPs();  // How far QEMU may already have run (0: no QEMU)
        void padsChanged();        // A pad's voltage changed (Esp32Gpio): input peripherals look

        // esp32Warning(), once per run for each key (a peripheral's name): firmware touching an
        // unsimulated block does so thousands of times
        void warning( QString key, QString text );
        bool warned( QString key ) { return m_warned.contains( key ); }

        void slotLoad();
        void slotOpenTerm( int num );

    protected:
        Pin* addPin( QString id, QString type, QString label,
                     int pos, int xpos, int ypos, int angle, int length=8, double space=0 ) override;

        void contextMenu( QGraphicsSceneContextMenuEvent* event, QMenu* menu ) override;

    private:
        QString packageString();
        Esp32Module* moduleAt( uint32_t addr );
        void resetPeripherals();
        bool startQemu( QString* error );
        QString findQemu( QString* dataDir );
        QString prepareFlash( QString* error );
        QStringList monitorNames();
        void updateStatus();

        // Code mapped from flash (the cache's instruction bus). Only an app runs there: the boot
        // ROM and the second-stage bootloader run from ROM and internal RAM.
        static constexpr uint32_t kFlashCodeStart = 0x42000000;
        static constexpr uint32_t kFlashCodeEnd   = 0x44000000;

        QString m_firmware;
        QString m_qemuPath;
        double  m_quantum;
        bool    m_psram;
        int     m_serialMon;
        bool    m_enHigh;
        QString m_lastFirmDir;

        // The start-up step shown in place of "Running" (CircuitWidget::setStartupStep())
        bool    m_qemuRunning;     // This run has a QEMU
        bool    m_qemuStarting;    // Until the handshake
        bool    m_booting;         // From each SoC reset until the CPU runs the app
        QString m_status;          // Last step sent

        Esp32Pin* m_pads[kGpioCount];
        IoPin*    m_enPin;

        std::vector<Esp32Module*> m_modules;
        QSet<QString> m_warned;            // warning() keys already reported in this run
        std::vector<int> m_irqSources;     // Interrupt-matrix sources, index = bridge IRQ line
        Esp32Gpio* m_gpio;
        Esp32Uart* m_uart[3];
        Esp32UsbJtag* m_usbJtag;
        Esp32Pcnt* m_pcnt;

        QemuLink* m_link;
        QTemporaryDir* m_tempDir;
};
