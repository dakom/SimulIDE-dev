/***************************************************************************
 *   Copyright (C) 2026 by SimulIDE contributors                           *
 *                                                                         *
 ***( see copyright.txt file at root folder )*******************************/

#include <QProcess>
#include <QElapsedTimer>
#include <QDebug>

#ifdef _WIN32
  #include <winsock2.h>
  #include <ws2tcpip.h>
  #define SB_CLOSE closesocket
  static int sbPoll( int fd, int ms ){ WSAPOLLFD p{ (SOCKET)fd, POLLRDNORM, 0 }; return WSAPoll( &p, 1, ms ); }
  static bool sbInterrupted(){ return false; }
  static void sbPrepare( int fd ){ SetHandleInformation( (HANDLE)(SOCKET)fd, HANDLE_FLAG_INHERIT, 0 ); }
  #define SB_SEND_FLAGS 0
#else
  #include <sys/socket.h>
  #include <netinet/in.h>
  #include <netinet/tcp.h>
  #include <arpa/inet.h>
  #include <poll.h>
  #include <unistd.h>
  #include <errno.h>
  #define SB_CLOSE ::close
  #include <fcntl.h>
  static int sbPoll( int fd, int ms ){ struct pollfd p{ fd, POLLIN, 0 }; return poll( &p, 1, ms ); }
  static bool sbInterrupted(){ return errno == EINTR; }
  // Not inherited by other chips' QEMUs (so closing it really ends this one), and a closed
  // peer gives an error from send(), not a SIGPIPE that would kill SimulIDE.
  static void sbPrepare( int fd ){
      fcntl( fd, F_SETFD, FD_CLOEXEC );
    #ifdef SO_NOSIGPIPE
      int one = 1;
      setsockopt( fd, SOL_SOCKET, SO_NOSIGPIPE, &one, sizeof(one) );
    #endif
  }
  #ifdef MSG_NOSIGNAL
    #define SB_SEND_FLAGS MSG_NOSIGNAL
  #else
    #define SB_SEND_FLAGS 0
  #endif
#endif

#include "qemulink.h"
#include "esp32module.h"
#include "esp32s3.h"
#include "simulator.h"
#include "circuitwidget.h"
#include "utils.h"
#include "simulide_bridge_proto.h"

static constexpr int kStartTimeoutMs = 15000; // QEMU start-up and handshake
static constexpr int kRunTimeoutMs   = 20000; // Longest wait for QEMU to reach its next sync

QemuLink::QemuLink( Esp32S3* chip, QString id )
        : eElement( id+"-qemu" )
{
    m_chip = chip;
    m_process  = nullptr;
    m_listenFd = -1;
    m_fd       = -1;
    m_quantumNs = 10000;
    m_grantedPs = 0;
    m_basePs = 0;
    m_connected = false;
    m_exited = false;
    m_hasPending = false;
    m_failed = false;
    m_resetPending = false;
    m_inStart = 0;

#ifdef _WIN32
    static bool wsaStarted = false;
    if( !wsaStarted ){
        WSADATA wsa;
        wsaStarted = WSAStartup( MAKEWORD(2,2), &wsa ) == 0;
    }
#endif
}
QemuLink::~QemuLink()
{
    stop();
}

