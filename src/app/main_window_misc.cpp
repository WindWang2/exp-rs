// main_window_misc.cpp — Settings, help, processing UI, and panel layout
#include "main_window.h"
#include "app/design_tokens.h"
#include "session/session_paths.h"

#include "app_paths.h"
#include "dialogs/help_viewer_dialog.h"
#include "dialogs/preferences_dialog.h"
#include "panels/workspace_browser_panel.h"
#include "operators/framework/tool_path_manager.h"

#include <QApplication>
#include <QCloseEvent>
#include <QCheckBox>
#include <QColor>
#include <QCoreApplication>
#include <QDialog>
#include <QDir>
#include <QDockWidget>
#include <QFile>
#include <QFileInfo>
#include <QFontDatabase>
#include <QFormLayout>
#include <QLabel>
#include <QMenu>
#include <QMessageBox>
#include <QPalette>
#include <QPushButton>
#include <QRegularExpression>
#include <QSet>
#include <QSettings>
#include <QSpinBox>
#include <QStandardPaths>
#include <QStatusBar>
#include <QStyleFactory>
#include <QToolBar>
#include <QVBoxLayout>
#include <QWidgetAction>
#include <QDebug>

#include <algorithm>

#include <qgsbrowserdockwidget.h>
#include <qgsdockwidget.h>
#include <qgsgui.h>
#include <qgsproject.h>

// ── Settings Actions ──────────────────────────────────────────────────────
namespace {

bool loadThemeQss( const QString &relativePath )
{
    const QString qssPath = AppPaths::resolveDataPath( relativePath );
    QFile styleFile( qssPath );
    if ( !styleFile.open( QFile::ReadOnly ) )
        return false;
    const QString source = QString::fromUtf8( styleFile.readAll() );
    styleFile.close();

    // Preferences offer 90–200% (docs/ui-architecture.md §7); clamp defends
    // against a hand-edited setting without silently widening the range.
    const double scale = qBound( 0.9, QSettings().value( QStringLiteral( "preferences/uiScale" ), 1.0 ).toDouble(), 2.0 );
    QFont appFont = QFontDatabase::systemFont( QFontDatabase::GeneralFont );
    appFont.setPointSizeF( appFont.pointSizeF() > 0 ? appFont.pointSizeF() * scale : 10.0 * scale );
    qApp->setFont( appFont );

    static const QRegularExpression fontSizeRe(
        QStringLiteral( "font-size\\s*:\\s*(\\d+(?:\\.\\d+)?)px" ) );
    QString scaled;
    int previousEnd = 0;
    auto it = fontSizeRe.globalMatch( source );
    while ( it.hasNext() )
    {
        const auto match = it.next();
        scaled += source.mid( previousEnd, match.capturedStart() - previousEnd );
        scaled += QStringLiteral( "font-size:%1px" )
                      .arg( match.captured( 1 ).toDouble() * scale, 0, 'f', 1 );
        previousEnd = match.capturedEnd();
    }
    scaled += source.mid( previousEnd );
    qApp->setStyleSheet( scaled );
    return true;
}

void applyLightPalette()
{
    using namespace SicnuUi::Tokens::Light;
    QPalette lightPalette;
    lightPalette.setColor( QPalette::Window, canvas );
    lightPalette.setColor( QPalette::WindowText, inkPrimary );
    lightPalette.setColor( QPalette::Base, panel );
    lightPalette.setColor( QPalette::AlternateBase, raised );
    lightPalette.setColor( QPalette::ToolTipBase, raised );
    lightPalette.setColor( QPalette::ToolTipText, inkPrimary );
    lightPalette.setColor( QPalette::Text, inkPrimary );
    lightPalette.setColor( QPalette::Button, raised );
    lightPalette.setColor( QPalette::ButtonText, inkPrimary );
    lightPalette.setColor( QPalette::BrightText, err );
    lightPalette.setColor( QPalette::Link, mapSelect );
    lightPalette.setColor( QPalette::Highlight, accent );
    lightPalette.setColor( QPalette::HighlightedText, panel );
    lightPalette.setColor( QPalette::PlaceholderText, inkSecondary );
    lightPalette.setColor( QPalette::Disabled, QPalette::Text, inkSecondary );
    lightPalette.setColor( QPalette::Disabled, QPalette::WindowText, inkSecondary );
    lightPalette.setColor( QPalette::Disabled, QPalette::ButtonText, inkSecondary );
    lightPalette.setColor( QPalette::Disabled, QPalette::Button, lineSubtle );
    qApp->setPalette( lightPalette );
}

} // namespace

