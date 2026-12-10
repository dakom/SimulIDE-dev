/***************************************************************************
 *   Copyright (C) 2026 by SimulIDE contributors                           *
 *                                                                         *
 ***( see copyright.txt file at root folder )*******************************/

#include <QCoreApplication>
#include <QFileDialog>
#include <QFileInfo>
#include <QSettings>
#include <QMenu>
#include <QDir>

#include "esp32s3.h"
#include "esp32pin.h"
#include "esp32gpio.h"
#include "esp32uart.h"
#include "esp32usbjtag.h"
#include "esp32ledc.h"
#include "esp32rmt.h"
#include "esp32pcnt.h"
#include "esp32i2c.h"
#include "esp32spi.h"
#include "esp32sens.h"
#include "esp32anai2c.h"
#include "esp32stub.h"
#include "qemulink.h"
#include "itemlibrary.h"
#include "circuitwidget.h"
#include "mainwindow.h"
#include "propdialog.h"
#include "simulator.h"
#include "circuit.h"
#include "utils.h"

#include "stringprop.h"
#include "doubleprop.h"
#include "boolprop.h"
#include "intprop.h"

#define tr(str) simulideTr("Esp32S3",str)

static int esp32TraceLevel()
{
    static int trace = -1;
    if( trace < 0 ) trace = qEnvironmentVariableIntValue("SIMULIDE_ESP32_TRACE");
    return trace;
}
bool esp32Trace() { return esp32TraceLevel() >= 1; }

// One line in the output panel and on stderr. stderr at once, from this thread, so a headless
// run never loses it; the panel from the GUI thread, which owns it. (Not qDebug(): SimulIDE's
// handler would append to the panel from the simulation thread.)
static void esp32Report( QString line )
{
    fprintf( stderr, "%s\n", line.toLocal8Bit().constData() );
    QMetaObject::invokeMethod( CircuitWidget::self(), [line](){
        CircuitWidget::self()->simDebugMessage( line );
    }, Qt::QueuedConnection );
}

void esp32Warning( QString source, QString text )
{
    esp32Report( "WARNING "+source+": "+text.simplified() );
}

void esp32Error( QString source, QString text )
{
    esp32Report( "ERROR "+source+": "+text.simplified() );
    QMetaObject::invokeMethod( CircuitWidget::self(), [source, text](){
        if( !CircuitWidget::self()->isHiddenGui() ) MessageBoxNB( source, text );
    }, Qt::QueuedConnection );
}

void Esp32S3::warning( QString key, QString text )
{
    if( m_warned.contains( key ) ) return;
    m_warned.insert( key );
    esp32Warning( idLabel(), text );
}

static void traceBus( const char* op, uint32_t addr, uint32_t value, Esp32Module* m )
{
    if( esp32TraceLevel() < 2 ) return;       // 2: every bridged register access
    qDebug().noquote() << "ESP32" << QString::number( Simulator::self()->circTime()/1e9, 'f', 6 ) << "ms"
                       << op << (m ? m->name() : "?") << QString::number( addr, 16 )
                       << QString::number( value, 16 );
}

void esp32TraceLine( QString source, QByteArray* line, uint8_t byte )
{
    if( !esp32Trace() ) return;
    if( byte == '\r' ) return;
    if( byte != '\n' ){ line->append( (char)byte ); return; }
    qDebug().noquote() << "ESP32" << QString::number( Simulator::self()->circTime()/1e9, 'f', 3 )
                       << "ms" << source+":" << QString::fromUtf8( *line );
    line->clear();
}

Component* Esp32S3::construct( QString type, QString id )
{ return new Esp32S3( type, id ); }

LibraryItem* Esp32S3::libraryItem()
{
    return new LibraryItem(
        "ESP32-S3",
        "ESP32",
        "ic2.png",
        "Esp32S3",
        Esp32S3::construct );
}

