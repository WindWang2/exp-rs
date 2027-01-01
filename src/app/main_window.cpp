#include "main_window.h"
#include "dialogs/dialog_help_catalog.h"
#include "active_view_host.h"
#include "plugin_ui_invoke_delegate.h"
#include "plugins/framework/plugin_ui_schema_host.h"
#include "shell/secondary_map_view_session.h"
#include "workbench/command_registry.h"
#include "workbench/plugin_command_defs.h"
#include <QPointer>
#include "project_context.h"
#include "operators/algorithms/temporal/temporal_workspace.h"
#include "map_tools/map_tool_manager.h"
#include "map_tools/rs_roi_spectrum_tool.h"
#include "app_paths.h"
#include "qgis_app_facade.h"
#include "widgets/rs_empty_state_widget.h"
#include "qgsguiutils.h"
#include "workbench/workbench_state.h"
#include <QStackedWidget>

#ifdef SICNU_EMBED_PYTHON
#include "widgets/python_script_editor.h"
#endif

#include "classification/qgsclassificationmainwindow.h"
#include "georeferencer/qgsgeoreferencermainwindow.h"
#include "georeferencer/qgsgeoref_image_to_map_window.h"

// Vector editing map tools
#include "qgsmaptooladdfeature.h"
#include "qgsmaptooladdpart.h"
#include "qgsmaptooladdring.h"
#include "qgsmaptoolmovefeature.h"
#include "qgsmaptoolrotatefeature.h"
#include "qgsmaptoolscalefeature.h"
#include "qgsmaptooloffsetcurve.h"
#include "qgsmaptoolreshape.h"
#include "qgsmaptoolsplitfeatures.h"
#include "qgsmaptoolsplitparts.h"
#include "qgsmaptoolsimplify.h"
#include "qgsmaptoolreverseline.h"
#include "qgsmaptoolfillring.h"
#include "qgsmaptooldeletepart.h"
#include "qgsmaptooldeletering.h"
#include "qgsmaptooltrimextendfeature.h"
#include "qgsmaptoolchamferfillet.h"
#include "qgsmaptoolfeaturearray.h"
#include "selecttools/qgsmaptoolselect.h"

// Vertex editing
#include "vertextool/qgsvertextool.h"

// Vector editing infrastructure
#include <qgsadvanceddigitizingdockwidget.h>
#include <qgsmessagebar.h>
#include <qgsundowidget.h>
#include "qgsclipboard.h"
#include "qgsfeatureaction.h"
#include "qgsguivectorlayertools.h"

#include "design_tokens.h"

#include <QAction>
#include <QCoreApplication>
#include <QDebug>
#include <QEvent>
#include <QDateTime>
#include <QDir>
#include <QDockWidget>
#include <QElapsedTimer>
#include <QFile>
#include <QFileInfo>
#include <QMenu>
#include <QMenuBar>
#include <QMessageBox>
#include <QSettings>
#include <QStandardPaths>
#include <QUuid>
#include <QSplitter>
#include <QStatusBar>
#include <QTimer>
#include <QToolBar>
#include <QVBoxLayout>
#include <QWidget>

// Session resilience (GOAL 02)
#include "session/autosave_store.h"
#include "session/crash_record.h"
#include "session/safe_mode.h"
#include "session/shortcut_editor_dialog.h"
#include "notification_store.h"
#include "data_project_serializer.h"
#include "processing/framework/task_center.h"

// QGIS C++ includes
#include <qgsapplication.h>
#include <qgis.h>
#include <qgsmapcanvas.h>
#include <qgsproject.h>
#include <qgsmaptool.h>
#include <qgsmaptoolpan.h>
#include <qgsmaptoolzoom.h>
#include <qgsmaptoolidentify.h>
#include <layertree/qgslayertreeview.h>
#include <qgsdockwidget.h>

// Plugin system
#include <core/plugin_host.h>
#include <core/interfaces/sicnu_plugin_interface.h>
#include <exprs/plugin_registry.h>
#include <exprs/plugin_ui.h>
#include <dialogs/plugin_manager_dialog.h>
#include <dialogs/preferences_dialog.h>
#include <plugins/framework/plugin_runtime_host.h>
#include <plugins/framework/plugin_ui_host.h>
#include "plugin_shell_ui.h"

#ifdef SICNU_EMBED_PYTHON
#include "python/qgis_python.h"
#include "python/sicnu_python_console.h"
#include "python/sicnu_python_api.h"
#include "app/python/sicnu_app_interface.h"
#endif

namespace
{
void applyThemedMapCanvasColor( QgsMapCanvas *canvas );
}

void initShellResources()
{
  static const bool initialized = [] {
    Q_INIT_RESOURCE( icons );
    Q_INIT_RESOURCE( help_content );
    return true;
  }();
  Q_UNUSED( initialized );
}