void QgisDesktopWindow::applyDarkPalette()
{
    // Fusion base palette aligned with Canopy Lab Night surfaces — values come
    // from the shared token layer (Milestone F), not local literals.
    using namespace SicnuUi::Tokens::Dark;
    QPalette darkPalette;
    darkPalette.setColor( QPalette::Window, canvas );
    darkPalette.setColor( QPalette::WindowText, inkPrimary );
    darkPalette.setColor( QPalette::Base, panel );
    darkPalette.setColor( QPalette::AlternateBase, raised );
    darkPalette.setColor( QPalette::ToolTipBase, raised );
    darkPalette.setColor( QPalette::ToolTipText, inkPrimary );
    darkPalette.setColor( QPalette::Text, inkPrimary );
    darkPalette.setColor( QPalette::Button, raised );
    darkPalette.setColor( QPalette::ButtonText, inkPrimary );
    darkPalette.setColor( QPalette::BrightText, err );
    darkPalette.setColor( QPalette::Link, mapSelect );
    darkPalette.setColor( QPalette::Highlight, accent );
    darkPalette.setColor( QPalette::HighlightedText, canvas );
    darkPalette.setColor( QPalette::PlaceholderText, inkSecondary );
    // Same disabled set as the light palette — both themes own their complete
    // role set (ui-architecture §7) rather than only the active roles.
    darkPalette.setColor( QPalette::Disabled, QPalette::Text, inkSecondary );
    darkPalette.setColor( QPalette::Disabled, QPalette::WindowText, inkSecondary );
    darkPalette.setColor( QPalette::Disabled, QPalette::ButtonText, inkSecondary );
    darkPalette.setColor( QPalette::Disabled, QPalette::Button, lineSubtle );
    qApp->setPalette( darkPalette );
}

void QgisDesktopWindow::applyUiTheme( const QString &theme )
{
    if ( QStyle *fusion = QStyleFactory::create( QStringLiteral( "Fusion" ) ) )
        qApp->setStyle( fusion );

    if ( theme == QLatin1String( "dark" ) )
    {
        applyDarkPalette();
        if ( !loadThemeQss( QStringLiteral( "resources/styles-dark.qss" ) ) )
            qWarning( "Could not load dark theme QSS" );
    }
    else
    {
        applyLightPalette();
        if ( !loadThemeQss( QStringLiteral( "resources/styles.qss" ) ) )
            qWarning( "Could not load light theme QSS" );
    }
}

void QgisDesktopWindow::options()
{
    PreferencesDialog dialog(this);
    if (dialog.exec() == QDialog::Accepted)
    {
        ToolPathManager::instance().setGdalPath( dialog.gdalPath() );
        ToolPathManager::instance().setOtbPath( dialog.otbPath() );

        applyUiTheme( dialog.theme() );
        // applyUiTheme re-applied the (possibly rescaled) font and QSS — the
        // ribbon chrome height derives from font metrics, so relayout now or
        // the strip keeps the pre-change height until an unrelated relayout.
        layoutToolbarsUnderRibbon();

        // Log-to-file takes effect after restart (sink is opened in main.cpp at startup).
        if ( dialog.logToFile() )
            statusBar()->showMessage( tr( "Preferences saved (file logging takes effect on next start)" ), 4000 );
        else
            statusBar()->showMessage( tr( "Preferences saved" ), 3000 );
    }
    // The dialog CONSUMED the registered external pages (its own cache is
    // cleared on open); re-register so the next open shows them again.
    registerSessionPreferencesPage();
}

