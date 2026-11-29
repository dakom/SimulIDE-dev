/***************************************************************************
 *   Copyright (C) 2012 by Santiago González                               *
 *                                                                         *
 ***( see copyright.txt file at root folder )*******************************/

#include <QApplication>
#include <QAction>
#include <QFileDialog>
#include <QSettings>
#include <QStandardPaths>
#include <QScreen>
#include <QGuiApplication>
#include <QMessageBox>
#include <QSplitter>
#include <QLineEdit>
#include <QPushButton>
#include <QTextStream>
#include <QDebug>
#include <QStyleFactory>
#include <QProcessEnvironment>
#include <QDirIterator>

#include "mainwindow.h"
#include "circuit.h"
#include "componentlist.h"
#include "editorwindow.h"
#include "circuitwidget.h"
#include "filewidget.h"
#include "installer.h"
#include "thememanager.h"
#include "utils.h"

MainWindow* MainWindow::m_pSelf = nullptr;

MainWindow::MainWindow()
          : QMainWindow()
{
    setWindowIcon( QIcon(":/simulide.png") );

    m_pSelf   = this;
    m_circuitW = nullptr;
    m_autoBck = 15;
    m_editorShare = 0.5;
    m_state = "■";
    m_revision = QString( REVNO ).remove("R").toInt();
    m_version = "SimulIDE_"+QString( APP_VERSION )+"-"+QString( REVNO );

    this->setWindowTitle( m_version );

    m_configDir.setPath( QStandardPaths::writableLocation( QStandardPaths::AppDataLocation ) );

    m_settings     = new QSettings( getConfigPath("simulide.ini"), QSettings::IniFormat, this );
    m_compSettings = new QSettings( getConfigPath("compList.ini"), QSettings::IniFormat, this );

    if( m_settings->contains( "120userPath" ) )
        m_userDir = m_settings->value("120userPath").toString();
    else m_userDir = m_settings->value("userPath").toString();

    if( m_userDir.isEmpty() || !QDir( m_userDir ).exists() )
        m_userDir = QDir::homePath();

    // Fonts --------------------------------------
    QFontDatabase::addApplicationFont(":/Ubuntu-R.ttf" );
    QFontDatabase::addApplicationFont(":/Ubuntu-B.ttf" );
    QFontDatabase::addApplicationFont(":/UbuntuMono-B.ttf" );
    QFontDatabase::addApplicationFont(":/UbuntuMono-BI.ttf" );
    QFontDatabase::addApplicationFont(":/UbuntuMono-R.ttf" );
    QFontDatabase::addApplicationFont(":/UbuntuMono-RI.ttf" );

    float scale = 1.0;
    if( m_settings->contains( "fontScale" ) )
    {
        scale = m_settings->value( "fontScale" ).toFloat();
    }else{
        QScreen* screen = QGuiApplication::primaryScreen();
        float dpiX = screen->logicalDotsPerInchX();
        scale = dpiX/96.0;
    }
    setFontScale( scale );

    QString fontName = "Ubuntu";
    if( m_settings->contains("fontName") ) fontName = m_settings->value("fontName").toString();
    setDefaultFontName( fontName );

    QFont df = qApp->font();
    df.setFamily( fontName );
    qApp->setFont( df );
    setFont( df );
    //----------------------------------------------

    QApplication::setStyle( QStyleFactory::create("Fusion") ); //applyStyle();
    m_themeManager = new ThemeManager();

    createWidgets();
    m_circuitW->newCircuit();
    readSettings();

    if( m_autoUpdt ){
        QTimer::singleShot( 5000, CircuitWidget::self()
                           , [=]()->void{ m_installer->checkForUpdates(); } );
    }

    QString backPath = getConfigPath( "backup.sim2" );
    if( QFile::exists( backPath ) )
    {
        QMessageBox msgBox;
        msgBox.setText( tr("Looks like SimulIDE crashed...")+"\n\n"
                       +tr("There is an auto-saved copy of the Circuit\n")
                       +tr("You must save it with any other name if you want to keep it")+"\n\n"
                       +tr("This file will be auto-deleted!!")+"\n");
        msgBox.setInformativeText(tr("Do you want to open the auto-saved copy of the Circuit?"));
        msgBox.setStandardButtons( QMessageBox::Open | QMessageBox::Discard );
        msgBox.setDefaultButton( QMessageBox::Open );

        if( msgBox.exec() == QMessageBox::Open ) CircuitWidget::self()->loadCirc( backPath );
        else                                     QFile::remove( backPath ); // Remove backup file
    }
}
MainWindow::~MainWindow(){ }