QgisDesktopWindow::QgisDesktopWindow(QWidget *parent)
    : QMainWindow(parent)
{
    // The product calls this before reading the application icon in main.cpp;
    // test binaries that link only the shell static library still need it.
    initShellResources();
    setWindowTitle( tr( "Untitled Project — SICNU GEO RS Remote Sensing Platform" ) );
    setToolTip( SicnuDialogHelp::shortForTool( QStringLiteral( "main_window" ), windowTitle() ) );
    setWhatsThis( SicnuDialogHelp::htmlForTool( QStringLiteral( "main_window" ), windowTitle() ) );
    setStatusTip( toolTip() );
    resize(1600, 1000);

    qDebug() << "Setting up UI...";
    setupUi();
    qDebug() << "Setting up map canvas...";
    setupMapCanvas();

    qDebug() << "Setting up menu...";
    // The registry is the menu's action authority (setupMenu's addCmd), so it
    // has to exist first (#1031 F-1031-P0-registry: it used to be allocated in
    // setupWorkbenchInfrastructure, long after the menus were built).
    setupCommandRegistry();
    setupMenu(); // builds detached QMenuBar (action host only — not shown)
    qDebug() << "Setting up toolbars...";
    setupToolbars();
    qDebug() << "Setting up dock widgets...";
    setupDockWidgets();

    // One project-scoped Data/Display authority for the main QGIS view.
    const sicnu::display::DisplayViewSpec mainViewSpec{
        m_mapCanvas,
        QgsProject::instance()->layerTreeRoot(),
        QgsProject::instance()->layerStore()
    };
    auto context = sicnu::app::ProjectContext::create( mainViewSpec );
    if ( context )
    {
        m_projectContext = context.take();
        // Catalog seam for revision-aware execution caching + provenance
        // (#667): the project DataManager lives on the GUI thread, matching
        // TaskCenter's affinity rule.
        sicnu::TaskCenter::instance().setCatalog( &m_projectContext->dataManager() );
        sicnu::temporal::setWorkspaceCatalog( &m_projectContext->dataManager() );
    }
    else
        qCritical() << "Failed to create project data context";

    // Temporary compatibility facade over the project Data/Display seam.
    m_activeViewHost = std::make_unique<ActiveViewHost>(
        m_mapCanvas, m_layerTreeView, m_overviewCanvas,
        m_projectContext ? &m_projectContext->dataManager() : nullptr,
        m_projectContext ? &m_projectContext->displayManager() : nullptr,
        m_projectContext ? m_projectContext->mainViewId()
                         : sicnu::display::DisplayViewId{},
        this );
    // TICKET-40: enable the auto-display policy — assets added to the Data
    // Manager are presented on the active view automatically.
    if ( m_activeViewHost->displayManager() )
    {
        m_activeViewHost->displayManager()->setAutoDisplayOnAssetAdded( true );
        // The overview mirrors the main canvas's layers (the SAME QgsMapLayer
        // instances) — the display manager must settle it too before a layer
        // is destroyed (review L P1: overview painter threads).
        m_activeViewHost->displayManager()->setOverviewCanvas( m_overviewCanvas );
    }
    // Data Manager panel needs ProjectContext; setupDockWidgets runs earlier.
    qDebug() << "Setting up Data Manager panel...";
    setupDataManagerPanel();
    qDebug() << "Setting up workbench infrastructure...";
    setupWorkbenchInfrastructure();
    qDebug() << "Setting up ribbon and task panel...";
    setupRibbonAndTaskPanel();
    qDebug() << "Setting up status bar...";
    setupStatusBar();
    qDebug() << "Setting up connections...";
    setupConnections();
    qDebug() << "Restoring panel state...";
    restorePanelState();
    // Must run AFTER restoreState so old QSettings do not resurrect duplicate chrome.
    applyProductShellLayout();

    // Apply saved light/dark theme (Canopy Lab QSS)
    {
        QSettings settings;
        applyUiTheme( settings.value( QStringLiteral( "preferences/theme" ),
                                      QStringLiteral( "light" ) ).toString() );
        applyThemedMapCanvasColor( m_mapCanvas );
    }

    // Load plugins — unless this is a SAFE MODE session (GOAL 02 WP-B):
    // neither the legacy in-process host nor the validated exprs registry
    // loads, so third-party code cannot be the fault source being hunted.
    if ( !sicnu::app::session::safeModeActive() ) {
    qDebug() << "Loading plugins...";
    m_pluginHost = std::make_unique<PluginHost>();
#ifdef SICNU_EMBED_PYTHON
    m_appInterface = std::make_unique<SicnuAppInterface>( this, m_activeViewHost.get(), m_projectContext.get() );
    m_appInterface->setPluginMenu( appMenuBar()->addMenu( tr( "Plugins" ) ) );
    m_pluginHost->setAppInterface(m_appInterface.get());
#endif
    // Review P1-5: the legacy in-process channel no longer dlopens every
    // library in <app>/../plugins. Only the first-party modules this build
    // ships are allowlisted; third-party native plugins must go through the
    // validated exprs registry below (manifest, id, checksum checks).
    m_pluginHost->setTrustedNativePlugins( { QStringLiteral( "processing_plugin" ),
                                             QStringLiteral( "layer_tree_plugin" ) } );
    m_pluginHost->loadPlugins(QCoreApplication::applicationDirPath() + "/../plugins");
    for (const QString &pluginName : m_pluginHost->loadedPlugins()) {
        SicnuPluginInterface *plugin = m_pluginHost->plugin(pluginName);
        if (!plugin) continue;

        // Add plugin widgets as dock widgets
        if (QWidget *widget = plugin->createWidget(this)) {
            auto *dock = new QgsDockWidget(plugin->name(), this);
            dock->setObjectName("plugin_" + plugin->name().toLower().replace(" ", "_"));
            dock->setWidget(widget);
            addDockWidget(Qt::RightDockWidgetArea, dock);
        }
        // Plugin menus go inside the Plugins QMenu (never as flat menubar
        // actions: #1097 — flat top-level actions on the hidden menubar are
        // invisible to the ribbon app-menu projection).
        {
            QMenu *pluginsMenu = nullptr;
#ifdef SICNU_EMBED_PYTHON
            if ( m_appInterface )
                pluginsMenu = m_appInterface->pluginMenu();
#endif
            if ( !pluginsMenu )
            {
                for ( QAction *menuAction : appMenuBar()->actions() )
                {
                    if ( menuAction->menu() && menuAction->menu()->title() == tr( "Plugins" ) )
                    {
                        pluginsMenu = menuAction->menu();
                        break;
                    }
                }
            }
            if ( !pluginsMenu )
                pluginsMenu = appMenuBar()->addMenu( tr( "Plugins" ) );
            for ( QAction *action : plugin->menuActions() )
                pluginsMenu->addAction( action );
        }
        // Add plugin toolbar actions to the visible product toolbar. Simply
        // iterating over them here used to drop every contribution silently.
        const QList<QAction *> pluginToolbarActions = plugin->toolbarActions();
        if ( m_mapToolsToolBar && !pluginToolbarActions.isEmpty() )
        {
            m_mapToolsToolBar->addSeparator();
            for ( QAction *action : pluginToolbarActions )
                m_mapToolsToolBar->addAction( action );
        }
        statusBar()->showMessage(tr("Plugin '%1' loaded").arg(plugin->name()), 3000);
    }

    // ExpRS Developer Platform 3.0: bootstrap the plugin runtime, eagerly
    // load validated native plugins (GUI context), and pull UI contributions.
    // Docks/actions/settings pages attach through PluginUiHost — the plugin
    // never touches this window.
    {
        exprs::PluginRegistryOptions exprsPluginOptions;
        exprsPluginOptions.appDir = QCoreApplication::applicationDirPath().toStdString();
        exprsPluginOptions.installDataDir =
            ( QCoreApplication::applicationDirPath() + "/../share/exp-rs" ).toStdString();
        sicnu::plugins::bootstrapPluginRuntime( exprsPluginOptions );
        auto *uiHost = sicnu::plugins::PluginUiHost::instance();
        // Reuse the EMBED-created 插件 menu when present so the bar never
        // ends up with two menus of the same title.
        QMenu *exprsPluginMenu = nullptr;
        for ( QAction *menuAction : appMenuBar()->actions() ) {
            if ( menuAction->menu() && menuAction->menu()->title() == tr( "Plugins" ) ) {
                exprsPluginMenu = menuAction->menu();
                break;
            }
        }
        if ( !exprsPluginMenu )
            exprsPluginMenu = appMenuBar()->addMenu( tr( "Plugins" ) );
        // Reverse-ownership sink (issue #747): plugin docks/actions/pages are
        // attached and released THROUGH the shell, so unload can detach and
        // delete them while the plugin binary is still mapped.
        m_exprsShellUi = new ExprsPluginShellUi( this, exprsPluginMenu );
        // Review A3: when a plugin's UI is released, its registry commands
        // go with it — a reload can re-register cleanly.
        m_exprsShellUi->setCommandReleaseHook( [this]( const QString &pluginId ) {
            if ( m_commandRegistry )
                m_commandRegistry->unregisterCommandsMatching(
                    QStringLiteral( "plugin.%1." ).arg( pluginId ) );
        } );
        uiHost->setShellSink( m_exprsShellUi );
        // Workbench 9.0 M8: declarative out-of-process UI (protocol 1.1)
        // renders through the SAME reverse-ownership sink; events reach the
        // worker via the production invoke delegate.
        sicnu::plugins::PluginUiSchemaRenderer::instance()->setShellSink( m_exprsShellUi );
        const auto exprsLoaded = exprs::PluginRegistry::instance().loadAllValidated();
        for ( const std::string &pluginIdStd : exprsLoaded ) {
            const QString pluginId = QString::fromStdString( pluginIdStd );
            // #2782: value snapshot — the old internal-vector pointer could
            // dangle against a concurrent lazy load / unload.
            const std::optional<exprs::LoadedPlugin> loaded =
                exprs::PluginRegistry::instance().loaded( pluginIdStd );
            if ( loaded && loaded->uiContribution )
                uiHost->attachCollectedUi(
                    pluginId, static_cast<exprs::UiContributionV1 *>( loaded->uiContribution ) );

            // Declarative path: describe → render → attach. ok=false is the
            // normal "no declarative UI" answer (E6008) — not a failure.
            const Json::Value described =
                sicnu::plugins::PluginRuntimeHost::instance().describePluginUiSchema( pluginIdStd );
            if ( described.get( "ok", false ).asBool() && described.isMember( "schema" ) )
            {
                QString renderError;
                sicnu::plugins::PluginUiSchemaRenderer::instance()->attachPluginSchema(
                    pluginId, described["schema"],
                    std::make_unique<sicnu::app::PluginUiInvokeDelegate>( pluginId ),
                    renderError );
                registerPluginCommands( pluginId );
            }
        }
        // Plugin Manager entry point.
        exprsPluginMenu->addSeparator();
        exprsPluginMenu->addAction( tr( "Plugin Manager..." ), this, [this] {
            PluginManagerDialog dialog( this );
            dialog.exec();
        } );
    } // end of the exprs plugin bootstrap block

    } // if (!safeModeActive) — plugin systems stay unloaded in safe mode.

    // The detached menubar is hidden, so actions hosted only on it never see
    // Shortcut events — re-host every shortcut-bearing action on the window.
    forwardActionShortcutsToWindow();

    // Re-assert top chrome after any code path that might have touched menuBar().
    applyProductShellLayout();

#ifdef SICNU_EMBED_PYTHON
    // Initialize Python API with active view host (ADR 0043: no direct canvas).
    SicnuPythonApi::instance().setActiveViewHost(m_activeViewHost.get());
    // #1747 via Python (R28-T03): route the Python save through the SAME
    // preflight the UI save uses — a Python save must never strip the
    // SICNU project block by bypassing refuseUnserializableProjectData.
    SicnuPythonApi::instance().setSaveProjectDelegate([this]() {
        if (refuseUnserializableProjectData())
            return false;
        const bool wrote = QgsProject::instance()->write();
        const QString projectSaveNotice =
            property( "sicnuPendingProjectSaveNotice" ).toString();
        setProperty( "sicnuPendingProjectSaveNotice", QString() );
        if ( !wrote )
        {
            statusBar()->showMessage( tr( "Failed to save project" ), 4000 );
            return false;
        }
        statusBar()->showMessage( tr( "Project saved" ), 3000 );
        if ( !projectSaveNotice.isEmpty() )
            QMessageBox::warning( this, tr( "Mission Context" ), projectSaveNotice );
        return true;
    });
#endif

    // Initialize CRS display from project
    updateCrsDisplay();

    // Session resilience (GOAL 02 WP-D): snapshot the FACTORY sequences
    // first — the editor's "restore default" must reach the build's real
    // default even after the overrides below changed the live actions
    // (review #2 F-02).
    for ( QAction *action : findChildren<QAction *>() )
    {
      if ( !action->objectName().isEmpty() && !action->shortcut().isEmpty() )
        m_factoryShortcuts.insert( action->objectName(), action->shortcut() );
    }
    // …then apply persisted shortcut overrides once, after the menus
    // registered their actions.
    sicnu::app::session::ShortcutEditorDialog::applyPersistedShortcuts( this );

    // Session resilience (GOAL 02 WP-A): project autosave.
    startAutosaveTimer();
    registerSessionPreferencesPage();

    qDebug() << "Window initialized";
}

