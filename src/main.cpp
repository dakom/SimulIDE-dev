/***************************************************************************
 *   Copyright (C) 2012 by Santiago González                               *
 *                                                                         *
 ***( see copyright.txt file at root folder )*******************************/

#include <QApplication>
#include <QTranslator>
#include <QStandardPaths>
#include <QtGui>

#include "mainwindow.h"
#include "circuitwidget.h"
#include "batchtest.h"
#include "simulator.h"
#include "circuit.h"

void myMessageOutput( QtMsgType type, const QMessageLogContext &context, const QString &msg )
{
    QByteArray localMsg = msg.toLocal8Bit();
    const char* file     = context.file ? context.file : "";
    const char* function = context.function ? context.function : "";
    switch (type) {
    case QtDebugMsg:
        if( CircuitWidget::self() ) CircuitWidget::self()->simDebugMessage( msg );
        fprintf( stderr, "%s \n", localMsg.constData() );
        break;
    case QtInfoMsg:
        fprintf(stderr, "Info: %s (%s:%u, %s)\n", localMsg.constData(), file, context.line, function);
        break;
    case QtWarningMsg:
        fprintf(stderr, "Warning: %s (%s:%u, %s)\n", localMsg.constData(), file, context.line, function);
        break;
    case QtCriticalMsg:
        fprintf(stderr, "Critical: %s (%s:%u, %s)\n", localMsg.constData(), file, context.line, function);
        break;
    case QtFatalMsg:
        fprintf(stderr, "Fatal: %s (%s:%u, %s)\n", localMsg.constData(), file, context.line, function);
        break;
    }
}

// -image <file.png>: with -run, a picture of the circuit when the run ends (4 pixels per unit)
static void saveCircuitImage( QString file )
{
    Circuit* circ = Circuit::self();
    QRectF area = circ->itemsBoundingRect().adjusted(-8,-8, 8, 8 );
    QImage image( (area.size()*4).toSize(), QImage::Format_ARGB32 );
    image.fill( QColor( 175, 175, 180 ) );
    QPainter painter( &image );
    painter.setRenderHint( QPainter::Antialiasing );
    painter.setRenderHint( QPainter::SmoothPixmapTransform );
    circ->render( &painter, QRectF(), area );
    painter.end();
    qDebug() << (image.save( file ) ? "Saved image" : "Can't save image") << file;
}

// -run <ms>: start the loaded circuit, and quit once <ms> of circuit time have been simulated.
// Exit code 0 when it got there, 1 when the simulation stopped first (an error).
static QString s_imageFile;
static void runAndQuit( double ms )
{
    CircuitWidget::self()->powerCircOn();
    QTimer* timer = new QTimer( qApp );
    QObject::connect( timer, &QTimer::timeout, [timer, ms](){
        Simulator* sim = Simulator::self();
        bool done = sim->circTime() >= (uint64_t)(ms*1e9);
        if( !done && sim->isRunning() ) return;
        timer->stop();
        qDebug() << (done ? "Run finished at" : "Simulation stopped at") << sim->circTime()/1e9 << "ms";
        if( !s_imageFile.isEmpty() ) saveCircuitImage( s_imageFile );   // LEDs still lit
        CircuitWidget::self()->powerCircOff();
        QCoreApplication::exit( done ? 0 : 1 );
    });
    timer->start( 20 );
}

QString langFile( QString locale )
{
    QString langF = ":/simulide_"+locale+".qm";

    if( !QFile::exists( langF ) ) langF = "";

    return langF;
}

int main( int argc, char *argv[] )
{
    qInstallMessageHandler( myMessageOutput );

#ifdef _WIN32
    if (AttachConsole(ATTACH_PARENT_PROCESS)) {
        freopen("CONOUT$", "w", stdout);
        freopen("CONOUT$", "w", stderr);
    }
#endif

    QApplication app( argc, argv );

    QSettings settings( QStandardPaths::standardLocations( QStandardPaths::AppDataLocation).first()+"/simulide.ini",  QSettings::IniFormat, 0l );

    QString locale = QLocale::system().name();
    if( settings.contains( "language" ) ) locale = settings.value( "language" ).toString();

    QString langF = langFile( locale );
    if( langF == "" )
    {
        locale = QLocale::system().name().split("_").first();
        langF = langFile( locale );
    }
    if( langF == "" ) langF = ":/simulide_en.qm";

    QTranslator translator;
    if( translator.load( langF ) )
        app.installTranslator( &translator );

    app.setApplicationVersion( APP_VERSION );

    MainWindow window;
    window.setLoc( locale );
    window.show();

    bool noGui = false;
    double runMs = 0;

    for( int i=1; i<argc; ++i )
    {
        QString arg = QString::fromStdString( argv[i] );

        if( arg == "-nogui")
        {
            window.hideGui();
            noGui = true;
        }
        else if( arg == "-run" && i+1 < argc )
        {
            runMs = QString::fromStdString( argv[++i] ).toDouble();
        }
        else if( arg == "-image" && i+1 < argc )
        {
            s_imageFile = QString::fromStdString( argv[++i] );
        }
        else if( arg == "-test" )
        {
            i++;
            if( i >= argc ){
                qDebug() <<"ERROR: missing argument for"<< arg;
                break;
            }
            arg = QString::fromStdString( argv[i] );
            QTimer::singleShot( 500, [arg](){ BatchTest::doBatchTest( arg ); } );
            break;
        }
        else{
            QString file = "file://";
            if( arg.startsWith( file ) ) arg.replace( file, "" ).replace("\r\n", "" ).replace("%20", " ");
#ifdef _WIN32
            if( arg.startsWith( "/" )) arg.remove( 0, 1 );
#endif
            if( !QFile::exists( arg ) ){
                qDebug() <<"ERROR: unrecognized argument"<< arg;
                break;
            }
            if( arg.endsWith(".sim2") || arg.endsWith(".sim1"))
            {
                QTimer::singleShot( 500, CircuitWidget::self()
                                  , [arg,noGui,runMs]()->void{ CircuitWidget::self()->loadCirc( arg );
                                                   if( noGui ) MainWindow::self()->hideGui();
                                                   if( runMs > 0 ) runAndQuit( runMs ); } );
            }
            else{
                QTimer::singleShot( 500, CircuitWidget::self()
                                   , [arg]()->void{ MainWindow::self()->openInEditor( arg ); } );
            }
            break;
        }
    }

    return app.exec();
}