// ── Session resilience: 会话 preferences page (GOAL 02 WP-A) ───────────────

namespace
{
QWidget *createSessionPreferencesPage()
{
    // Free function: QObject::tr (context "QObject"), not QgisDesktopWindow::tr.

    auto *page = new QWidget();
    auto *form = new QFormLayout( page );
    form->setContentsMargins( SicnuUi::Tokens::spacing( 3 ), SicnuUi::Tokens::spacing( 3 ),
                              SicnuUi::Tokens::spacing( 3 ), SicnuUi::Tokens::spacing( 3 ) );

    // Autosave cadence, seconds; 0 = off (GOAL default 4). Write-through:
    // the dialog gives external pages no OK/commit hook (the page is
    // reparented and consumed), and the autosave tick reads the key live,
    // so edits land in QSettings immediately.
    auto *intervalSpin = new QSpinBox( page );
    intervalSpin->setObjectName( QStringLiteral( "sessionAutosaveIntervalSpin" ) );
    intervalSpin->setRange( 0, 600 );
    intervalSpin->setSingleStep( 30 );
    intervalSpin->setSpecialValueText( QObject::tr( "Off" ) );
    intervalSpin->setValue( sicnu::app::session::desktopAutosaveIntervalSec() );
    intervalSpin->setAccessibleName(
        QObject::tr( "Autosave interval (seconds, 0 = off)" ) );
    form->addRow( QObject::tr( "Project autosave interval" ), intervalSpin );
    QObject::connect( intervalSpin, QOverload<int>::of( &QSpinBox::valueChanged ),
                      intervalSpin, []( int value ) {
                          QSettings().setValue(
                              QStringLiteral( "preferences/session/autosaveIntervalSec" ),
                              value );
                      } );

    // Startup behavior (WP-C). Same write-through contract as the interval.
    auto *reopenCheck = new QCheckBox( QObject::tr( "Reopen the last project at startup" ), page );
    reopenCheck->setObjectName( QStringLiteral( "sessionReopenLastProjectCheck" ) );
    reopenCheck->setChecked(
        QSettings().value( QStringLiteral( "preferences/session/reopenLastProject" ), false )
            .toBool() );
    form->addRow( reopenCheck );
    QObject::connect( reopenCheck, &QCheckBox::toggled, reopenCheck, []( bool checked ) {
        QSettings().setValue( QStringLiteral( "preferences/session/reopenLastProject" ),
                              checked );
    } );

    auto *startPageCheck = new QCheckBox( QObject::tr( "Show the start page at startup" ), page );
    startPageCheck->setObjectName( QStringLiteral( "sessionShowStartPageCheck" ) );
    startPageCheck->setChecked(
        QSettings().value( QStringLiteral( "preferences/session/showStartPage" ), true )
            .toBool() );
    form->addRow( startPageCheck );
    QObject::connect( startPageCheck, &QCheckBox::toggled, startPageCheck, []( bool checked ) {
        QSettings().setValue( QStringLiteral( "preferences/session/showStartPage" ), checked );
    } );

    return page;
}
} // namespace

void QgisDesktopWindow::registerSessionPreferencesPage()
{
    const QString title = QObject::tr( "Session" );
    if ( QWidget *cached = PreferencesDialog::unregisterExternalPage( title ) )
        cached->deleteLater();
    PreferencesDialog::registerExternalPage( title, createSessionPreferencesPage() );
}