Esp32S3::Esp32S3( QString type, QString id )
       : Chip( type, id, "ESP32-S3" )
{
    m_firmware  = "";
    m_qemuPath  = "";
    m_quantum   = 100e-6;
    m_psram     = true;
    m_serialMon = -1;
    m_enHigh    = true;
    m_qemuRunning  = false;
    m_qemuStarting = false;
    m_booting      = false;
    m_enPin     = nullptr;
    m_link      = nullptr;
    m_tempDir   = nullptr;
    m_isMainComp = true;    // On a board, its menu and properties show on the board

    for( int i=0; i<kGpioCount; ++i ) m_pads[i] = nullptr;
    m_pcnt = nullptr;

    m_packageList["ESP32-S3"] = packageString();
    setPackage("ESP32-S3");
    setName("ESP32-S3");

    m_gpio = new Esp32Gpio( this, id );
    m_modules.push_back( m_gpio );
    m_modules.push_back( new Esp32IoMux( this, m_gpio ) );
    for( int i=0; i<3; ++i ){
        m_uart[i] = new Esp32Uart( this, id, i );
        m_modules.push_back( m_uart[i] );
    }
    m_usbJtag = new Esp32UsbJtag( this, id );
    m_modules.push_back( m_usbJtag );
    m_modules.push_back( new Esp32Ledc( this, id ) );
    m_modules.push_back( new Esp32Rmt( this, id ) );
    m_pcnt = new Esp32Pcnt( this, id );
    m_modules.push_back( m_pcnt );
    for( int i=0; i<2; ++i ) m_modules.push_back( new Esp32I2c( this, id, i ) );
    for( int i=2; i<4; ++i ) m_modules.push_back( new Esp32Spi( this, id, i ) );
    m_modules.push_back( new Esp32Sens( this, id ) );
    m_modules.push_back( new Esp32AnaI2c( this ) );

    // Peripherals nobody simulates: tell the user when the firmware touches them
    // (ESP-IDF esp32s3.peripherals.ld / soc/reg_base.h). Keep these windows on 4 KB pages:
    // a window starting mid-page here (NRX at 0x6001CC00) made QEMU abort in
    // iotlb_to_section() during boot. (SENS, 0x6000_8800, has to share its page with QEMU's
    // RTC_CNTL model; it is exercised by every test.)
    // The radio's quiet registers: its power-down controls, which ESP-IDF's rtc_init() writes in
    // every app (rtc_sleep_pu(): BBPD_CTRL, NRXPD_CTRL, FE_GEN_CTRL, FE2_TX_INTERP_CTRL) and
    // light sleep again. Without them every boot "used the radio".
    struct { const char* name; const char* what; uint32_t base, size; QList<uint32_t> quiet; } stubs[] = {
        { "MCPWM0",  "motor control PWM",                0x6001E000, 0x1000 },
        { "MCPWM1",  "motor control PWM",                0x6002C000, 0x1000 },
        { "I2S0",    "audio interface",                  0x6000F000, 0x1000 },
        { "I2S1",    "audio interface",                  0x6002D000, 0x1000 },
        { "LCD_CAM", "parallel LCD and camera interface",  0x60041000, 0x1000 },
        { "USB-OTG", "USB OTG controller (TinyUSB)",     0x60080000, 0x40000 },
        // The two radio windows share a name, so the user hears about the radio once
        { "Wi-Fi and Bluetooth radio", "front end", 0x60005000, 0x2000, { 0x600050F0, 0x60006090 } },  // FE2, FE
        { "Wi-Fi and Bluetooth radio", "baseband",  0x6001C000, 0x2000, { 0x6001CCD4, 0x6001D054 } },  // NRX, BB
        { "Bluetooth", "Bluetooth controller",           0x60011000, 0x1000 },
    };
    for( auto& s : stubs )
        m_modules.push_back( new Esp32Stub( this, s.name, s.what, s.base, s.size, s.quiet ) );

    for( Esp32Module* m : m_modules )
        for( int src : m->irqSources() ) m_irqSources.push_back( src );

    m_link = new QemuLink( this, id );

    QSettings* settings = MainWindow::self()->settings();
    m_lastFirmDir = settings->value("lastFirmDir").toString();

    addPropGroup( { tr("Main"), {
        new StrProp<Esp32S3>("Firmware", tr("Firmware"), ""
                            , this, &Esp32S3::firmware, &Esp32S3::setFirmware, 0, "file" ),
        new DoubProp<Esp32S3>("Quantum", tr("Sync quantum"), "s"
                             , this, &Esp32S3::quantum, &Esp32S3::setQuantum ),
        new BoolProp<Esp32S3>("Psram", tr("8 MB octal PSRAM"), ""
                             , this, &Esp32S3::psram, &Esp32S3::setPsram ),
    }, 0 } );
    addPropGroup( { tr("Advanced"), {
        new StrProp<Esp32S3>("QemuPath", tr("QEMU executable (empty: built in)"), ""
                            , this, &Esp32S3::qemuPath, &Esp32S3::setQemuPath, 0, "file" ),
    }, 0 } );
    addPropGroup( { "Hidden", {
        new IntProp<Esp32S3>("SerialMon","","", this, &Esp32S3::serialMon, &Esp32S3::setSerialMon ),
    }, groupHidden } );

    resetPeripherals();
}
Esp32S3::~Esp32S3()
{
    delete m_link;
    for( Esp32Module* m : m_modules ) delete m;
    delete m_tempDir;
}