// ── Session resilience: autosave (GOAL 02 WP-A) ────────────────────────────

namespace
{
constexpr int kAutosavePollSeconds = 15;
constexpr int kAutosaveDefaultIntervalSec = 120;
constexpr int kAutosaveIntervalFloorSec = 30;
constexpr int kAutosaveIntervalCeilingSec = 600;
constexpr const char *kAutosaveIntervalKey = "preferences/session/autosaveIntervalSec";
constexpr qint64 kAutosaveBudgetMs = 2000; // GOAL default 4: single save ≤ 2 s.
constexpr int kAutosaveFlushMs = 5000;     // ADR 0226: close-flush bound for the in-flight publish.
} // namespace

int sicnu::app::session::desktopAutosaveIntervalSec()
{
  int intervalSec = QSettings()
                        .value( QLatin1String( kAutosaveIntervalKey ),
                                kAutosaveDefaultIntervalSec )
                        .toInt();
  if ( intervalSec < 0 )
    intervalSec = 0;
  else if ( intervalSec > 0 )
    intervalSec = qBound( kAutosaveIntervalFloorSec, intervalSec,
                          kAutosaveIntervalCeilingSec );
  return intervalSec;
}

void QgisDesktopWindow::startAutosaveTimer()
{
  if ( !m_autosaveTimer )
  {
    m_autosaveTimer = new QTimer( this );
    m_autosaveTimer->setTimerType( Qt::CoarseTimer );
    // Fixed poll cadence; autosaveTick decimates it into the configured
    // interval so a preference change applies on the next tick, and 0=off
    // needs no timer re-arming.
    connect( m_autosaveTimer, &QTimer::timeout, this, &QgisDesktopWindow::autosaveTick );
  }
  m_autosaveTimer->start( kAutosavePollSeconds * 1000 );
}

void QgisDesktopWindow::autosaveTick()
{
  // Crash-record payload refresh runs on every poll tick, project or not:
  // the record must describe the session even when nothing is autosavable.
  updateCrashPayload();

  QgsProject *project = QgsProject::instance();
  if ( project->fileName().isEmpty() || !project->isDirty() )
    return;

  const int intervalSec = sicnu::app::session::desktopAutosaveIntervalSec();
  if ( intervalSec <= 0 )
    return;
  // UI3-02-F13 (ADR 0224): the EFFECTIVE interval carries the adaptive
  // backoff stretched after over-budget writes (bounded: never below the
  // configured value, at most 8× it).
  const qint64 effectiveIntervalMs =
    static_cast<qint64>( m_autosaveBackoff.effectiveIntervalSec( intervalSec ) ) * 1000LL;
  const qint64 nowMs = QDateTime::currentMSecsSinceEpoch();
  if ( m_lastAutosaveMs != 0 && nowMs - m_lastAutosaveMs < effectiveIntervalMs )
    return;

  // project->write runs on this thread. A canvas redraw already owns the
  // same thread; wait for the next poll instead of stacking the two stalls.
  // The interval clock is not moved, so the deferred save still happens.
  if ( m_mapCanvas && m_mapCanvas->isDrawing() )
    return;

  writeAutosaveSidecar();
}