void MainWindow::hideGui()
{
    m_sidepanel->hide();
    m_editor->hide();
    m_editorAct->setEnabled( false );
    m_circuitW->hideGui();
    Circuit::self()->setAutoBck( -1 );
}

void MainWindow::showEditor( bool show )
{
    QList<int> sizes = m_mainSplitter->sizes(); // Side panel, Circuit, Editor
    bool hidden = m_editor->QWidget::isHidden();
    int  handle = m_mainSplitter->handleWidth();

    if( show && (hidden || sizes[2] == 0) )
    {
        int width = sizes[1];
        if( hidden ) width -= handle; // Editor brings its handle back

        m_editor->show();
        sizes[2] = qRound( width*m_editorShare );
        sizes[1] = width-sizes[2];
        m_mainSplitter->setSizes( sizes );
    }
    else if( !show && !hidden )
    {
        int width = sizes[1]+sizes[2];
        if( sizes[2] > 0 ) m_editorShare = double( sizes[2] )/width;

        QWidget* focused = QApplication::focusWidget();
        bool hadFocus = focused && m_editor->isAncestorOf( focused );

        m_editor->hide();
        sizes[1] = width+handle; // Give all the space to the Circuit, none to side panel
        sizes[2] = 0;
        m_mainSplitter->setSizes( sizes );

        if( hadFocus ) CircuitView::self()->setFocus();
    }
    m_editorAct->setChecked( show );
}

void MainWindow::updateEditorAction() // Editor can also be collapsed by dragging
{
    m_editorAct->setChecked( !m_editor->QWidget::isHidden() && m_mainSplitter->sizes().at( 2 ) > 0 );
}

void MainWindow::openInEditor( QString file )
{
    if( m_editorAct->isEnabled() ) showEditor( true ); // Disabled if no Gui
    m_editor->loadFile( file );
}

void MainWindow::keyPressEvent( QKeyEvent* event)
{
    if( event->key() == Qt::Key_F5 )
        CircuitWidget::self()->powerCircOn();
    else
        QMainWindow::keyPressEvent( event);
}

void MainWindow::closeEvent( QCloseEvent *event )
{
    if( CircuitWidget::self()->isHiddenGui() ) return;

    if( !m_editor->close() )       { event->ignore(); return; }
    if( !m_circuitW->newCircuit()) { event->ignore(); return; }

    writeSettings();
    event->accept();
}

void MainWindow::readSettings()
{
    restoreGeometry( m_settings->value("geometry" ).toByteArray());
    restoreState(    m_settings->value("windowState" ).toByteArray());
    // Before restoreState(): window hasn't its final size yet, so can't use showEditor() here
    m_editor->setVisible( m_settings->value("Editor/visible", true ).toBool() );
    m_mainSplitter->restoreState( m_settings->value("Centralsplitter/geometry").toByteArray());
    updateEditorAction();
    m_editorShare = m_settings->value("Editor/share", m_editorShare ).toDouble();
    CircuitWidget::self()->splitter()->restoreState( m_settings->value("Circsplitter/geometry").toByteArray());

    m_autoBck = 15;
    if( m_settings->contains("autoBck") ) m_autoBck = m_settings->value("autoBck").toInt();
    Circuit::self()->setAutoBck( m_autoBck );

    m_autoUpdt = 1;
    if( m_settings->contains("autoUpdt") ) m_autoUpdt = m_settings->value("autoUpdt").toInt();

    Theme theme = Theme::Light;
    if ( m_settings->contains("theme") ) theme = (Theme)m_settings->value("theme").toInt();
    ThemeManager::self()->setTheme( theme );
}