bool QemuLink::start( QString program, QStringList args, std::vector<Window> windows,
                      std::vector<int> irqSources, uint64_t quantumNs, QString* error )
{
    stop();
    m_failed = false;
    m_failMessage.clear();
    m_hasPending = false;
    m_resetPending = false;
    m_out.clear();
    m_in.clear();
    m_inStart = 0;
    for( uint64_t& s : m_statMsgs ) s = 0;
    m_statWaitNs = m_statEvents = 0;
    m_quantumNs = quantumNs;
    m_grantedPs = 0;
    m_connected = false;
    m_windows = windows;
    m_irqSources = irqSources;
    m_irqLevel.assign( irqSources.size(), false );
    m_irqSent.assign( irqSources.size(), 0 );

    // 1. Listen on a free loopback port. QEMU connects to it while it builds the machine.
    m_listenFd = (int)socket( AF_INET, SOCK_STREAM, 0 );
    if( m_listenFd < 0 ){ *error = "Can't create a socket for QEMU."; return false; }
    sbPrepare( m_listenFd );

    struct sockaddr_in addr{};
    addr.sin_family = AF_INET;
    addr.sin_addr.s_addr = htonl( INADDR_LOOPBACK );
    addr.sin_port = 0;
    socklen_t addrLen = sizeof( addr );
    if( bind( m_listenFd, (struct sockaddr*)&addr, sizeof(addr) ) != 0
     || listen( m_listenFd, 1 ) != 0
     || getsockname( m_listenFd, (struct sockaddr*)&addr, &addrLen ) != 0 )
    {
        closeSockets();
        *error = "Can't listen on a local port for QEMU.";
        return false;
    }
    QString server = "127.0.0.1:"+QString::number( ntohs( addr.sin_port ) );
    for( QString& arg : args ) arg.replace("%SERVER%", server );

    // 2. Start QEMU, hidden: the user never sees it.
    m_process = new QProcess();
    m_process->setProcessChannelMode( QProcess::SeparateChannels );
    m_process->setStandardOutputFile( QProcess::nullDevice() );
    m_exited = false;
    QObject::connect( m_process, QOverload<int, QProcess::ExitStatus>::of( &QProcess::finished ),
                      [this](){ m_exited = true; } );
#ifdef Q_OS_WIN
    m_process->setCreateProcessArgumentsModifier( []( QProcess::CreateProcessArguments* a ){
        a->flags |= 0x08000000; } ); // CREATE_NO_WINDOW
#endif
    m_process->start( program, args );
    if( !m_process->waitForStarted( 5000 ) )
    {
        *error = "Can't start QEMU:\n"+program+"\n"+m_process->errorString();
        stop();
        return false;
    }

    // 3. QEMU now builds the machine and connects: handshake() at our first event.
    m_startTimer.start();
    m_basePs = Simulator::self()->circTime();
    Simulator::self()->addEventAt( m_basePs, this );
    return true;
}

// Simulation thread, at the first event: accept QEMU's connection, then HELLO and our CONFIG
// (register windows and interrupt sources). 1: done, 0: failed (see fail()), -1: the simulator
// is pausing or stopping, try again at the next event.
int QemuLink::handshake()
{
    while( m_fd < 0 )         // Polling, so a QEMU that exits early is reported at once
    {
        int r = sbPoll( m_listenFd, 20 );
        if( r > 0 ){
            m_fd = (int)accept( m_listenFd, nullptr, nullptr );
            if( m_fd < 0 ){ fail("Can't accept QEMU's connection."); return 0; }
            SB_CLOSE( m_listenFd );
            m_listenFd = -1;
            sbPrepare( m_fd );
            int one = 1;
            setsockopt( m_fd, IPPROTO_TCP, TCP_NODELAY, (const char*)&one, sizeof(one) );
            break;
        }
        if( m_exited ){ fail("QEMU didn't start."); return 0; }
        if( m_startTimer.elapsed() > kStartTimeoutMs ){ fail("QEMU didn't connect to SimulIDE."); return 0; }
        if( Simulator::self()->simState() < SIM_RUNNING ) return -1;
    }
    Msg msg;
    int r = recvMsg( &msg, kStartTimeoutMs, true );
    if( r < 0 ) return -1;
    if( r == 0 || msg.type != SB_HELLO || msg.len != SB_HELLO_SIZE ){
        fail("QEMU didn't greet SimulIDE.");
        return 0;
    }
    uint32_t version = sb_get_u32( msg.data );
    if( version != SIMULIDE_BRIDGE_PROTO_VERSION )
    {
        fail( QString("QEMU speaks bridge protocol %1, SimulIDE needs %2.\n"
                      "Use the QEMU that ships with this SimulIDE.")
              .arg( version ).arg( SIMULIDE_BRIDGE_PROTO_VERSION ) );
        return 0;
    }
    std::vector<uint8_t> cfg( 12 + 8*m_windows.size() + 4*m_irqSources.size() );
    sb_put_u32( &cfg[0], (uint32_t)m_quantumNs );
    sb_put_u32( &cfg[4], (uint32_t)m_windows.size() );
    sb_put_u32( &cfg[8], (uint32_t)m_irqSources.size() );
    uint8_t* p = &cfg[12];
    for( Window& w : m_windows  ){ sb_put_u32( p, w.base ); sb_put_u32( p+4, w.size ); p += 8; }
    for( int src : m_irqSources ){ sb_put_u32( p, (uint32_t)src ); p += 4; }
    queue( SB_CONFIG, cfg.data(), (uint16_t)cfg.size() );
    if( !flush() ){ fail("Lost the connection to QEMU."); return 0; }

    for( uint64_t& s : m_statMsgs ) s = 0;
    m_statWaitNs = m_statEvents = 0;
    m_statTimer.start();
    // QEMU builds the rest of the machine and sends AT(0) before running any instruction: its
    // time 0 is now.
    m_basePs = Simulator::self()->circTime();
    m_connected = true;
    m_chip->qemuStarted();
    return 1;
}