bool QgisDesktopWindow::writeAutosaveSidecar()
{
  QgsProject *project = QgsProject::instance();
  const QString projectPath = project->fileName();
  if ( projectPath.isEmpty() || !m_projectContext )
    return false;
  // Sidecars describe UNSAVED state only; a clean project has nothing to
  // autosave and the guard below would wrongly re-mark it dirty (the poll
  // tick already filters, but this is also a public entry — D-015).
  if ( !project->isDirty() )
    return false;

  // ADR 0226: a publish is already in flight — MERGE, don't queue: the
  // completion re-drives exactly one more write with the current state once
  // it lands. Nothing serializes and nothing touches the sidecar here. This
  // covers ANY in-flight job, not only this project's (review R2-P2-1):
  // right after a project switch the still-publishing OLD job would
  // otherwise make this write start-fail with a misleading error + backoff
  // stretch; merging re-drives the NEW project as soon as the old job lands.
  if ( m_autosaveWriter.busy() )
  {
    m_autosavePendingDirty = true;
    return true;
  }

  // A project the save guard refuses to serialize must never get a stripped
  // autosave copy (#1747 family). Skip + one notification per state, never a
  // modal box from a timer (GOAL default 2).
  const sicnu::data::Result<void> preflight =
    sicnu::app::DataProjectSerializer::canWrite( *m_projectContext );
  if ( !preflight )
  {
    if ( !m_autosavePreflightNotified )
    {
      m_autosavePreflightNotified = true;
      QStringList details;
      for ( const sicnu::data::Diagnostic &diagnostic : preflight.diagnostics() )
        details.append( QStringLiteral( "[%1] %2" )
                          .arg( diagnostic.code, diagnostic.message ) );
      notifyAutosaveIssue( tr( "Autosave skipped (the project contains unserializable data; no copy is made until it saves cleanly):\n%1" )
                             .arg( details.join( QLatin1Char( '\n' ) ) ) );
    }
    return false;
  }

  const std::string sidecarDir =
    sicnu::app::session::AutosaveStore::sidecarDirFor( projectPath.toStdString() );
  if ( sidecarDir.empty() )
    return false;
  if ( !QDir( QString::fromStdString( sidecarDir ) ).mkpath( QStringLiteral( "." ) ) )
  {
    notifyAutosaveIssue( tr( "Cannot create the autosave directory:\n%1" )
                           .arg( QString::fromStdString( sidecarDir ) ) );
    return false;
  }

  // ── ADR 0226: stage the bytes on fast local media ──
  // QgsProject has no public document-without-file API (writeProject is a
  // signal; the assembly lives in the private writeProjectFile), so the
  // staging bytes come from a plain QgsProject::write into the OS temp
  // location; the AutosaveWriter worker does the slow sidecar publish.
  const QString stagingDir = QStandardPaths::writableLocation( QStandardPaths::TempLocation );
  if ( stagingDir.isEmpty() || !QDir( stagingDir ).mkpath( QStringLiteral( "." ) ) )
  {
    notifyAutosaveIssue( tr( "Cannot create the autosave directory:\n%1" ).arg( stagingDir ) );
    return false;
  }
  const QString stagingCopy = QDir( stagingDir ).absoluteFilePath(
    QStringLiteral( "sicnu-autosave-%1-%2.qgs" )
      .arg( QCoreApplication::applicationPid() )
      .arg( QUuid::createUuid().toString( QUuid::WithoutBraces ) ) );

  QElapsedTimer stageTimer;
  stageTimer.start();
  // The ADR 0224 backoff is fed the write's OWN wall time (serialize +
  // worker publish); event-loop delivery latency is deliberately excluded —
  // a queued completion delayed by a busy UI must not invent a slow write
  // (D-10). `budget` carries both numbers behind an elapsed() accessor so
  // the UI3-02-F13 source pin keeps its truthful form.
  struct AutosaveWriteBudget
  {
    qint64 serializeMs = 0;
    qint64 publishMs = 0;
    qint64 elapsed() const { return serializeMs + publishMs; }
  } budget;

  // pathResolver() uses the write TARGET as its relative base, so the staged
  // write forces Absolute path mode (restored right after) — otherwise the
  // sidecar would carry temp-dir-relative layer sources that recovery cannot
  // resolve. The worker repairs the Paths/Absolute ENTRY inside the bytes
  // back to the project's own state; the absolute SOURCES stay (a listed,
  // recovery-safe difference — ADR 0226).
  const QString originalAbsoluteEntry =
    project->readEntry( QStringLiteral( "Paths" ), QStringLiteral( "/Absolute" ) );
  const bool forceAbsolute =
    originalAbsoluteEntry.isNull()
    || originalAbsoluteEntry.compare( QLatin1String( "true" ), Qt::CaseInsensitive ) != 0;
  if ( forceAbsolute )
    project->setFilePathStorage( Qgis::FilePathType::Absolute );

  bool jobAccepted = false;
  // The sidecar copy must carry the SICNU data catalog but must NEVER run
  // the full writeProject handlers: onProjectWrite also persists the mission
  // authority and can raise modal dialogs — none of that may fire from a
  // timer. Detach this window's handler for the staged write, embed the
  // serializer through a dedicated temporary handler, then restore.
  // UI3-02-F12: the canWrite() preflight above is advisory — the real
  // serialization can still fail here. A copy written WITHOUT the catalog
  // recovers a project whose datasets/labels are gone, so the failure is
  // reported to the user (non-modal: this runs from a timer), not just
  // logged.
  bool catalogEmbedded = true;
  QStringList catalogDiagnostics;
  const QMetaObject::Connection sidecarWriteHandler = connect(
    project, &QgsProject::writeProject, this, [&]( QDomDocument &doc ) {
      const sicnu::app::DataProjectSerializer serializer;
      const sicnu::data::Result<void> written = serializer.write( doc, *m_projectContext );
      if ( !written )
      {
        catalogEmbedded = false;
        for ( const sicnu::data::Diagnostic &diagnostic : written.diagnostics() )
          catalogDiagnostics.append( QStringLiteral( "[%1] %2" )
                                       .arg( diagnostic.code, diagnostic.message ) );
        qWarning( "autosave: SICNU data catalog not embedded: %s",
                  qUtf8Printable( catalogDiagnostics.join( QLatin1Char( '\n' ) ) ) );
      }
    } );
  QObject::disconnect( project, &QgsProject::writeProject, this,
                       &QgisDesktopWindow::onProjectWrite );

  const std::string sidecarCopy =
    sicnu::app::session::AutosaveStore::sidecarProjectPathFor( projectPath.toStdString() );
  const QString sidecarCopyQt = QString::fromStdString( sidecarCopy );

  // Exception safety (review #2 F-03): the guard is the SINGLE restoration
  // point — on every exit path (success, staging failure, throw) it restores
  // what QgsProject::write mutated: mFile re-pointed at the project BEFORE
  // the I/O (#1097), the dirty flag re-set (the sidecar was NOT saved), the
  // window's writeProject handler swapped back for onProjectWrite (later
  // real saves keep publishing the mission sidecar), the project's OWN
  // Paths/Absolute entry restored (D-2), an unconsumed staging file removed,
  // and a staged attachments archive removed with it (review R2-P3-7) so a
  // REJECTED job cannot orphan it in TempLocation — the ADR follow-up only
  // covers crash orphans, not ordinary error paths.
  const QString stagedAttachments =
    stagingDir + QStringLiteral( "/%1_attachments.zip" )
                  .arg( QFileInfo( stagingCopy ).completeBaseName() );
  struct WriteScopeGuard
  {
    QgisDesktopWindow *window;
    QgsProject *project;
    const QString &projectPath;
    QMetaObject::Connection handler;
    const QString &stagingCopy;
    const QString &stagingAttachments;
    const bool *jobAccepted;
    const QString &originalAbsoluteEntry;
    bool entryForced;
    ~WriteScopeGuard()
    {
      project->setFileName( projectPath );
      project->setDirty( true );
      if ( entryForced )
      {
        // Restore the project's own path-mode entry: explicit values stay
        // explicit, an absent entry goes back to absent (D-2).
        if ( originalAbsoluteEntry.isNull() )
          project->removeEntry( QStringLiteral( "Paths" ), QStringLiteral( "/Absolute" ) );
        else
          project->setFilePathStorage( Qgis::FilePathType::Relative );
      }
      if ( handler )
        QObject::disconnect( handler );
      QObject::connect( project, &QgsProject::writeProject, window,
                        &QgisDesktopWindow::onProjectWrite );
      if ( !*jobAccepted )
      {
        QFile::remove( stagingCopy );
        QFile::remove( stagingAttachments );
      }
    }
  } guard{ this, project, projectPath, sidecarWriteHandler, stagingCopy,
           stagedAttachments, &jobAccepted, originalAbsoluteEntry, forceAbsolute };

  const bool staged = project->write( stagingCopy );
  budget.serializeMs = stageTimer.elapsed();

  if ( !staged )
  {
    chargeFailedAutosave( budget.elapsed() );
    notifyAutosaveIssue( tr( "Failed to write the autosave copy:\n%1" )
                           .arg( stagingCopy ) );
    return false;
  }

  if ( !catalogEmbedded )
  {
    // UI3-02-F12: canWrite() passed but the catalog serializer failed. The
    // staged file is discarded and no job is enqueued, so nothing invalid —
    // catalog-less or torn — can ever reach the sidecar (the crash-or-valid
    // protocol runs entirely inside the worker's publish stage).
    chargeFailedAutosave( budget.elapsed() );
    notifyAutosaveIssue( tr( "The autosave copy was written WITHOUT the SICNU data catalog — "
                             "recovery from it would lose datasets and labels:\n%1" )
                           .arg( catalogDiagnostics.join( QLatin1Char( '\n' ) ) ) );
    return false;
  }

  sicnu::app::session::AutosavePublishJob job;
  job.projectPath = projectPath.toStdString();
  job.stagingCopyPath = stagingCopy.toStdString();
  // Faithful port: the sync write put an attachments archive beside the
  // TARGET; the staged write puts it beside the staging file (named after
  // the staging base, hoisted above the scope guard) and the worker moves it
  // into the sidecar directory before the marker publish.
  if ( QFileInfo::exists( stagedAttachments ) )
  {
    job.stagingAttachmentsPath = stagedAttachments.toStdString();
    job.sidecarAttachmentsPath =
      ( QFileInfo( sidecarCopyQt ).absolutePath()
        + QStringLiteral( "/%1_attachments.zip" )
          .arg( QFileInfo( sidecarCopyQt ).completeBaseName() ) )
        .toStdString();
  }
  job.hasOriginalAbsoluteEntry = !originalAbsoluteEntry.isNull();
  job.originalAbsoluteEntry = originalAbsoluteEntry.toStdString();
  sicnu::app::session::AutosaveSummary summary;
  summary.savedAtMs = sicnu::app::session::autosaveNowMs();
  summary.sourceProjectPath = projectPath.toStdString();
  summary.summary = tr( "%1 layer(s)" ).arg( project->count() ).toStdString();
  job.summary = summary;

  auto handleResult =
    [this, budget, projectPath]( const sicnu::app::session::AutosavePublishJob &,
                                 const sicnu::app::session::AutosavePublishResult &result ) mutable
  {
    budget.publishMs = result.backgroundMs;
    switch ( result.status )
    {
      case sicnu::app::session::AutosavePublishResult::Status::Ok:
      {
        if ( budget.elapsed() > kAutosaveBudgetMs )
          notifyAutosaveIssue( tr( "Autosave took %1 ms (over the 2 s budget)" ).arg( budget.elapsed() ) );
        // UI3-02-F13 (ADR 0224): the adaptive backoff is fed the write's
        // own wall time — serialize + background publish — with delivery
        // latency excluded; slow media stretches the interval exactly as
        // before, and a changed effective interval is announced.
        if ( m_autosaveBackoff.onWriteCompleted( budget.elapsed(), kAutosaveBudgetMs ) )
        {
          const int configuredSec = sicnu::app::session::desktopAutosaveIntervalSec();
          const int effectiveSec = m_autosaveBackoff.effectiveIntervalSec( configuredSec );
          if ( effectiveSec > configuredSec )
            notifyAutosaveIssue( tr( "Slow autosave writes: the autosave interval is stretched to %1 s (configured %2 s) until writes finish within the budget again" )
                                   .arg( effectiveSec )
                                   .arg( configuredSec ) );
          else
            notifyAutosaveIssue( tr( "Autosave writes are within budget again: the autosave interval is back to the configured %1 s" )
                                   .arg( configuredSec ) );
        }
        qDebug() << "Autosaved sidecar for" << projectPath;
        break;
      }
      case sicnu::app::session::AutosavePublishResult::Status::CopyFailed:
      case sicnu::app::session::AutosavePublishResult::Status::MarkerFailed:
        // The publish stage kept the previous copy + marker intact —
        // charge the failure like any failed attempt (clock moves, backoff
        // stretches) and report the typed cause. The typed cause is posted
        // FIRST so the ADR 0224 stretch lands last: the notification store
        // collapses same-source writes within 250 ms (latest wins) and the
        // surviving row then carries the interval change.
        notifyAutosaveIssue( tr( "Background autosave write failed — the previous autosave copy was kept:\n%1" )
                               .arg( QString::fromStdString( result.error ) ) );
        chargeFailedAutosave( budget.elapsed() );
        break;
      case sicnu::app::session::AutosavePublishResult::Status::Abandoned:
        // Superseded by a flush/clear: no notification, no backoff charge.
        break;
    }
    // In-flight merge (ADR 0226): exactly one more write with the current
    // state — never a queue.
    if ( m_autosavePendingDirty )
    {
      m_autosavePendingDirty = false;
      writeAutosaveSidecar();
    }
  };

  if ( !m_autosaveWriter.start( job, this, handleResult ) )
  {
    // Unreachable from this thread (the entry merge consumes every in-flight
    // case, and only this GUI thread starts jobs), kept as a typed failure
    // path: a start race must not drop the autosave silently.
    chargeFailedAutosave( budget.elapsed() );
    notifyAutosaveIssue( tr( "Failed to start the background autosave write" ) );
    return false;
  }
  jobAccepted = true;

  // Clock anchored at staging acceptance, not publish completion (review
  // R2-P3-10): publish-duration anchoring would need a second timestamp
  // hop; the effective drift is one publish tail per write — the same stall
  // class the synchronous write used to cost on every tick.
  m_lastAutosaveMs = summary.savedAtMs;
  m_autosavePreflightNotified = false;
  qDebug() << "Autosave staged for" << projectPath;
  return true;
}