// ── Processing Actions ─────────────────────────────────────────────────────
void QgisDesktopWindow::quickHealthCheckup()
{
    // Start page's 快速体检 entry (GOAL 02 WP-C): route through the owning
    // dock — the doctor kernel stays untouched (thin-client law).
    if ( m_dataDoctorDock )
    {
        m_dataDoctorDock->show();
        m_dataDoctorDock->raise();
    }
}

void QgisDesktopWindow::showProcessingToolbox()
{
    // Find and raise the processing dock
    for (QDockWidget *dock : findChildren<QDockWidget*>()) {
        if (dock->objectName() == "processingDock") {
            dock->show();
            dock->raise();
            break;
        }
    }
}


// ── Help Actions ──────────────────────────────────────────────────────────
void QgisDesktopWindow::helpContents()
{
    auto *viewer = new HelpViewerDialog( this );
    viewer->setAttribute( Qt::WA_DeleteOnClose );
    viewer->show();
    viewer->raise();
    viewer->activateWindow();
}
void QgisDesktopWindow::checkVersion() { QMessageBox::information(this, tr("Version Information"), tr("SICNU GEO RS Remote-Sensing Image Interpretation Platform v0.9.2-dev")); }
void QgisDesktopWindow::about()
{
    QMessageBox::about(this, tr("About RS Studio"),
        tr("SICNU GEO RS Remote-Sensing Image Interpretation and Analysis Platform\n\n"
           "A professional desktop for remote-sensing data processing and intelligent interpretation\n"
           "Built on Qt 6 and a modern remote-sensing algorithm architecture\n\n"
           "Version: v0.9.2-dev\n\n"
           "Key features:\n"
           "- Full multi-source raster and vector layer support\n"
           "- High-performance multiband rendering with real-time color stretching\n"
           "- Smart CRS and projection transformations\n"
           "- A rich remote-sensing toolbox with asynchronous task scheduling"));
}

void QgisDesktopWindow::loadSampleData()
{
    const QString samplesDir = AppPaths::samplesDataDir();
    QDir dir( samplesDir );
    if ( !dir.exists() )
    {
        QMessageBox::information( this, tr( "Sample Data" ),
                                  tr( "Sample data directory not found.\n"
                                      "Expected data/samples/ at the project root." ) );
        return;
    }

    // Load all sample raster files
    QStringList filters;
    filters << "*.tif" << "*.tiff";
    QFileInfoList files = dir.entryInfoList(filters, QDir::Files);

    int loaded = 0;
    int failed = 0;
    for (const QFileInfo &file : files) {
        if (loadRasterLayer(file.absoluteFilePath()))
            loaded++;
        else
            failed++;
    }

    // Load shapefiles
    filters.clear();
    filters << "*.shp";
    files = dir.entryInfoList(filters, QDir::Files);
    for (const QFileInfo &file : files) {
        if (loadVectorLayer(file.absoluteFilePath()))
            loaded++;
        else
            failed++;
    }

    if ( failed > 0 )
        statusBar()->showMessage(tr("Loaded %1 sample datasets (%2 failed)").arg(loaded).arg(failed), 5000);
    else
        statusBar()->showMessage(tr("Loaded %1 sample datasets").arg(loaded), 5000);
}

void QgisDesktopWindow::showGuidedWorkflows()
{
    // Right-side workbenches share one tab group (ui-architecture §1).
    showRightWorkbenchDock( m_workflowDock );
}

void QgisDesktopWindow::showLabCockpit()
{
    showRightWorkbenchDock( m_labCockpitDock );
}

void QgisDesktopWindow::showTeachingAdmin()
{
    showRightWorkbenchDock( m_teachingAdminDock );
}
namespace
{
// Shell layout contract version. Bumped whenever a layout change makes old
// saved state incompatible (see the restorePanelState history). Single
// source of truth for save / restore / reset — the literal used to be
// duplicated at three sites, so a bump silently left the write sites behind
// and permanently re-triggered the drop-pre-shell-layout branch.
constexpr int kShellLayoutVersion = 11;
} // namespace