void QemuLink::stop()
{
    if( Simulator::self() ) Simulator::self()->cancelEvents( this );
    if( m_fd >= 0 && esp32Trace() )
        qDebug().noquote() << QString("ESP32 link: %1 ms wall, %2 ms waiting for QEMU, %3 events; "
                                      "AT %4, READ %5, WRITE %6")
           .arg( m_statTimer.elapsed() ).arg( m_statWaitNs/1000000 ).arg( m_statEvents )
           .arg( m_statMsgs[SB_AT] ).arg( m_statMsgs[SB_READ] ).arg( m_statMsgs[SB_WRITE] );
    bool connected = m_fd >= 0 || m_connected;   // Else QEMU isn't waiting for anything from us
    if( m_fd >= 0 )
    {
        queue( SB_SHUTDOWN, nullptr, 0 );
        flush();
    }
    closeSockets();

    if( m_process )
    {
        if( m_process->state() != QProcess::NotRunning
         && (!connected || !m_process->waitForFinished( 1000 )) )
        {
            m_process->kill();
            m_process->waitForFinished( 1000 );
        }
        if( !m_failMessage.isEmpty() ){          // A run that failed: say why, with QEMU's own words
            QString err = QString::fromLocal8Bit( m_process->readAllStandardError() ).trimmed();
            if( !err.isEmpty() ) m_failMessage += "\n\nQEMU:\n"+err.right( 2000 );
        }
        delete m_process;
        m_process = nullptr;
    }
    if( !m_failMessage.isEmpty() ){
        esp32Error( m_chip->idLabel(), m_failMessage );
        m_failMessage.clear();
    }
    m_hasPending = false;
    m_connected = false;
}

void QemuLink::closeSockets()
{
    if( m_fd >= 0 )      { SB_CLOSE( m_fd ); m_fd = -1; }
    if( m_listenFd >= 0 ){ SB_CLOSE( m_listenFd ); m_listenFd = -1; }
}

// ---------------------------------------------------------------------------
// Event loop (simulation thread). Each QEMU message is applied at its own time.

void QemuLink::runEvent()
{
    if( m_failed ) return;
    if( !m_connected )
    {
        int r = handshake();
        if( r < 0 ){ Simulator::self()->addEventAt( Simulator::self()->circTime()+1, this ); return; }
        if( r == 0 ) return;
    }
    if( m_fd < 0 ) return;

    if( m_hasPending ){       // Its time has come
        m_hasPending = false;
        apply( &m_pending );
        if( m_failed ) return;
    }
    uint64_t now = Simulator::self()->circTime();
    m_statEvents++;
    while( true )
    {
        QElapsedTimer wait;
        if( esp32Trace() ) wait.start();
        int r = recvMsg( &m_pending, kRunTimeoutMs, true );
        if( r < 0 ){   // The simulator is pausing or stopping: carry on in the next frame.
            // 1 ps later, or runCircuit()'s same-timestamp loop would call us straight back.
            Simulator::self()->addEventAt( now+1, this );
            return;
        }
        bool ok = r > 0;
        if( esp32Trace() ){
            m_statWaitNs += wait.nsecsElapsed();
            m_statMsgs[m_pending.type & 15]++;
        }
        if( !ok ){
            fail("QEMU stopped responding.");
            return;
        }
        uint64_t t = 0;
        if( m_pending.len >= 8 ) t = toPs( sb_get_u64( m_pending.data ) );

        if( m_pending.type == SB_RESET && m_pending.len < 8 ){ fail("Bad RESET from QEMU."); return; }
        if( m_pending.type == SB_AT && m_pending.len < SB_AT_SIZE ){ fail("Bad AT from QEMU."); return; }
        if( m_pending.type == SB_LOG ){
            qDebug() << "QEMU:" << QByteArray( (const char*)m_pending.data, m_pending.len );
            continue;
        }
        if( t <= now ){       // Same time (posted writes): apply now, keep reading
            apply( &m_pending );
            if( m_failed ) return;
            continue;
        }
        m_hasPending = true;  // Run the circuit up to t first
        Simulator::self()->addEventAt( t, this );
        return;
    }
}

