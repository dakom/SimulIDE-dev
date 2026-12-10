/***************************************************************************
 *   Copyright (C) 2026 by SimulIDE contributors                           *
 *                                                                         *
 ***( see copyright.txt file at root folder )*******************************/

#pragma once

#include <vector>
#include <atomic>
#include <cstdint>
#include <QString>
#include <QStringList>
#include <QElapsedTimer>

#include "e-element.h"

class QProcess;
class Esp32S3;

// Runs one QEMU process (Espressif's fork plus SimulIDE's bridge, see tools/qemu/) and keeps it
// in lockstep with the simulation. Design: docs/plans/esp32/phase2-qemu-integration.md, §4–§8.
//
// SimulIDE is the time master. Every message from QEMU carries its virtual time and becomes a
// SimulIDE event at exactly that time: register reads are answered with the circuit advanced to
// that time, register writes change pins at that time. QEMU runs at most one quantum ahead of
// the last answer, and interrupts raised by the circuit reach it at its next sync point.
class QemuLink : public eElement
{
    public:
        struct Window { uint32_t base; uint32_t size; };

        QemuLink( Esp32S3* chip, QString id );
        ~QemuLink();

        // GUI thread, at simulation start. Starts QEMU and returns; the handshake runs in the
        // simulation (QEMU takes from tens of ms to seconds to build the machine, and the GUI
        // shows "Starting QEMU" meanwhile). Returns false and fills `error` on failure.
        bool start( QString program, QStringList args, std::vector<Window> windows,
                    std::vector<int> irqSources, uint64_t quantumNs, QString* error );
        void stop();                     // GUI thread, at simulation stop

        void runEvent() override;

        void setIrq( int index, bool level );  // Sent to QEMU at its next sync point
        void requestReset();                   // Reset the SoC at the next sync point

        uint64_t toPs( uint64_t qemuNs ) { return qemuNs*1000 + m_basePs; }

        // The time (ps) QEMU may already have run to: what it was last granted
        uint64_t grantedPs() { return m_grantedPs; }

    private:
        struct Msg {
            uint16_t type;
            uint16_t len;
            uint8_t  data[1024];
        };

        int  handshake();
        int  recvMsg( Msg* msg, int timeoutMs, bool interruptible );
        void queue( uint16_t type, const uint8_t* payload, uint16_t len );
        bool flush();
        void queueIrqs();
        void apply( Msg* msg );
        void fail( QString error );
        void closeSockets();

        Esp32S3* m_chip;
        QProcess* m_process;

        int m_listenFd;
        int m_fd;

        uint64_t m_quantumNs;
        uint64_t m_basePs;
        uint64_t m_grantedPs;

        // Until the handshake is done (simulation thread)
        bool m_connected;
        std::atomic<bool> m_exited;     // QEMU exited (set from the GUI thread)
        std::vector<Window> m_windows;  // For CONFIG
        std::vector<int> m_irqSources;
        QElapsedTimer m_startTimer;

        Msg  m_pending;
        bool m_hasPending;
        bool m_failed;
        QString m_failMessage;
        bool m_resetPending;

        std::vector<bool> m_irqLevel;
        std::vector<int>  m_irqSent;   // Level QEMU has: 0, 1, or -1 unknown (send it)

        std::vector<uint8_t> m_out;
        std::vector<uint8_t> m_in;    // Receive buffer
        size_t m_inStart;

        // Statistics, logged at stop with SIMULIDE_ESP32_TRACE
        uint64_t m_statMsgs[16];
        uint64_t m_statWaitNs;      // Wall time blocked waiting for QEMU
        uint64_t m_statEvents;
        QElapsedTimer m_statTimer;
};