void MainWindow::writeSettings()
{
    m_settings->setValue("autoUpdt",  m_autoUpdt );
    m_settings->setValue("autoBck",   m_autoBck );
    m_settings->setValue("fontName",  m_fontName );
    m_settings->setValue("fontScale", m_fontScale );
    m_settings->setValue("geometry",  saveGeometry() );
    m_settings->setValue("windowState", saveState() );
    m_settings->setValue("Centralsplitter/geometry", m_mainSplitter->saveState() );
    m_settings->setValue("Editor/visible", m_editorAct->isChecked() );
    m_settings->setValue("Editor/share", m_editorShare );
    m_settings->setValue("Circsplitter/geometry", CircuitWidget::self()->splitter()->saveState() );
    m_settings->setValue( "theme", (int)ThemeManager::self()->theme() );

    m_installer->writeSettings();
    ComponentList::self()->writeSettings();
    FileWidget::self()->writeSettings();
}

QString MainWindow::loc()
{
    if( m_lang == Chinese )    return "zh_CN";
    if( m_lang == Czech )      return "cz";
    //if( m_lang == Dutch )      return "nl";
    //if( m_lang == French )     return "fr";
    if( m_lang == German )     return "de";
    //if( m_lang == Italian )    return "it";
    //if( m_lang == Russian )    return "ru";
    if( m_lang == Spanish )    return "es";
    //if( m_lang == Portuguese ) return "pt_PT";
    if( m_lang == Pt_Brasil )  return "pt_BR";
    //if( m_lang == Slovak )     return "sk";
    //if( m_lang == Turkish )    return "tr";
    if( m_lang == Traditional_Chinese ) return "zh_TW";

    return "en";
}

void MainWindow::setLoc( QString loc )
{
    Langs lang = English;
    if     ( loc == "zh_CN" ) lang = Chinese;
    else if( loc == "zh_TW" ) lang = Traditional_Chinese;
    else if( loc == "cz" )    lang = Czech;
    //else if( loc == "nl" )    lang = Dutch;
    //else if( loc == "fr" )    lang = French;
    else if( loc == "de" )    lang = German;
    //else if( loc == "it" )    lang = Italian;
    //else if( loc == "ru" )    lang = Russian;
    else if( loc == "es" )    lang = Spanish;
    //else if( loc == "pt_PT" ) lang = Portuguese;
    else if( loc == "pt_BR" ) lang = Pt_Brasil;
    //else if( loc == "sk" )    lang = Slovak;
    //else if( loc == "tr" )    lang = Turkish;

    m_lang = lang;
}

void MainWindow::setLang( Langs lang ) // From appDialog
{
    m_lang = lang;

    QString langF = ":/simulide_"+loc()+".qm";
    if( !QFileInfo::exists( langF) ) m_lang = English;
    settings()->setValue( "language", loc() );
}

void MainWindow::setDefaultFontName( const QString& fontName )
{
    m_fontName = fontName;
}

void MainWindow::setFile( QString file )
{
    m_file = file;
    setWindowTitle( m_state+" "+m_version+" - "+file );
}

void MainWindow::setState( QString state )
{
    m_state = state;
    QString changed = windowTitle().endsWith("*") ? "*" : "";
    setWindowTitle( state+" "+m_version+" - "+m_file+changed );
}

void MainWindow::createEditorAction()
{
    QKeySequence keys( Qt::CTRL | Qt::SHIFT | Qt::Key_E );
    QString text = tr("Show/Hide Code Editor");

    m_editorAct = new QAction( QIcon(":/editorpanel.svg"), text, this );
    m_editorAct->setToolTip( text+" ("+keys.toString( QKeySequence::NativeText )+")" );
    m_editorAct->setStatusTip( text );
    m_editorAct->setShortcut( keys );
    m_editorAct->setCheckable( true );
    m_editorAct->setChecked( true );
    addAction( m_editorAct );

    connect( m_editorAct, &QAction::triggered, this, &MainWindow::showEditor );
}