void QemuLink::apply( Msg* msg )
{
    uint8_t p[SB_READ_RESP_SIZE];
    switch( msg->type )
    {
        case SB_AT:
        {
            uint64_t t = sb_get_u64( msg->data );
            m_chip->qemuPc( sb_get_u32( msg->data+8 ) );
            queueIrqs();
            uint64_t step = m_chip->syncStepNs();      // Shorter while a block needs it
            if( !step || step > m_quantumNs ) step = m_quantumNs;
            sb_put_u64( p, t + step );
            m_grantedPs = toPs( t + step );
            queue( SB_RUN_UNTIL, p, SB_RUN_UNTIL_SIZE );
            if( !flush() ) fail("Lost the connection to QEMU.");
        } break;
        case SB_READ:
        {
            uint32_t addr = sb_get_u32( msg->data+8 );
            uint32_t size = sb_get_u32( msg->data+12 );
            uint32_t value = m_chip->busRead( addr, size );

            uint32_t leaseNs = SB_LEASE_DROP_ALL;
            if( !m_chip->readHasSideEffects( addr ) )
            {
                uint64_t now = Simulator::self()->circTime();
                uint64_t lease = m_quantumNs*1000;               // ps
                int64_t known = m_chip->readLease( addr );
                if( known >= 0 ) lease = std::min( lease, (uint64_t)known );
                else{
                    uint64_t next = Simulator::self()->nextEventTime();
                    lease = std::min( lease, next > now ? next-now : 0 );
                }
                leaseNs = (uint32_t)(lease/1000);
            }
            queueIrqs();
            sb_put_u32( p, value );
            sb_put_u32( p+4, leaseNs );
            queue( SB_READ_RESP, p, SB_READ_RESP_SIZE );
            if( !flush() ) fail("Lost the connection to QEMU.");
        } break;
        case SB_RESET:            // The SoC reset (any cause): peripherals and IRQ lines too
        {
            m_chip->qemuReset();
            for( int& s : m_irqSent ) s = -1;   // Send every line again, whatever QEMU reset it to
        } break;
        case SB_WRITE:
        {
            uint32_t addr  = sb_get_u32( msg->data+8 );
            uint32_t size  = sb_get_u32( msg->data+12 );
            uint32_t value = sb_get_u32( msg->data+16 );
            m_chip->busWrite( addr, size, value );
        } break;
        default:
            fail( QString("Unexpected message %1 from QEMU.").arg( msg->type ) );
    }
}

void QemuLink::setIrq( int index, bool level )
{
    if( index < 0 || index >= (int)m_irqLevel.size() ) return;
    m_irqLevel[index] = level;
}

void QemuLink::requestReset() { m_resetPending = true; }

void QemuLink::queueIrqs()
{
    if( m_resetPending ){
        m_resetPending = false;
        queue( SB_RESET, nullptr, 0 );
    }
    uint8_t p[SB_IRQ_SIZE];
    for( size_t i=0; i<m_irqLevel.size(); ++i )
    {
        if( (int)m_irqLevel[i] == m_irqSent[i] ) continue;
        m_irqSent[i] = m_irqLevel[i];
        if( esp32Trace() )
            qDebug().noquote() << "ESP32" << QString::number( Simulator::self()->circTime()/1e9, 'f', 6 )
                               << "ms IRQ line" << i << (m_irqLevel[i] ? "high" : "low");
        sb_put_u32( p, (uint32_t)i );
        sb_put_u32( p+4, m_irqLevel[i] ? 1 : 0 );
        queue( SB_IRQ, p, SB_IRQ_SIZE );
    }
}