// ---------------------------------------------------------------------------
// Package: a logic symbol with GPIO0..48 named by GPIO number. Boards map Dx/Ax to these.

QString Esp32S3::packageString()
{
    QStringList left, right;
    left  << "EN" << "3V3" << "GND";
    for( int g=0; g<=21; ++g ) left << "GPIO"+QString::number( g );
    for( int g=26; g<=48; ++g ) right << "GPIO"+QString::number( g );
    while( left.size() < right.size() ) left << "";
    while( right.size() < left.size() ) right << "";

    int rows = left.size();
    int width = 8;
    QString pkg = QString("Package; width=%1; height=%2; name=ESP32-S3;\n").arg( width ).arg( rows+1 );
    for( int i=0; i<rows; ++i )
    {
        int y = 8*(i+1);
        if( !left.at(i).isEmpty() )
            pkg += QString("Pin; id=%1; label=%1; xpos=-8; ypos=%2; angle=180; length=8;\n")
                   .arg( left.at(i) ).arg( y );
        if( !right.at(i).isEmpty() )
            pkg += QString("Pin; id=%1; label=%1; xpos=%2; ypos=%3; angle=0; length=8;\n")
                   .arg( right.at(i) ).arg( width*8+8 ).arg( y );
    }
    return pkg;
}

Pin* Esp32S3::addPin( QString id, QString /*type*/, QString label, int /*pos*/, int xpos, int ypos, int angle, int length, double space )
{
    QPoint p( xpos, ypos );
    Pin* pin = nullptr;
    if( id.startsWith("GPIO") )
    {
        int g = id.mid( 4 ).toInt();
        Esp32Pin* pad = new Esp32Pin( angle, p, m_id+"-"+id, g, this );
        m_pads[g] = pad;
        pin = pad;
    }
    else if( id == "EN" )
    {
        m_enPin = new IoPin( angle, p, m_id+"-"+id, 0, this, input );
        m_enPin->setInputHighV( 0.75*Esp32Pin::kVdd );
        m_enPin->setInputLowV( 0.25*Esp32Pin::kVdd );
        pin = m_enPin;
    }
    else{                               // 3V3, GND: no current drawn
        pin = new Pin( angle, p, m_id+"-"+id, 0, this );
        pin->setUnused( true );
    }
    pin->setLabelText( label );
    pin->setLabelColor( QColor( 0, 0, 0 ) );
    pin->setLength( length );
    pin->setSpace( space );
    pin->setFlag( QGraphicsItem::ItemStacksBehindParent, false );
    return pin;
}

// ---------------------------------------------------------------------------
// Simulation

void Esp32S3::initialize()
{
    if( Simulator::self()->simState() != SIM_STOPPED ) return;   // Starting: see stamp()

    if( m_link ) m_link->stop();                                 // Simulation stopped
    delete m_tempDir;
    m_tempDir = nullptr;
    m_qemuRunning = false;
    updateStatus();
}