void MainWindow::createWidgets()
{
    createEditorAction(); // Used by CircuitWidget toolbar

    QWidget *centralWidget = new QWidget( this );
    setCentralWidget(centralWidget);

    QGridLayout *baseWidgetLayout = new QGridLayout( centralWidget );
    baseWidgetLayout->setSpacing( 0 );
    baseWidgetLayout->setContentsMargins(0, 0, 0, 0);

    m_mainSplitter = new QSplitter( this );
    m_mainSplitter->setOrientation( Qt::Horizontal );

    m_sidepanel = new QTabWidget( this );
    m_sidepanel->setTabPosition( QTabWidget::North );
    m_sidepanel->setIconSize( QSize( 20*m_fontScale, 20*m_fontScale ) );
    //QString fontSize = QString::number( int(11*m_fontScale) );
    //m_sidepanel->tabBar()->setStyleSheet("QTabBar { font-size:"+fontSize+"px; }");
    m_mainSplitter->addWidget( m_sidepanel );

    m_listWidget = new QWidget( this );
    QVBoxLayout* listLayout = new QVBoxLayout( m_listWidget );
    listLayout->setSpacing( 6 );
    listLayout->setContentsMargins(0, 2, 0, 0);

    QHBoxLayout* searchLayout = new QHBoxLayout( this );
    searchLayout->setSpacing(1);

    m_searchComponent = new QLineEdit( this );
    QFont font = m_searchComponent->font();
    font.setPixelSize( 12*m_fontScale );
    m_searchComponent->setFont( font );
    m_searchComponent->setFixedHeight( 24*m_fontScale );
    m_searchComponent->setPlaceholderText( " "+tr("Search Components"));
    searchLayout->addWidget( m_searchComponent );
    connect( m_searchComponent, SIGNAL( editingFinished() ),
             this,              SLOT(   searchChanged() ) );

    m_clearButton = new QPushButton( this );
    m_clearButton->setFixedSize( 24*m_fontScale, 24*m_fontScale );
    m_clearButton->setIcon( QIcon(":/remove.svg") );
    m_clearButton->setToolTip( tr("Clear search"));

    searchLayout->addWidget( m_clearButton );
    connect( m_clearButton, SIGNAL( clicked() ),
             this,          SLOT(   clearSearch()) );

    listLayout->addLayout( searchLayout );

    m_installer = new Installer( this );
    m_fileTree  = new FileWidget( this );
    m_circuitW  = new CircuitWidget( this );

    m_components = new ComponentList( m_sidepanel );
    listLayout->addWidget( m_components );

    m_sidepanel->addTab( m_listWidget, QIcon(":/ic2.png")    , "" );
    m_sidepanel->addTab( m_installer , QIcon(":/complib.svg"), "" );
    m_sidepanel->addTab( m_fileTree  , QIcon(":/files.svg")  , "" );

    m_sidepanel->setTabToolTip( 0, tr("Components") );
    m_sidepanel->setTabToolTip( 1, tr("Libraries") );
    m_sidepanel->setTabToolTip( 2, tr("Files") );

    m_mainSplitter->addWidget( m_circuitW );

    m_editor = new EditorWindow( this );
    m_mainSplitter->addWidget( m_editor );
    connect( m_mainSplitter, &QSplitter::splitterMoved, this, &MainWindow::updateEditorAction );

    baseWidgetLayout->addWidget( m_mainSplitter, 0, 0 );

    m_mainSplitter->setSizes( {150, 350, 500} );

    this->showMaximized();
}

void MainWindow::updateIcons()
{
    m_clearButton->setIcon( ThemeManager::self()->icon(":/remove.svg") );
    m_editorAct->setIcon( ThemeManager::self()->icon(":/editorpanel.svg") );
    m_sidepanel->setTabIcon( 0, ThemeManager::self()->icon(":/ic2.png") );
    m_sidepanel->setTabIcon( 1, ThemeManager::self()->icon(":/complib.svg") );
    m_sidepanel->setTabIcon( 2, ThemeManager::self()->icon(":/files.svg") );
}