void QgisDesktopWindow::restorePanelState()
{
    QSettings settings;
    // v2: product shell (Ribbon + Task panel). Old state restored classic toolbars
    // and a crowded right dock stack that fought the new chrome.
    // v7: full-width top ribbon dock (setCorner Top*→TopDock) — drop prior states.
    // v8: toolbars hosted in chrome strip under ribbon (not TopToolBarArea).
    // v9: hide empty Task Center by default; single task projection.
    // v10: remove band composition rail from top chrome; content-width toolbars.
    // v11: view-oriented shell — Data Manager raised; Layers retitled 视图图层.
    const int savedVersion = settings.value( QStringLiteral( "mainwindow/shellLayoutVersion" ), 0 ).toInt();

    // Exact-version gate: state saved by a NEWER shell must not be restored
    // into this older binary (it may encode dock geometry this build cannot
    // interpret) — the B12 twin of the drop-prior-states rule below. And
    // this binary must not DESTROY that newer state either: rewriting the
    // version marker here would have a v12 build's layout clobbered on the
    // next launch of an older binary. Touch nothing.
    if ( savedVersion > kShellLayoutVersion )
    {
        qWarning( "restorePanelState: saved layout state is from a newer shell "
                  "(version %d > %d) — left untouched",
                  savedVersion, kShellLayoutVersion );
        return;
    }

    if ( savedVersion == kShellLayoutVersion )
    {
        const QByteArray state = settings.value( QStringLiteral( "mainwindow/state" ) ).toByteArray();
        // B12: a restore can legitimately fail (corrupt / foreign-version
        // blob). Ignoring the return means the window silently no-ops while
        // the bad blob comes back on every launch — drop it so the next
        // save rewrites state from the real layout.
        if ( !state.isEmpty() && !restoreState( state ) )
        {
            qWarning( "restorePanelState: saved mainwindow/state is corrupt — dropped" );
            settings.remove( QStringLiteral( "mainwindow/state" ) );
        }
    }
    else
    {
        // Drop pre-shell layout so applyProductShellLayout becomes the baseline.
        settings.remove( QStringLiteral( "mainwindow/state" ) );
        settings.setValue( QStringLiteral( "mainwindow/shellLayoutVersion" ), kShellLayoutVersion );
    }

    const QByteArray geometry = settings.value( QStringLiteral( "mainwindow/geometry" ) ).toByteArray();
    if ( !geometry.isEmpty() && !restoreGeometry( geometry ) )
    {
        qWarning( "restorePanelState: saved mainwindow/geometry is corrupt — dropped" );
        settings.remove( QStringLiteral( "mainwindow/geometry" ) );
    }
}