void Esp32S3::stamp()   // After every element's initialize(), including the UART engines'
{
    m_enHigh = true;
    m_qemuRunning = false;
    m_warned.clear();                   // Warn again in this run
    if( m_enPin ) m_enPin->changeCallBack( this );
    resetPeripherals();

    if( m_firmware.isEmpty() ) return;      // No firmware: the pins stay in their reset state

    QString error;
    if( !startQemu( &error ) )
    {
        esp32Error( idLabel(), error );
        QMetaObject::invokeMethod( CircuitWidget::self(), [](){
            CircuitWidget::self()->powerCircOff();
        }, Qt::QueuedConnection );
        return;
    }
    m_qemuRunning  = true;
    m_qemuStarting = true;
    m_booting      = true;
    updateStatus();
}

void Esp32S3::qemuStarted()     // Simulation thread
{
    m_qemuStarting = false;
    updateStatus();
}

// What the status label shows for this chip while it isn't simply running. Any thread: the
// label is updated in the GUI thread.
void Esp32S3::updateStatus()
{
    QString status;
    if( m_qemuRunning ){
        if     ( m_qemuStarting ) status = tr("Starting QEMU");
        else if( !m_enHigh      ) status = tr("In reset");
        else if( m_booting      ) status = tr("Booting");
    }
    if( status == m_status ) return;
    m_status = status;

    const void* who = this;
    QMetaObject::invokeMethod( CircuitWidget::self(), [who, status](){
        CircuitWidget::self()->setStartupStep( who, status );
    }, Qt::QueuedConnection );
}

void Esp32S3::voltChanged()     // EN (CHIP_PU): low holds the chip in reset, rising edge restarts it
{
    bool high = m_enPin->getInpState();
    if( high == m_enHigh ) return;
    m_enHigh = high;
    m_booting = true;                   // It reboots (the CPU may have reached the app while EN was low)
    updateStatus();
    resetPeripherals();                 // Pads back to their reset state at once
    // QEMU resets at its next sync point, on both edges. While EN is low the CPU may run, but
    // busWrite ignores it, so the pads stay in their reset state; the second reset makes it boot
    // from the rising edge. (Resetting at every sync instead cost ~20x wall time; returning 0 for
    // reads too sent the ROM into its slow download-mode loop.)
    m_link->requestReset();
}

void Esp32S3::resetPeripherals()
{
    for( Esp32Module* m : m_modules ) m->reset();
    routingChanged();
}

void Esp32S3::routingChanged()
{
    m_gpio->releasePads();
    for( Esp32Module* m : m_modules ) m->updateRouting();
    m_gpio->updatePads();
}

void Esp32S3::padsChanged() { if( m_pcnt ) m_pcnt->padsChanged(); }

uint64_t Esp32S3::qemuGrantedPs() { return m_link ? m_link->grantedPs() : 0; }

uint64_t Esp32S3::syncStepNs()
{
    uint64_t step = 0;
    for( Esp32Module* m : m_modules ){
        uint64_t s = m->syncStepNs();
        if( s && (!step || s < step) ) step = s;
    }
    return step;
}

Esp32Module* Esp32S3::moduleAt( uint32_t addr )
{
    for( Esp32Module* m : m_modules )
        if( addr >= m->base() && addr < m->base()+m->size() ) return m;
    return nullptr;
}

uint32_t Esp32S3::busRead( uint32_t addr, uint32_t size )
{
    Esp32Module* m = moduleAt( addr );
    if( !m ) return 0;
    uint32_t offset = addr - m->base();
    uint32_t value = m->read( offset & ~3u );
    if( size < 4 ){
        value >>= (offset & 3)*8;
        value &= (size == 1) ? 0xFF : 0xFFFF;
    }
    traceBus( "R", addr, value, m );
    return value;
}