void QgisDesktopWindow::chargeFailedAutosave( qint64 elapsedMs )
{
  // A failed attempt must move the interval clock and stretch the backoff.
  // Leaving m_lastAutosaveMs at 0 makes every 15 s poll call write() again.
  // The project stays dirty (WriteScopeGuard). Do not publish an Ok marker
  // for a copy this attempt did not commit.
  m_lastAutosaveMs = QDateTime::currentMSecsSinceEpoch();
  qint64 charged = elapsedMs;
  if ( charged <= kAutosaveBudgetMs )
    charged = kAutosaveBudgetMs + 1;
  if ( m_autosaveBackoff.onWriteCompleted( charged, kAutosaveBudgetMs ) )
  {
    const int configuredSec = sicnu::app::session::desktopAutosaveIntervalSec();
    const int effectiveSec = m_autosaveBackoff.effectiveIntervalSec( configuredSec );
    if ( effectiveSec > configuredSec )
      notifyAutosaveIssue( tr( "Autosave failed: the interval is stretched to %1 s (configured %2 s) until a write finishes within the budget" )
                             .arg( effectiveSec )
                             .arg( configuredSec ) );
  }
}

bool QgisDesktopWindow::autosaveWriteBusy() const
{
  return m_autosaveWriter.busy();
}

bool QgisDesktopWindow::waitForAutosaveWriteMs( int timeoutMs )
{
  return m_autosaveWriter.waitForIdle( timeoutMs );
}