QMenu *QgisDesktopWindow::createPopupMenu()
{
    // QGIS-style: checkable toggles for panels and toolbars (see QgisApp::createPopupMenu).
    auto *menu = new QMenu( this );
    menu->setObjectName( QStringLiteral( "rsPanelToolbarPopup" ) );
    menu->setToolTipsVisible( true );

    auto makeSectionTitle = [menu]( const QString &title ) {
        auto *titleAction = new QWidgetAction( menu );
        auto *label = new QLabel( QStringLiteral( "<b>%1</b>" ).arg( title ) );
        label->setObjectName( QStringLiteral( "rsMenuSectionTitle" ) );
        label->setMargin( 4 );
        label->setAlignment( Qt::AlignHCenter );
        titleAction->setDefaultWidget( label );
        menu->addAction( titleAction );
    };

    // ── 面板 ──────────────────────────────────────────────────────────────
    makeSectionTitle( tr( "Panels" ) );

    QList<QAction *> panelActions;
    const QList<QDockWidget *> docks = findChildren<QDockWidget *>(
      QString(), Qt::FindDirectChildrenOnly );
    // Also nested docks (some are children of the window via addDockWidget).
    QList<QDockWidget *> allDocks = findChildren<QDockWidget *>();
    QSet<QDockWidget *> seen;
    for ( QDockWidget *dock : allDocks )
    {
        if ( !dock || seen.contains( dock ) )
            continue;
        seen.insert( dock );

        // Ribbon chrome must stay; empty titles are not user-facing panels.
        if ( dock->objectName() == QLatin1String( "rsRibbonDock" ) )
            continue;
        if ( dock->windowTitle().trimmed().isEmpty() )
            continue;
        // Hidden title-bar-only placeholders
        if ( dock->objectName().isEmpty() && !dock->toggleViewAction() )
            continue;

        QAction *act = dock->toggleViewAction();
        if ( !act )
            continue;
        // Append "面板" once (QGIS appends " Panel").
        if ( !act->property( "fixed_title" ).toBool() )
        {
            const QString base = act->text().trimmed();
            if ( !base.isEmpty() && !base.endsWith( tr( "Panel" ) ) )
                act->setText( tr( "%1 Panel" ).arg( base ) );
            act->setProperty( "fixed_title", true );
        }
        panelActions.append( act );
    }

    std::sort( panelActions.begin(), panelActions.end(),
               []( const QAction *a, const QAction *b ) {
                   return a->text().localeAwareCompare( b->text() ) < 0;
               } );
    for ( QAction *a : panelActions )
        menu->addAction( a );

    if ( panelActions.isEmpty() )
    {
        QAction *empty = menu->addAction( tr( "(no panels)" ) );
        empty->setEnabled( false );
    }

    menu->addSeparator();

    // ── 工具栏（Ribbon 下方，最多两行）──────────────────────────────────
    makeSectionTitle( tr( "Toolbar" ) );

    QList<QAction *> toolbarActions;
    const QList<QToolBar *> productBars = { m_mapToolsToolBar, m_digitizeToolBar };
    for ( QToolBar *tb : productBars )
    {
        if ( !tb )
            continue;
        QAction *act = tb->toggleViewAction();
        if ( !act )
            continue;
        if ( act->text().trimmed().isEmpty() )
            act->setText( tb->windowTitle() );
        // Visibility wiring is done once in setupToolbars(); menu only lists actions.
        toolbarActions.append( act );
    }

    for ( QAction *a : toolbarActions )
        menu->addAction( a );

    if ( toolbarActions.isEmpty() )
    {
        QAction *empty = menu->addAction( tr( "(no toolbars)" ) );
        empty->setEnabled( false );
    }
    else
    {
        QAction *hint = menu->addAction( tr( "Tip: toolbars appear below the ribbon (up to two rows)" ) );
        hint->setEnabled( false );
    }

    menu->addSeparator();
    menu->addAction( tr( "Reset Layout" ), this, &QgisDesktopWindow::resetPanelLayout );

    return menu;
}