void Esp32S3::busWrite( uint32_t addr, uint32_t size, uint32_t value )
{
    if( !m_enHigh ) return;             // In reset: nothing the CPU does reaches the pads
    Esp32Module* m = moduleAt( addr );
    if( !m ) return;
    uint32_t offset = addr - m->base();
    if( size < 4 && !m->byteWritable( offset & ~3u ) )   // Read-modify-write of the 32-bit register
    {
        uint32_t shift = (offset & 3)*8;
        uint32_t mask  = ((size == 1) ? 0xFFu : 0xFFFFu) << shift;
        uint32_t old = m->read( offset & ~3u );
        value = (old & ~mask) | ((value << shift) & mask);
    }
    traceBus( "W", addr, value, m );
    m->write( offset & ~3u, value );
}

int64_t Esp32S3::readLease( uint32_t addr )
{
    Esp32Module* m = moduleAt( addr );
    if( !m ) return -1;
    return m->readLease( (addr - m->base()) & ~3u );
}

bool Esp32S3::readHasSideEffects( uint32_t addr )
{
    Esp32Module* m = moduleAt( addr );
    return m && m->readHasSideEffects( (addr - m->base()) & ~3u );
}

void Esp32S3::qemuReset()   // The SoC reset (EN, esp_restart, panic, watchdog): so do we
{
    resetPeripherals();
    m_booting = true;
    updateStatus();
}
// Note: while EN is low, register writes are ignored (busWrite), see voltChanged()

void Esp32S3::setIrqSource( int source, bool level )
{
    if( !m_link ) return;
    for( size_t i=0; i<m_irqSources.size(); ++i )
        if( m_irqSources[i] == source ) m_link->setIrq( (int)i, level );
}

// ---------------------------------------------------------------------------
// QEMU

QString Esp32S3::findQemu( QString* dataDir )
{
#ifdef Q_OS_WIN
    QString exe = "qemu-system-xtensa.exe";
#else
    QString exe = "qemu-system-xtensa";
#endif
    QStringList candidates;
    if( !m_qemuPath.isEmpty() ) candidates << m_qemuPath;
    QString env = qEnvironmentVariable("SIMULIDE_QEMU");
    if( !env.isEmpty() ) candidates << env;

    QDir appDir( QCoreApplication::applicationDirPath() );
    candidates << appDir.absoluteFilePath("data/qemu/bin/"+exe)       // Windows, Linux
               << appDir.absoluteFilePath("../Resources/qemu/bin/"+exe) // macOS .app bundle
               << appDir.absoluteFilePath("qemu/bin/"+exe);

    for( QString path : candidates )
    {
        QFileInfo fi( path );
        if( fi.isDir() ) fi = QFileInfo( QDir( path ).absoluteFilePath( exe ) );
        if( !fi.exists() ) continue;
        // The ESP32-S3 boot ROM image lives next to the binary, in <prefix>/share/qemu
        QDir share( fi.absolutePath()+"/../share/qemu" );
        *dataDir = share.exists() ? share.absolutePath() : "";
        return fi.absoluteFilePath();
    }
    return "";
}