// ADR 0226: the pre-change SYNCHRONOUS autosave write, preserved verbatim as
// the close-flush timeout fallback and the equivalence baseline — it produces
// exactly the file bytes the pre-background implementation produced
// (relative source paths resolved against the sidecar dir, no staging), and
// it runs entirely on the calling thread.
bool QgisDesktopWindow::writeAutosaveSidecarSync()
{
  QgsProject *project = QgsProject::instance();
  const QString projectPath = project->fileName();
  if ( projectPath.isEmpty() || !m_projectContext )
    return false;
  // Sidecars describe UNSAVED state only; a clean project has nothing to
  // autosave and the guard below would wrongly re-mark it dirty (the poll
  // tick already filters, but this is also a public entry — D-015).
  if ( !project->isDirty() )
    return false;

  // A project the save guard refuses to serialize must never get a stripped
  // autosave copy (#1747 family). Skip + one notification per state, never a
  // modal box from a timer (GOAL default 2).
  const sicnu::data::Result<void> preflight =
    sicnu::app::DataProjectSerializer::canWrite( *m_projectContext );
  if ( !preflight )
  {
    if ( !m_autosavePreflightNotified )
    {
      m_autosavePreflightNotified = true;
      QStringList details;
      for ( const sicnu::data::Diagnostic &diagnostic : preflight.diagnostics() )
        details.append( QStringLiteral( "[%1] %2" )
                          .arg( diagnostic.code, diagnostic.message ) );
      notifyAutosaveIssue( tr( "Autosave skipped (the project contains unserializable data; no copy is made until it saves cleanly):\n%1" )
                             .arg( details.join( QLatin1Char( '\n' ) ) ) );
    }
    return false;
  }

  const std::string sidecarDir =
    sicnu::app::session::AutosaveStore::sidecarDirFor( projectPath.toStdString() );
  if ( sidecarDir.empty() )
    return false;
  if ( !QDir( QString::fromStdString( sidecarDir ) ).mkpath( QStringLiteral( "." ) ) )
  {
    notifyAutosaveIssue( tr( "Cannot create the autosave directory:\n%1" )
                           .arg( QString::fromStdString( sidecarDir ) ) );
    return false;
  }

  // The sidecar copy must carry the SICNU data catalog but must NEVER run
  // the full writeProject handlers: onProjectWrite also persists the mission
  // authority and can raise modal dialogs — none of that may fire from a
  // timer. Detach this window's handler for the sidecar write, embed the
  // serializer through a dedicated temporary handler, then restore.
  // UI3-02-F12: the canWrite() preflight above is advisory — the real
  // serialization can still fail here. A sidecar written WITHOUT the catalog
  // recovers a project whose datasets/labels are gone, so the failure is
  // reported to the user after the write (non-modal: this runs from a
  // timer), not just logged.
  bool catalogEmbedded = true;
  QStringList catalogDiagnostics;
  const QMetaObject::Connection sidecarWriteHandler = connect(
    project, &QgsProject::writeProject, this, [&]( QDomDocument &doc ) {
      const sicnu::app::DataProjectSerializer serializer;
      const sicnu::data::Result<void> written = serializer.write( doc, *m_projectContext );
      if ( !written )
      {
        catalogEmbedded = false;
        for ( const sicnu::data::Diagnostic &diagnostic : written.diagnostics() )
          catalogDiagnostics.append( QStringLiteral( "[%1] %2" )
                                       .arg( diagnostic.code, diagnostic.message ) );
        qWarning( "autosave: SICNU data catalog not embedded: %s",
                  qUtf8Printable( catalogDiagnostics.join( QLatin1Char( '\n' ) ) ) );
      }
    } );
  QObject::disconnect( project, &QgsProject::writeProject, this,
                       &QgisDesktopWindow::onProjectWrite );

  // ADR 0226: this fallback writes the sidecar ON the GUI thread — under the
  // writer's publish mutex, so the abandoned worker's stage (and any future
  // job) can never interleave with these copy + marker writes.
  const auto publishLock = m_autosaveWriter.acquirePublishLock();

  const std::string sidecarCopy =
    sicnu::app::session::AutosaveStore::sidecarProjectPathFor( projectPath.toStdString() );
  // Keep the previous marker in memory so a failed project write can put it
  // back. Invalidation still happens BEFORE the copy is rewritten: a crash
  // mid-write must not leave state.json validating a torn project.qgs.
  const std::string statePath =
    sicnu::app::session::AutosaveStore::sidecarStatePathFor( projectPath.toStdString() );
  QByteArray previousMarker;
  bool hadRecoverableMarker = false;
  if ( !statePath.empty() )
  {
    QFile markerFile( QString::fromStdString( statePath ) );
    if ( markerFile.exists() )
    {
      if ( !markerFile.open( QIODevice::ReadOnly ) )
      {
        if ( sidecarWriteHandler )
          QObject::disconnect( sidecarWriteHandler );
        QObject::connect( project, &QgsProject::writeProject, this,
                          &QgisDesktopWindow::onProjectWrite );
        notifyAutosaveIssue( tr( "Failed to read the autosave marker before rewrite: %1" )
                               .arg( QString::fromStdString( statePath ) ) );
        return false;
      }
      previousMarker = markerFile.readAll();
      hadRecoverableMarker = true;
    }
  }
  // The invalidation is part of the crash-or-valid contract: if the old
  // marker survives (read-only dir, EACCES…), the copy about to be written
  // in-place could later read as Ok while torn — abort the tick instead
  // (review #2 F-04).
  const sicnu::app::session::AutosaveWriteResult invalidated =
    sicnu::app::session::AutosaveStore::invalidateSidecar( projectPath.toStdString() );
  if ( !invalidated.ok )
  {
    if ( sidecarWriteHandler )
      QObject::disconnect( sidecarWriteHandler );
    QObject::connect( project, &QgsProject::writeProject, this,
                      &QgisDesktopWindow::onProjectWrite );
    notifyAutosaveIssue( tr( "Failed to invalidate the autosave marker: %1" )
                           .arg( QString::fromStdString( invalidated.error ) ) );
    return false;
  }

  // Exception safety (review #2 F-03): the guard is the SINGLE restoration
  // point — on every exit path (success, write failure, throw) it restores
  // what QgsProject::write mutated: mFile re-pointed at the target BEFORE
  // the I/O (#1097), the dirty flag cleared on success (:3301), and the
  // window's writeProject handler swapped back for onProjectWrite (later
  // real saves keep publishing the mission sidecar; mFile must never keep
  // pointing INTO the sidecar).
  struct WriteScopeGuard
  {
    QgisDesktopWindow *window;
    QgsProject *project;
    const QString &projectPath;
    QMetaObject::Connection handler;
    ~WriteScopeGuard()
    {
      project->setFileName( projectPath );
      project->setDirty( true );
      if ( handler )
        QObject::disconnect( handler );
      QObject::connect( project, &QgsProject::writeProject, window,
                        &QgisDesktopWindow::onProjectWrite );
    }
  } guard{ this, project, projectPath, sidecarWriteHandler };

  const QString sidecarCopyQt = QString::fromStdString( sidecarCopy );
  const QFileInfo copyBefore( sidecarCopyQt );
  const bool copyExisted = copyBefore.exists();
  const qint64 copySizeBefore = copyExisted ? copyBefore.size() : -1;
  const QDateTime copyMtimeBefore = copyExisted ? copyBefore.lastModified() : QDateTime();

  QElapsedTimer budget;
  budget.start();
  const bool wrote = project->write( sidecarCopyQt );

  if ( !wrote )
  {
    const QFileInfo copyAfter( sidecarCopyQt );
    const bool copyUnchanged = copyExisted
                                 ? ( copyAfter.exists() && copyAfter.size() == copySizeBefore
                                     && copyAfter.lastModified() == copyMtimeBefore )
                                 : !copyAfter.exists();
    // Restore the previous marker only when the copy file was not replaced.
    // A changed or torn project.qgs must stay unrecoverable (no state.json).
    if ( hadRecoverableMarker && copyUnchanged )
    {
      const std::string bytes( previousMarker.constData(),
                               static_cast<std::size_t>( previousMarker.size() ) );
      if ( !sicnu::app::session::writeFileSyncAtomic( statePath, bytes ) )
        notifyAutosaveIssue( tr( "Failed to restore the previous autosave marker after a failed write" ) );
    }
    chargeFailedAutosave( budget.elapsed() );
    notifyAutosaveIssue( tr( "Failed to write the autosave copy:\n%1" )
                           .arg( sidecarCopyQt ) );
    return false;
  }

  if ( !catalogEmbedded )
  {
    // UI3-02-F12: canWrite() passed but the catalog serializer failed.
    // invalidateSidecar already ran, and the copy was replaced, so do not
    // publish (or restore) an Ok marker for a project without datasets and
    // labels. A torn or catalog-less copy must not read as recoverable.
    chargeFailedAutosave( budget.elapsed() );
    notifyAutosaveIssue( tr( "The autosave copy was written WITHOUT the SICNU data catalog — "
                             "recovery from it would lose datasets and labels:\n%1" )
                           .arg( catalogDiagnostics.join( QLatin1Char( '\n' ) ) ) );
    return false;
  }

  sicnu::app::session::AutosaveSummary summary;
  summary.savedAtMs = sicnu::app::session::autosaveNowMs();
  summary.sourceProjectPath = projectPath.toStdString();
  summary.summary = tr( "%1 layer(s)" ).arg( project->count() ).toStdString();
  const sicnu::app::session::AutosaveWriteResult marked =
    sicnu::app::session::AutosaveStore::writeSidecarState( projectPath.toStdString(), summary );
  if ( !marked.ok )
  {
    // The copy was replaced, so the previous marker must stay absent (a
    // half-published sidecar must not read as Ok). Still back off.
    chargeFailedAutosave( budget.elapsed() );
    notifyAutosaveIssue( tr( "Failed to write the autosave marker: %1" )
                           .arg( QString::fromStdString( marked.error ) ) );
    return false;
  }

  m_lastAutosaveMs = summary.savedAtMs;
  m_autosavePreflightNotified = false;
  if ( budget.elapsed() > kAutosaveBudgetMs )
    notifyAutosaveIssue( tr( "Autosave took %1 ms (over the 2 s budget)" ).arg( budget.elapsed() ) );
  // UI3-02-F13 (ADR 0224): feed the adaptive backoff; notify whenever the
  // effective interval deviates from the configured one (stretch) or
  // returns to it (two consecutive in-budget writes).
  if ( m_autosaveBackoff.onWriteCompleted( budget.elapsed(), kAutosaveBudgetMs ) )
  {
    const int configuredSec = sicnu::app::session::desktopAutosaveIntervalSec();
    const int effectiveSec = m_autosaveBackoff.effectiveIntervalSec( configuredSec );
    if ( effectiveSec > configuredSec )
      notifyAutosaveIssue( tr( "Slow autosave writes: the autosave interval is stretched to %1 s (configured %2 s) until writes finish within the budget again" )
                             .arg( effectiveSec )
                             .arg( configuredSec ) );
    else
      notifyAutosaveIssue( tr( "Autosave writes are within budget again: the autosave interval is back to the configured %1 s" )
                             .arg( configuredSec ) );
  }
  qDebug() << "Autosaved sidecar for" << projectPath;
  return true;
}

void QgisDesktopWindow::clearAutosaveSidecar( const QString &projectPath )
{
  if ( !projectPath.isEmpty() )
  {
    // ADR 0226: a background publish for THIS project must never land after
    // the clear. Wait up to kAutosaveFlushMs for it (the close-flush bound);
    // on timeout the job is abandoned — its publish stage observes that
    // under the same mutex this clear uses and discards instead of
    // publishing.
    if ( m_autosaveWriter.busyForProject( projectPath.toStdString() ) )
      // Return ignored (review R2-P3-10): the second busyForProject() below
      // disambiguates — idle → straight to the clear; timed out → the
      // fallback branch runs. Soft bound: the wait can extend by the tail
      // of a publish already holding the mutex (see autosave_writer.h).
      m_autosaveWriter.waitForIdle( kAutosaveFlushMs );
    // Close-flush timeout fallback (GOAL default 2): the in-flight write did
    // not finish within the bound. Only the close-with-dirty-project case
    // reaches the fallback branch (a real save leaves the project clean; a
    // switch clears the PREVIOUS path): reproduce the pre-change synchronous
    // write so the sidecar reflects close-time state — its value shows when
    // this clear itself fails or the process dies in the teardown window.
    if ( m_autosaveWriter.busyForProject( projectPath.toStdString() )
         && projectPath == QgsProject::instance()->fileName() )
    {
      writeAutosaveSidecarSync();
    }
    // UI3-02-F16: a clear that fails leaves a STALE autosave copy behind —
    // the next start would offer it as "recovery" against the project that
    // was just saved. The result used to be dropped on the floor.
    // ADR 0226: under the writer's publish lock, so nothing can publish
    // after (or interleave with) this clear.
    {
      const auto publishLock = m_autosaveWriter.acquirePublishLock();
      if ( !sicnu::app::session::AutosaveStore::clearSidecar( projectPath.toStdString() ) )
        notifyAutosaveIssue( tr( "Failed to clear the autosave copy for %1 — it will be offered again at the next start" )
                               .arg( projectPath ) );
    }
  }
  m_lastAutosaveMs = 0;
  m_autosavePreflightNotified = false;
  m_autosavePendingDirty = false;
}