void QgisDesktopWindow::resetPanelLayout()
{
    QSettings settings;
    settings.remove( QStringLiteral( "mainwindow/state" ) );
    settings.remove( QStringLiteral( "mainwindow/geometry" ) );
    settings.setValue( QStringLiteral( "mainwindow/shellLayoutVersion" ),
                       kShellLayoutVersion );

    // Dock areas back to defaults, then apply product shell visibility.
    if ( m_layersDock )
        addDockWidget( Qt::LeftDockWidgetArea, m_layersDock );
    if ( m_browserDock )
        addDockWidget( Qt::LeftDockWidgetArea, m_browserDock );
    if ( m_layersDock && m_browserDock )
        tabifyDockWidget( m_layersDock, m_browserDock );
    if ( m_taskPanelDock )
        addDockWidget( Qt::RightDockWidgetArea, m_taskPanelDock );
    if ( m_processingDock )
        addDockWidget( Qt::RightDockWidgetArea, m_processingDock );
    if ( m_overviewDock )
        addDockWidget( Qt::RightDockWidgetArea, m_overviewDock );
    if ( m_identifyDock )
        addDockWidget( Qt::RightDockWidgetArea, m_identifyDock );
    if ( m_spectralDock )
        addDockWidget( Qt::RightDockWidgetArea, m_spectralDock );
    if ( m_histogramStretchDock )
        addDockWidget( Qt::RightDockWidgetArea, m_histogramStretchDock );
    if ( m_workflowDock )
        addDockWidget( Qt::RightDockWidgetArea, m_workflowDock );
    if ( m_teachingAdminDock )
        addDockWidget( Qt::RightDockWidgetArea, m_teachingAdminDock );
    if ( m_logDock )
        addDockWidget( Qt::BottomDockWidgetArea, m_logDock );

    // Toolbar defaults on reset: 导航与显示 on, 数字化 off (second row optional).
    if ( m_mapToolsToolBar )
    {
        m_mapToolsToolBar->show();
        if ( m_mapToolsToolBar->toggleViewAction() )
            m_mapToolsToolBar->toggleViewAction()->setChecked( true );
        m_mapToolsToolBar->setProperty( "rsWantVisible", true );
    }
    if ( m_digitizeToolBar )
    {
        m_digitizeToolBar->hide();
        if ( m_digitizeToolBar->toggleViewAction() )
            m_digitizeToolBar->toggleViewAction()->setChecked( false );
        m_digitizeToolBar->setProperty( "rsWantVisible", false );
    }

    applyProductShellLayout();
    layoutToolbarsUnderRibbon();
    statusBar()->showMessage(
      tr( "Layout reset to Ribbon mode (toolbars optional; the Task Center starts collapsed)" ), 3000 );
}

void QgisDesktopWindow::updateWindowTitle()
{
    const QString fileName = QgsProject::instance()->fileName();
    const QString project = fileName.isEmpty()
                                ? tr( "Untitled Project" )
                                : QFileInfo( fileName ).completeBaseName();
    const QString dirtyMarker = m_projectDirty ? QStringLiteral( "*" ) : QString();
    setWindowTitle( tr( "%1%2 — SICNU GEO RS Remote Sensing Platform" ).arg( dirtyMarker, project ) );
}

void QgisDesktopWindow::refreshWorkspaceBrowser()
{
    // Governance content follows the project store; the panel also refreshes
    // itself on entityChanged, but a store open/reopen replaces the backing
    // index, so the shell re-queries explicitly.
    if ( m_workspaceBrowserPanel )
        m_workspaceBrowserPanel->refresh();
}

void QgisDesktopWindow::savePanelState()
{
    QSettings settings;
    if ( settings.value( QStringLiteral( "mainwindow/shellLayoutVersion" ), 0 ).toInt() > kShellLayoutVersion )
        return;
    settings.setValue( QStringLiteral( "mainwindow/state" ), saveState() );
    settings.setValue( QStringLiteral( "mainwindow/geometry" ), saveGeometry() );
    settings.setValue( QStringLiteral( "mainwindow/shellLayoutVersion" ),
                       kShellLayoutVersion );
}

void QgisDesktopWindow::closeEvent( QCloseEvent *event )
{
    // Workbench 7.0 (goal §A): benches and TaskCenter jobs are consulted
    // BEFORE the project-level save prompt so running compute is never
    // silently dropped by quit.
    if (!confirmWorkbenchShutdown(tr("Exit Application")))
    {
        event->ignore();
        return;
    }
    if (!checkUnsavedChanges())
    {
        event->ignore();
        return;
    }
    // Session resilience (GOAL 02 WP-A): a confirmed exit is a clean exit —
    // the open project's autosave sidecar is dropped (GOAL mission: sidecars
    // only ever describe an interrupted session).
    clearAutosaveSidecar( QgsProject::instance()->fileName() );
    savePanelState();
    event->accept();
}