// Firmware: a merged flash image (2, 4, 8 or 16 MB), or an ESP-IDF build folder (or its
// flash_args file), merged here like `esptool.py merge_bin @flash_args`.
QString Esp32S3::prepareFlash( QString* error )
{
    QDir circDir = QFileInfo( Circuit::self()->getFilePath() ).absoluteDir();
    QFileInfo fi( circDir.absoluteFilePath( m_firmware ) );

    if( fi.isFile() && fi.fileName() != "flash_args" )
    {
        qint64 size = fi.size();
        if( size == 2<<20 || size == 4<<20 || size == 8<<20 || size == 16<<20 ) return fi.absoluteFilePath();
        *error = tr("The firmware must be a merged flash image of 2, 4, 8 or 16 MB,\n"
                    "or an ESP-IDF build folder:\n")+fi.absoluteFilePath();
        return "";
    }
    QString argsFile = fi.isDir() ? QDir( fi.absoluteFilePath() ).absoluteFilePath("flash_args")
                                  : fi.absoluteFilePath();
    QFile file( argsFile );
    if( !file.open( QFile::ReadOnly | QFile::Text ) )
    {
        *error = tr("Firmware not found:\n")+fi.absoluteFilePath();
        return "";
    }
    QDir buildDir = QFileInfo( argsFile ).absoluteDir();
    QStringList tokens = QString::fromUtf8( file.readAll() ).split( QRegularExpression("\\s+"), Qt::SkipEmptyParts );

    // esptool's options: ESP-IDF 5.x writes "--flash_size 16MB", 6.x "--flash-size 16MB"
    // (esptool v5 renamed them; it accepts both, and "--opt=value"). Only the size matters
    // here; "detect" or "keep" (CONFIG_ESPTOOLPY_HEADER_FLASHSIZE_UPDATE, signed apps) leave it
    // to the image header below. Options without a value (--encrypt, --encrypt-files) are
    // followed by an offset, so they don't take the next token.
    QString sizeArg;
    QList<QPair<uint32_t,QString>> parts;
    for( int i=0; i<tokens.size(); ++i )
    {
        QString t = tokens.at(i);
        if( t.startsWith("--") )
        {
            QString opt = t.mid( 2 ), value;
            opt.replace('_', '-');
            int eq = opt.indexOf('=');
            if( eq >= 0 ){ value = opt.mid( eq+1 ); opt = opt.left( eq ); }
            else if( i+1 < tokens.size() && !tokens.at(i+1).startsWith("0x") ) value = tokens.at(++i);
            if( opt == "flash-size" ) sizeArg = value;
            continue;
        }
        bool ok = false;
        uint32_t offset = t.toUInt( &ok, 0 );
        if( ok && i+1 < tokens.size() ) parts.append( { offset, buildDir.absoluteFilePath( tokens.at(++i) ) } );
    }
    if( parts.isEmpty() ){ *error = tr("No images listed in:\n")+argsFile; return ""; }

    QList<QByteArray> images;
    for( auto& part : parts )
    {
        QFile bin( part.second );
        if( !bin.open( QFile::ReadOnly ) ){ *error = tr("Missing firmware part:\n")+part.second; return ""; }
        images.append( bin.readAll() );
    }
    int flashMB = 0;
    if( sizeArg.endsWith("MB") ) flashMB = sizeArg.chopped(2).toInt();
    for( int i=0; i<parts.size() && !flashMB; ++i )   // No size given: the bootloader's header says
    {
        const QByteArray& data = images.at(i);       // (byte 3, bits 7:4: 1, 2, 4, 8, 16 MB ...)
        if( parts.at(i).first == 0 && data.size() > 3 && (uint8_t)data.at(0) == 0xE9 )
            flashMB = 1 << (((uint8_t)data.at(3)) >> 4);
    }
    if( flashMB != 2 && flashMB != 4 && flashMB != 8 && flashMB != 16 ) flashMB = 16;  // The Nano ESP32's

    QByteArray image( flashMB << 20, (char)0xFF );
    for( int i=0; i<parts.size(); ++i )
    {
        const QByteArray& data = images.at(i);
        uint32_t offset = parts.at(i).first;
        if( offset + data.size() > (uint32_t)image.size() ){ *error = tr("Firmware doesn't fit the flash:\n")+parts.at(i).second; return ""; }
        image.replace( offset, data.size(), data );
    }

    QString path = m_tempDir->filePath("flash.bin");
    QFile out( path );
    if( !out.open( QFile::WriteOnly ) || out.write( image ) != image.size() ){
        *error = tr("Can't write a temporary file:\n")+path;
        return "";
    }
    return path;
}

