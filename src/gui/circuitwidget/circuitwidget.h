/***************************************************************************
 *   Copyright (C) 2010 by Santiago González                               *
 *                                                                         *
 ***( see copyright.txt file at root folder )*******************************/

#pragma once

#include <QMenu>
#include <QToolBar>
#include <QVBoxLayout>

#include "circuitview.h"
#include "outpaneltext.h"

class QSplitter;
class QLabel;
class AboutDialog;
class AppDialog;
class InfoWidget;
class CurrentWidget;
class QToolButton;

class CircuitWidget : public QWidget
{
    Q_OBJECT

    public:
        CircuitWidget( QWidget *parent );
        ~CircuitWidget();

 static CircuitWidget* self() { return m_pSelf; }

        void clear();
        void hideGui();
        bool isHiddenGui() { return m_hideGui; }

        void setError( QString error );
        void setMsg(QString msg , int type);

        // "Running", or the step a component is in while it starts up (QEMU starting, firmware
        // booting). GUI thread; an empty step means that component is done. Steps posted by a
        // run that has already stopped are ignored.
        void setRunning();
        void setStartupStep( const void* who, QString step );

        void powerCircOn();
        void powerCircOff();
        void powerCircDebug();
        void pauseDebug();
        void debugPaused();
        void resumeDebug();
        void updtAppDialog();

        void updateIcons();

        void simDebugMessage( QString msg ) { m_outPane.appendLine( msg.remove("\"") ); }

        QSplitter* splitter() { return m_mainSplitter; }
        QSplitter* panelSplitter() { return m_panelSplitter; }
        
    public slots:
        bool newCircuit();
        void openRecentFile();
        void openCirc();
        void loadCirc( QString path );
        void saveCirc( QString file );
        void saveCirc();
        void saveCircAs();
        void powerCirc();
        void pauseCirc();
        void settApp();
        void openInfo();
        void about();

    signals:
        void dataAvailable( int uart, const QByteArray &data );
        
    private:
        void createActions();
        void createToolBars();

 static CircuitWidget* m_pSelf;

        enum { MaxRecentFiles = 20 };
        void updateRecentFiles();
        void updateRecentFileActions();

        bool m_paused;
        bool m_hideGui;
        bool m_showingRun;   // The label shows setRunning()'s message

        QList<QPair<const void*, QString>> m_startupSteps;   // Shown in the order they came

        QVBoxLayout  m_verticalLayout;
        CircuitView  m_circView;
        OutPanelText m_outPane;
        
        QToolBar m_circToolBar;

        QLabel* m_msgLabel;
        CurrentWidget* m_currentWidget;
        InfoWidget* m_infoWidget;

        QSplitter* m_mainSplitter;
        QSplitter* m_panelSplitter;

        QAction* recentFileActs[MaxRecentFiles];
        QAction* newCircAct;
        QAction* openCircAct;
        QAction* saveCircAct;
        QAction* saveCircAsAct;
        QAction* zoomFitAct;
        QAction* zoomSelAct;
        QAction* zoomOneAct;
        QAction* powerCircAct;
        QAction* pauseSimAct;
        QAction* settAppAct;
        QAction* infoAct;
        QAction* aboutAct;
        QAction* aboutQtAct;

        QToolButton* m_fileButton;
        QToolButton* m_infoButton;
        
        QMenu m_fileMenu;
        QMenu m_infoMenu;
        
        QString m_curCirc;
        QString m_lastCircDir;

        AppDialog*   m_appPropW;
        AboutDialog* m_about;
};