void MainWindow::clearSearch()
{
    m_searchComponent->clear();
    searchChanged();
}

void MainWindow::searchChanged()
{
    QString filter = m_searchComponent->text();
    m_components->search( filter );
}

QString MainWindow::getHelp( QString name, bool save )
{
    if( save && m_help.contains( name ) ) return m_help.value( name );

    QString help = tr("No help available");
    QString locale = loc();
    QString localeFolder = "";

    if( loc() != "en" ) {
        locale.prepend("_");
        localeFolder = locale + "/";
    }
    else locale = "";

    name = name.toLower().replace( " ", "" );

    QString                dfPath = getFilePath( name+locale, QDir( m_userDir ).absoluteFilePath("help") );
    if( dfPath.isEmpty() ) dfPath = getFilePath( name+locale, m_configDir.absoluteFilePath("help") );
    if( dfPath.isEmpty() ) dfPath = getFilePath( name+locale, ":/help" );
    if( dfPath.isEmpty() ) dfPath = getFilePath( name, QDir( m_userDir ).absoluteFilePath("help") );
    if( dfPath.isEmpty() ) dfPath = getFilePath( name, m_configDir.absoluteFilePath("help") );
    if( dfPath.isEmpty() ) dfPath = getFilePath( name, ":/help" );
    if( dfPath.isEmpty() ) return help;

    if( QFileInfo::exists( dfPath ) )
    {
        help.clear();
        QStringList lines = fileToStringList( dfPath, "MainWindow::getHelp" );
        for( QString line : lines )
        {
            if( line.startsWith("#include") )
            {
                QString file = line.remove("#include ");
                line = getHelp( file );
                help.append( line );
            }
            else help.append( line+"\n" );
        }
    }
    if( save ) m_help[name] = help;
    return help;
}

QString MainWindow::getFilePath( QString filename, QString directory )
{
    QDirIterator it( directory, QDirIterator::Subdirectories );
    while( it.hasNext() ) {
        it.next();
        QFileInfo fileInfo( it.filePath() );
        if( fileInfo.isFile() && fileInfo.baseName() == filename )
            return it.filePath();
    }
    return "";
}

void MainWindow::getUserPath()
{
    QString path = getDirDialog( tr("Select User data directory"), m_userDir );

    setUserPath( path );
}

void MainWindow::setUserPath( QString path )
{
    if( !QFileInfo::exists( path ) ) return;
    m_settings->setValue("120userPath", path);
    m_userDir = path;
}

QString MainWindow::getConfigPath( QString file )
{
    return m_configDir.absoluteFilePath( file );
}

QString MainWindow::getUserFilePath( QString file )
{
    if( m_userDir.isEmpty() ) return "";
    return QDir( m_userDir ).absoluteFilePath( file );
}

QString MainWindow::getDataFilePath( QString file )
{
    QString path = getUserFilePath( file );           // File in user data folder

    if( path.isEmpty() || !QFileInfo::exists( path ) )
        path = getConfigPath("data/"+file );          // File in Config data folder

    if( path.isEmpty() || !QFileInfo::exists( path ) )
        path = ":/"+file;                             // File in SimulIDE resources

    if( path.isEmpty() || !QFileInfo::exists( path ) ) return "";

    return path;
}

QString MainWindow::getCircFilePath( QString file )
{
    if( !Circuit::self() ) return "";

    QString circPath = Circuit::self()->getFilePath();
    if( circPath.isEmpty() ) return "";

    QDir circuitDir = QFileInfo( circPath ).absoluteDir();
    QString path = circuitDir.absoluteFilePath( file );    // Search in Circuit folder
    if( !QFileInfo::exists( path ) )
        path = circuitDir.absoluteFilePath("data/"+file ); // Search in Circuit/data folder

    if( !QFileInfo::exists( path ) ) return "";

    return path;
}

QSettings* MainWindow::settings() { return m_settings; }

QSettings* MainWindow::compSettings() { return m_compSettings; }

#include "moc_mainwindow.cpp"