void QgisDesktopWindow::notifyAutosaveIssue( const QString &detail )
{
  qWarning( "autosave: %s", qUtf8Printable( detail ) );
  sicnu::app::NotificationStore::instance().append(
    "autosave", "warning", tr( "Autosave" ).toStdString(), detail.toStdString() );
}

void QgisDesktopWindow::updateCrashPayload()
{
  // Pre-serializes the bounded crash-record payload (GOAL schema: 最近通知
  // ≤ 20 条、最近任务 ≤ 20 条) on the event loop so the async-signal-safe
  // handler never touches the mutex-backed stores. Newest-first, capped.
  std::vector<sicnu::app::session::CrashRecordEntry> notifications;
  {
    sicnu::app::NotificationFilter filter;
    filter.limit = sicnu::app::session::CrashRecord::kMaxNotifications;
    for ( const sicnu::app::NotificationRecord &record :
          sicnu::app::NotificationStore::instance().list( filter ) )
    {
      sicnu::app::session::CrashRecordEntry entry;
      entry.severity = record.severity;
      entry.title = record.title;
      entry.detail = record.detail;
      entry.atMs = record.createdAtMs;
      notifications.push_back( entry );
    }
  }
  std::vector<sicnu::app::session::CrashTaskEntry> tasks;
  {
    const QList<sicnu::AlgorithmTaskInfo> allTasks =
      sicnu::TaskCenter::instance().allTasks();
    int taken = 0;
    // allTasks is scheduler-ordered, not recency-ordered; the tail is the
    // best-effort "most recently staged" slice — documented in the ADR.
    for ( int i = allTasks.size() - 1; i >= 0 && taken < sicnu::app::session::CrashRecord::kMaxTasks;
          --i, ++taken )
    {
      sicnu::app::session::CrashTaskEntry entry;
      entry.name = allTasks[ i ].algorithmName.toStdString();
      entry.status = std::to_string( static_cast<int>( allTasks[ i ].status ) );
      entry.startMs = allTasks[ i ].startTime.isValid()
                        ? allTasks[ i ].startTime.toMSecsSinceEpoch()
                        : 0LL;
      tasks.push_back( entry );
    }
  }
  sicnu::app::session::CrashRecord::publishLivePayload(
    sicnu::app::session::CrashRecord::buildLivePayload( notifications, tasks ) );
}

QgisDesktopWindow::~QgisDesktopWindow()
{
#ifdef SICNU_EMBED_PYTHON
    // The Python API singleton outlives this window. Drop both reverse
    // pointers before any child widget or project context is destroyed;
    // otherwise a later Python save invokes a delegate holding dangling
    // `this` (#1814 review P1).
    SicnuPythonApi::instance().setSaveProjectDelegate( {} );
    SicnuPythonApi::instance().setActiveViewHost( nullptr );
#endif
    // Unregister session secondary views while their canvas/tree/store are valid.
    if ( m_projectContext )
    {
        auto dropView = [this]( sicnu::display::DisplayViewId &id ) {
            if ( !id.isNull() )
            {
                ( void ) m_projectContext->removeView( id );
                id = sicnu::display::DisplayViewId();
            }
        };
        dropView( m_classifyViewId );
        dropView( m_obiaViewId );
        dropView( m_georefI2ISrcViewId );
        dropView( m_georefI2IDstViewId );
        dropView( m_georefI2MSrcViewId );
    }
    // The secondary view session releases its engine view through the same
    // project context (while it is still alive above).
    if ( m_secondaryMapSession )
        m_secondaryMapSession->close();

    // Tear down child windows that rebind QgisApp / own canvases first.
    // Use QWidget* so we don't need full type definitions here.
    auto disposeChildWindow = []( QWidget *w ) {
        if (!w)
            return;
        delete w;
    };
    disposeChildWindow(m_classifyWindow);
    m_classifyWindow = nullptr;
    disposeChildWindow(m_obiaWindow);
    m_obiaWindow = nullptr;
    disposeChildWindow(m_georefI2I);
    m_georefI2I = nullptr;
    disposeChildWindow(m_georefI2M);
    m_georefI2M = nullptr;

    // Review A2: the declarative-UI renderer is a singleton holding a raw
    // sink pointer into this window — clear it and drop every rendered
    // plugin surface BEFORE the child widgets (docks/menus) disappear.
    sicnu::plugins::PluginUiSchemaRenderer::instance()->setShellSink( nullptr );
    // PluginUiHost holds the same reverse-ownership sink; leaving it set
    // would dangle m_exprsShellUi after this window dies.
    sicnu::plugins::PluginUiHost::instance()->setShellSink( nullptr );

    // Stop map jobs and release the active map tool before unique_ptr members
    // and QObject children (canvas) are destroyed — prevents double-delete of
    // QgsMapTool objects parented to the canvas (exit SIGSEGV).
    if (m_mapCanvas) {
        m_mapCanvas->stopRenderingAndSettle();
        if (QgsMapTool *tool = m_mapCanvas->mapTool())
            m_mapCanvas->unsetMapTool(tool);
        m_mapCanvas->setLayers({});
    }

    // Detach the layer tree view from its model before m_activeViewHost (the
    // model's owner) is reset below. The view outlives the manager — it is a
    // child widget destroyed later by ~QObject — and would otherwise query a
    // dead model from its close/hide events (exit SIGSEGV).
    if ( m_layerTreeView )
        m_layerTreeView->QTreeView::setModel( nullptr );

    // Destroy tool owners while the canvas QObject still exists so tools can
    // safely reparent/unset. unique_ptr destruction order is reverse of
    // declaration; force explicit reset here for clarity.
    m_toolManager.reset();
    // Plugin teardown (unloadAll) spins a nested QEventLoop via IPC while the
    // plugin proxy still holds live pointers through m_appInterface — destroy
    // the plugin manager first, then the interface, then the view host and
    // project context it references.
    m_pluginHost.reset();
#ifdef SICNU_EMBED_PYTHON
    m_appInterface.reset();
#endif
    m_activeViewHost.reset();
    // Drop the TaskCenter/temporal catalog pointers BEFORE the DataManager
    // dies with the project context (#1454): a submit() in flight on a
    // JobEngine thread reads m_catalog lock-free for the identity warm-up,
    // and a destroyed DataManager would leave it dangling. TaskCenter is a
    // process singleton that outlives this window; setCatalog(nullptr) is
    // its documented release path. (Single-window assumption: if a second
    // QgisDesktopWindow ever exists, the first window's close degrades the
    // other's warm-up to null-catalog — a slowdown, not a crash.)
    sicnu::TaskCenter::instance().setCatalog( nullptr );
    sicnu::temporal::setWorkspaceCatalog( nullptr );
    // Release the facade's edit-lease coordinator seam BEFORE this window
    // (the coordinator) dies: the QgisApp singleton outlives windows, and a
    // dangling coordinator would turn any later attribute-table editing
    // into a use-after-free (same seam-lifetime contract as #1454/#1559).
    // Guarded so a second window keeps the seam it wired.
    if ( QgisApp::instance()->editLeaseCoordinator() == this )
        QgisApp::instance()->setEditLeaseCoordinator( nullptr );
    m_projectContext.reset();
}

void QgisDesktopWindow::registerPluginCommands( const QString &pluginId )
{
    // Workbench 9.0 M8 (with M2): plugin UI contributions become first-class
    // registry commands — palette/help/shortcut surfaces see them like every
    // other command. Availability follows the rendered action, so unloading
    // (or crashing) a plugin disables its commands instead of leaving dead
    // menu entries behind.
    if ( !m_commandRegistry || !m_exprsShellUi )
        return;
    // Re-attach (reload path): drop the previous generation first so
    // registerCommand's duplicate rejection cannot strand the plugin.
    m_commandRegistry->unregisterCommandsMatching(
        QStringLiteral( "plugin.%1." ).arg( pluginId ) );
    sicnu::app::registerPluginMenuCommands(
        m_commandRegistry, m_exprsShellUi->menuActionsFor( pluginId ), pluginId,
        tr( "Plugins" ) );
    // Plugin-attached actions may carry shortcuts created after the initial
    // forward pass — re-run so their bindings also fire on the window.
    forwardActionShortcutsToWindow();
}

namespace
{

QColor themedMapCanvasColor()
{
    const bool dark = SicnuUi::Tokens::themeIsDark( nullptr );
    return dark ? SicnuUi::Tokens::Dark::canvas : SicnuUi::Tokens::Light::canvas;
}

void applyThemedMapCanvasColor( QgsMapCanvas *canvas )
{
    if ( canvas )
        canvas->setCanvasColor( themedMapCanvasColor() );
}

// applyUiTheme lives outside this file; palette and style changes are the
// signal that the active theme (and therefore the map well) changed.
class MapCanvasThemeSync final : public QObject
{
  public:
    explicit MapCanvasThemeSync( QgsMapCanvas *canvas )
      : QObject( canvas )
      , m_canvas( canvas )
    {
      if ( m_canvas )
        m_canvas->installEventFilter( this );
      applyThemedMapCanvasColor( m_canvas );
    }