// ---------------------------------------------------------------------------
// Framing

void QemuLink::queue( uint16_t type, const uint8_t* payload, uint16_t len )
{
    size_t pos = m_out.size();
    m_out.resize( pos + SB_HEADER_SIZE + len );
    sb_put_u16( &m_out[pos], type );
    sb_put_u16( &m_out[pos+2], len );
    if( len ) memcpy( &m_out[pos+SB_HEADER_SIZE], payload, len );
}

bool QemuLink::flush()
{
    size_t sent = 0;
    while( sent < m_out.size() )
    {
        int n = (int)send( m_fd, (const char*)m_out.data()+sent, (int)(m_out.size()-sent), SB_SEND_FLAGS );
        if( n < 0 && sbInterrupted() ) continue;
        if( n <= 0 ){ m_out.clear(); return false; }
        sent += n;
    }
    m_out.clear();
    return true;
}

// 1: a message, 0: timeout or connection lost, -1: interrupted (only when `interruptible`,
// if the simulator leaves the running state while we wait, so pausing never waits on QEMU).
int QemuLink::recvMsg( Msg* msg, int timeoutMs, bool interruptible )
{
    auto have = [&](){ return m_in.size() - m_inStart; };
    auto fill = [&]( size_t need ) -> int
    {
        QElapsedTimer waited;
        waited.start();
        while( have() < need )
        {
            if( m_inStart > 0 ){  // Compact
                m_in.erase( m_in.begin(), m_in.begin()+m_inStart );
                m_inStart = 0;
            }
            size_t pos = m_in.size();
            m_in.resize( pos + 4096 );
            int n = -1;
#ifndef _WIN32
            // QEMU answers within microseconds: spin a little before sleeping in poll(),
            // whose thread wake-up would otherwise dominate every round trip.
            QElapsedTimer spin;
            spin.start();
            while( spin.nsecsElapsed() < 200000 )
            {
                n = (int)recv( m_fd, (char*)m_in.data()+pos, 4096, MSG_DONTWAIT );
                if( n >= 0 || (errno != EAGAIN && errno != EWOULDBLOCK && errno != EINTR) ) break;
            }
            if( n < 0 && (errno == EAGAIN || errno == EWOULDBLOCK || errno == EINTR) )
#endif
            {
                int r = sbPoll( m_fd, 20 );
                if( r == 0 || (r < 0 && sbInterrupted()) )
                {
                    m_in.resize( pos );
                    if( interruptible && Simulator::self()->simState() < SIM_RUNNING ) return -1;
                    if( waited.elapsed() > timeoutMs ) return 0;
                    continue;
                }
                if( r < 0 ){ m_in.resize( pos ); return 0; }
                n = (int)recv( m_fd, (char*)m_in.data()+pos, 4096, 0 );
            }
            if( n < 0 && sbInterrupted() ){ m_in.resize( pos ); continue; }
            if( n <= 0 ){ m_in.resize( pos ); return 0; }
            m_in.resize( pos + n );
        }
        return 1;
    };
    if( m_fd < 0 ) return 0;
    int r = fill( SB_HEADER_SIZE );
    if( r <= 0 ) return r;
    uint16_t len = sb_get_u16( &m_in[m_inStart+2] );
    if( len > sizeof( msg->data ) ) return 0;
    r = fill( SB_HEADER_SIZE + len );          // Partial data stays buffered if interrupted
    if( r <= 0 ) return r;
    msg->type = sb_get_u16( &m_in[m_inStart] );
    msg->len  = len;
    memcpy( msg->data, &m_in[m_inStart+SB_HEADER_SIZE], len );
    m_inStart += SB_HEADER_SIZE + len;
    return 1;
}

void QemuLink::fail( QString error )
{
    if( m_failed ) return;
    m_failed = true;
    closeSockets();                      // QEMU exits when the connection closes
    m_failMessage = error;   // stop() shows it, with what QEMU printed
    QMetaObject::invokeMethod( CircuitWidget::self(), [](){
        CircuitWidget::self()->powerCircOff();   // Calls stop() through Esp32S3::initialize()
    }, Qt::QueuedConnection );
}