bool Esp32S3::startQemu( QString* error )
{
    QString dataDir;
    QString qemu = findQemu( &dataDir );
    if( qemu.isEmpty() ){
        *error = tr("QEMU for the ESP32-S3 was not found. It ships with SimulIDE in data/qemu;\n"
                    "set \"QEMU executable\" in the properties to use another one.");
        return false;
    }
    delete m_tempDir;
    m_tempDir = new QTemporaryDir();
    if( !m_tempDir->isValid() ){ *error = tr("Can't create a temporary folder."); return false; }

    QString flash = prepareFlash( error );
    if( flash.isEmpty() ) return false;

    QString efuse = m_tempDir->filePath("efuse.bin");   // A new chip: every eFuse 0
    QFile ef( efuse );
    if( !ef.open( QFile::WriteOnly ) || ef.write( QByteArray( 1024, 0 ) ) != 1024 ){
        *error = tr("Can't write a temporary file:\n")+efuse;
        return false;
    }
    ef.close();

    QStringList args;
    if( !dataDir.isEmpty() ) args << "-L" << dataDir;
    args << "-machine" << "esp32s3,simulide=%SERVER%"
         << "-display" << "none" << "-serial" << "null" << "-monitor" << "none"
         << "-drive" << "file="+flash+",if=mtd,format=raw,snapshot=on"
         << "-drive" << "file="+efuse+",if=none,format=raw,id=efuse"
         << "-global" << "driver=nvram.esp32s3.efuse,property=drive,value=efuse"
         << "-icount" << "shift=2,align=off,sleep=off";   // 4 ns per instruction (~250 MHz)
    if( m_psram ) args << "-m" << "8M" << "-global" << "driver=ssi_psram,property=is_octal,value=true";

    std::vector<QemuLink::Window> windows;
    for( Esp32Module* m : m_modules ) windows.push_back( { m->base(), m->size() } );

    uint64_t quantumNs = (uint64_t)(m_quantum*1e9 + 0.5);
    return m_link->start( qemu, args, windows, m_irqSources, quantumNs, error );
}

// ---------------------------------------------------------------------------
// Properties and menu

void Esp32S3::setFirmware( QString f )
{
    if( Simulator::self()->isRunning() ) CircuitWidget::self()->powerCircOff();
    m_firmware = f;
}

void Esp32S3::setQuantum( double q )   // 1 µs to 1 ms
{
    if( q < 1e-6 ) q = 1e-6;
    if( q > 1e-3 ) q = 1e-3;
    m_quantum = q;
}

void Esp32S3::slotLoad()
{
    QString dir = m_lastFirmDir;
    if( !QDir( dir ).exists() ) dir = Circuit::self()->getFilePath();

    QString fileName = QFileDialog::getOpenFileName( nullptr, tr("Load Firmware"), dir,
                       tr("Flash image or ESP-IDF flash_args (*.bin flash_args);;All files (*)") );
    if( fileName.isEmpty() ) return;

    QDir circuitDir = QFileInfo( Circuit::self()->getFilePath() ).absoluteDir();
    setFirmware( circuitDir.relativeFilePath( fileName ) );
    Circuit::self()->setChanged();
    m_lastFirmDir = QFileInfo( fileName ).absolutePath();
    MainWindow::self()->settings()->setValue("lastFirmDir", m_lastFirmDir );
    if( m_propDialog ) m_propDialog->updtValues();
}

QStringList Esp32S3::monitorNames() { return { "UART0", "UART1", "UART2", "USB Serial/JTAG" }; }

void Esp32S3::slotOpenTerm( int num )
{
    QString title = idLabel();
    if( num < 3 ) m_uart[num]->openMonitor( title+" "+monitorNames().at(num), num );
    else          m_usbJtag->openMonitor( title+" USB", 0 );
    m_serialMon = num;
}

void Esp32S3::setSerialMon( int s ) { if( s >= 0 && s < 4 ) slotOpenTerm( s ); }

void Esp32S3::contextMenu( QGraphicsSceneContextMenuEvent* event, QMenu* menu )
{
    QAction* loadAction = menu->addAction( QIcon(":/load.svg"), tr("Load firmware") );
    QObject::connect( loadAction, &QAction::triggered, [=](){ slotLoad(); } );
    menu->addSeparator();

    QMenu* serMonMenu = menu->addMenu( QIcon(":/serialterm.png"), tr("Open Serial Monitor") );
    QStringList names = monitorNames();
    for( int i=0; i<names.size(); ++i )
    {
        QAction* act = serMonMenu->addAction( names.at(i) );
        QObject::connect( act, &QAction::triggered, [=](){ slotOpenTerm( i ); } );
    }
    menu->addSeparator();
    Component::contextMenu( event, menu );
}