  protected:
    bool eventFilter( QObject *watched, QEvent *event ) override
    {
      if ( event
           && ( event->type() == QEvent::ApplicationPaletteChange
                || event->type() == QEvent::StyleChange ) )
        applyThemedMapCanvasColor( m_canvas );
      return QObject::eventFilter( watched, event );
    }

  private:
    QgsMapCanvas *m_canvas = nullptr;
};

} // namespace

void QgisDesktopWindow::setupUi()
{
    QWidget *centralWidget = new QWidget(this);
    setCentralWidget(centralWidget);

    QVBoxLayout *centralLayout = new QVBoxLayout(centralWidget);
    centralLayout->setContentsMargins(0, 0, 0, 0);
    centralLayout->setSpacing(0);

    // Horizontal split: main canvas | optional secondary Display View (Wave D).
    m_mapSplitter = new QSplitter( Qt::Horizontal, centralWidget );
    m_mapSplitter->setObjectName( QStringLiteral( "rsMapViewSplitter" ) );
    m_mapSplitter->setChildrenCollapsible( false );

    m_mapCanvasContainer = new QWidget( m_mapSplitter );
    m_mapCanvasContainer->setObjectName( QStringLiteral( "rsMainMapView" ) );
    m_mapCanvasContainer->setMinimumSize( 400, 300 );
    m_mapSplitter->addWidget( m_mapCanvasContainer );

    centralLayout->addWidget( m_mapSplitter );
}

void QgisDesktopWindow::setupMapCanvas()
{
    m_mapCanvas = new QgsMapCanvas(m_mapCanvasContainer);

    m_canvasStack = new QStackedWidget(m_mapCanvasContainer);
    m_canvasStack->setObjectName(QStringLiteral("rsCanvasStack"));

    // Page 0: Empty / Welcome State
    m_canvasEmptyState = new sicnu::RsEmptyStateWidget(
        QStringLiteral("app_icon"),
        tr("RS Studio Workbench for Remote-Sensing Image Processing and Analysis"),
        tr("High-performance rendering, band math, orthorectification and intelligent interpretation for multi-source satellite imagery (optical / hyperspectral / SAR / DEM).\nClick the button below to import data, or press Ctrl+O to open an existing project."),
        tr("Import Remote-Sensing Data..."),
        m_canvasStack);
    const int emptyIconPx = QgsGuiUtils::scaleIconSize(64);
    m_canvasEmptyState->setIconSize(QSize(emptyIconPx, emptyIconPx));
    connect(m_canvasEmptyState, &sicnu::RsEmptyStateWidget::actionClicked, this, [this]() {
        importLayer();
    });
    m_canvasStack->addWidget(m_canvasEmptyState); // Index 0: Welcome

    // Page 1: Map Canvas
    m_canvasStack->addWidget(m_mapCanvas); // Index 1: Canvas

    QVBoxLayout *layout = new QVBoxLayout(m_mapCanvasContainer);
    layout->setContentsMargins(0, 0, 0, 0);
    layout->addWidget(m_canvasStack);

    m_canvasStack->setCurrentIndex(0); // Initially empty

    // Performance Optimization (matching QGIS defaults)
    m_mapCanvas->setParallelRenderingEnabled(true);
    m_mapCanvas->setMapUpdateInterval(250);
    m_mapCanvas->setPreviewJobsEnabled(true);

    // Visual Settings (matching QGIS defaults). Color follows the active theme.
    new MapCanvasThemeSync( m_mapCanvas );
    m_mapCanvas->enableAntiAliasing(true);
    m_mapCanvas->setSelectionColor(QColor(255, 255, 0, 100));

    // Vector editing infrastructure
    m_cadDock = new QgsAdvancedDigitizingDockWidget(m_mapCanvas, this);
    addDockWidget(Qt::LeftDockWidgetArea, m_cadDock);
    m_cadDock->hide();
    m_messageBar = new QgsMessageBar(this);
    m_clipboard = new QgsClipboard();
    m_clipboard->setParent( this );

    // Place message bar above the map canvas
    QVBoxLayout *canvasLayout = qobject_cast<QVBoxLayout*>(m_mapCanvasContainer->parentWidget() ? m_mapCanvasContainer->parentWidget()->layout() : nullptr);
    if (!canvasLayout)
    {
        // The central widget layout — insert message bar before canvas container
        if (QWidget *central = centralWidget())
        {
            if (QVBoxLayout *lay = qobject_cast<QVBoxLayout*>(central->layout()))
            {
                lay->insertWidget(0, m_messageBar);
            }
        }
    }

    // Initialize QgisApp facade for ported tools (wire clipboard so cut/copy/paste work)
    auto *vectorLayerTools = new QgsGuiVectorLayerTools( this );
    QgisApp::initialize( m_mapCanvas, m_cadDock, vectorLayerTools, m_messageBar, this, m_clipboard );
    // W1b: the facade (attribute table / ported tools) and QgsGuiVectorLayerTools
    // bracket their edit sessions through this window's DataManager Edit
    // Lease bookkeeping; register as the coordinator for those seams.
    QgisApp::instance()->setEditLeaseCoordinator( this );

    // Map Tools Setup (Delegated to MapToolManager)
    m_toolManager = std::make_unique<MapToolManager>(this, m_mapCanvas, m_cadDock);
    m_toolManager->setupTools();

    // Assign tool pointers for backward compatibility and clean usage
    m_panTool = m_toolManager->panTool();
    m_zoomInTool = m_toolManager->zoomInTool();
    m_zoomOutTool = m_toolManager->zoomOutTool();
    m_identifyTool = m_toolManager->identifyTool();
    m_measureDistanceTool = m_toolManager->measureDistanceTool();
    m_measureAreaTool = m_toolManager->measureAreaTool();

    m_selectTool = m_toolManager->selectTool();
    m_addFeatureTool = m_toolManager->addFeatureTool();
    m_moveFeatureTool = m_toolManager->moveFeatureTool();
    m_rotateFeatureTool = m_toolManager->rotateFeatureTool();
    m_scaleFeatureTool = m_toolManager->scaleFeatureTool();
    m_offsetCurveTool = m_toolManager->offsetCurveTool();
    m_reshapeTool = m_toolManager->reshapeTool();
    m_splitFeaturesTool = m_toolManager->splitFeaturesTool();
    m_splitPartsTool = m_toolManager->splitPartsTool();
    m_simplifyTool = m_toolManager->simplifyTool();
    m_reverseLineTool = m_toolManager->reverseLineTool();
    m_addRingTool = m_toolManager->addRingTool();
    m_addPartTool = m_toolManager->addPartTool();
    m_fillRingTool = m_toolManager->fillRingTool();
    m_deletePartTool = m_toolManager->deletePartTool();
    m_deleteRingTool = m_toolManager->deleteRingTool();
    m_trimExtendTool = m_toolManager->trimExtendTool();
    m_chamferFilletTool = m_toolManager->chamferFilletTool();
    m_featureArrayTool = m_toolManager->featureArrayTool();
    m_vertexTool = m_toolManager->vertexTool();

    // Set default tool (QGIS default: pan)
    m_mapCanvas->setMapTool(m_panTool);
}

void QgisDesktopWindow::updateCanvasEmptyState()
{
    // Workbench 9.0 M1: project from the shared state model (page 0 =
    // welcome/empty, page 1 = canvas) instead of probing the canvas here.
    const int page = m_workbenchState
                         ? sicnu::app::WorkbenchRules::canvasStackPage( m_workbenchState->phase() )
                         : ( m_mapCanvas && !m_mapCanvas->layers().isEmpty() ? 1 : 0 );
    if ( m_canvasStack )
        m_canvasStack->setCurrentIndex( page );
}

void QgisDesktopWindow::updateLayersEmptyState()
{
    const int page = m_workbenchState
                         ? sicnu::app::WorkbenchRules::canvasStackPage( m_workbenchState->phase() )
                         : ( m_mapCanvas && !m_mapCanvas->layers().isEmpty() ? 1 : 0 );
    if ( m_layersStack )
        m_layersStack->setCurrentIndex( page == 1 ? 0 : 1 );
}

