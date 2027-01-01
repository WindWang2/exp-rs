// main_window_docks.cpp — Dock widget setup
// Extracted from main_window.cpp for maintainability
#include "main_window.h"

#include "design_tokens.h"
#include "active_view_host.h"
#include "log_panel.h"
#include "panels/data_manager_panel.h"
#include "panels/workspace_browser_panel.h"
#include "project_context.h"
#include "data/governance/workspace_service.h"  // GOAL 02: notification history store path
#include "processing/framework/output_retention.h"  // GOAL 02: RetentionPlan fields for the sink
#include "app/notification_store.h"  // GOAL 02 WP A
#include "app/dialogs/notification_center_dialog.h"  // GOAL 02 WP A
#include "app/dialogs/run_history_dialog.h"  // GOAL 04 WP B
#include "processing/framework/run_record_store.h"  // GOAL 04: store open + warning sink
#include "data/data_asset.h"
#include "data/data_manager.h"
#include "operators/framework/json_params_converter.h"
#include "processing/framework/task_center.h"
#include "shell/processing_job_adapter.h"
#include "shell/ribbon_controller.h"
#include "shell/rs_job_panel.h"
#include "shell/task_panel_host.h"
#include "shell/workflow_session_controller.h"
#include "workflow/pipeline_editor_dock.h"
#include "workflow/workflow_definition.h"
#include "agent/agent_copilot_dock_widget.h"
#include "agent/tools/agent_session_adapter.h"  // productionAgentOpsDriver (R29-T03)
#include "app/agent_ops/agent_ops_control_center_dock.h"  // R29-T03 WP09
#include "app/dialogs/data_doctor_dialog.h"  // track 02 WP A
#include "app/dialogs/runtime_observability_dialog.h"  // track 02 WP C
#include "app/dialogs/export_crypto_dialog.h"  // outputs encryption track 04 WP C
#include "agent/workspace_state.h"
#include "widgets/spectral_profile_widget.h"
#include "widgets/spectral_workbench_panel.h"
#include "widgets/guided_workflow_widget.h"
#include "teaching/lab_cockpit_dock.h"
#include "teaching/lab_operator_launch.h"
#include "operators/framework/rs_operator_registry.h"
#include "teaching_admin/teaching_admin_dock.h"
#include "widgets/histogram_stretch_widget.h"
#include "widgets/control_chrome.h"
#include "widgets/rs_toolbar_flow_host.h"
#include "widgets/rs_empty_state_widget.h"

#include <QVBoxLayout>
#include <QStackedWidget>
#include <QMenu>
#include <QMenuBar>
#include <QFileDialog>
#include <QMessageBox>
#include <QSignalBlocker>
#include <QTextBrowser>
#include <QAction>
#include <QEvent>
#include <QHash>
#include <QItemSelectionModel>
#include <QStatusBar>
#include <QSettings>
#include <QToolBar>
#include <QSizePolicy>

#include <memory>

#include <qgsapplication.h>
#include <processing/qgsprocessingalgorithm.h>
#include <processing/qgsprocessingfavoritealgorithmmanager.h>
#include <qgsbrowserdockwidget.h>
#include <qgsbrowserguimodel.h>
#include <qgsdockwidget.h>
#include <qgsfilterlineedit.h>
#include <qgsmapoverviewcanvas.h>
#include <qgsmaplayer.h>
#include <qgsproject.h>
#include <qgsprocessingtoolboxtreeview.h>
#include <qgsrasterlayer.h>
#include <qgsgui.h>

#ifdef SICNU_EMBED_PYTHON
#include "python/sicnu_python_console.h"
#include "widgets/python_script_editor.h"
#include "app/sicnu_icons.h"
#endif

void QgisDesktopWindow::setupDockWidgets()
{
    // View layer tree (Left) — presentation stack of the active Display View only.
    // Project data identity lives in Data Manager (tabified with this dock).
    m_layersDock = new QgsDockWidget( tr( "View Layers" ), this );
    m_layersDock->setObjectName( "layersDock" ); // stable for saveState / layout
    m_layersDock->setAllowedAreas( Qt::LeftDockWidgetArea | Qt::RightDockWidgetArea );

    QWidget *layersContainer = new QWidget(m_layersDock);
    auto *layersLayout = SicnuUi::makePanelLayout( layersContainer );
    auto *layerActions = SicnuUi::makeControlRow();
    auto *addLayer = SicnuUi::makePanelToolButton( layersContainer, QIcon( SicnuIcons::kIOrt ),
                                                  tr( "Add Layer..." ) );
    auto *expandLayers = SicnuUi::makePanelToolButton( layersContainer, QgsApplication::getThemeIcon( QStringLiteral( "/mActionExpandTree.svg" ) ),
                                                      tr( "Expand all layers" ) );
    auto *collapseLayers = SicnuUi::makePanelToolButton( layersContainer, QgsApplication::getThemeIcon( QStringLiteral( "/mActionCollapseTree.svg" ) ),
                                                        tr( "Collapse all layers" ) );
    layerActions->addWidget( addLayer );
    layerActions->addWidget( expandLayers );
    layerActions->addWidget( collapseLayers );
    layerActions->addStretch();
    layersLayout->addLayout( layerActions );

    m_layersStack = new QStackedWidget(layersContainer);
    m_layersStack->setObjectName(QStringLiteral("rsLayersStack"));

    // Create QGIS C++ layer tree view
    m_layerTreeView = new QgsLayerTreeView(m_layersStack);
    m_layerTreeView->setObjectName( QStringLiteral( "rsLayerTree" ) );
    m_layerTreeView->setHeaderHidden( true );
    m_layerTreeView->setAccessibleName( m_layersDock->windowTitle() );
    SicnuUi::stylePanelTree( *m_layerTreeView );
    m_layersStack->addWidget(m_layerTreeView); // Index 0: Tree

    m_layersEmptyState = new sicnu::RsEmptyStateWidget(
        QStringLiteral( "l_yer_st_ck" ),
        tr( "No layers yet" ),
        tr( "Add or open remote-sensing rasters and vector data from the Data Management panel" ),
        tr( "Add Layer..." ),
        m_layersStack );
    connect( m_layersEmptyState, &sicnu::RsEmptyStateWidget::actionClicked, this, [this]() {
        importLayer();
    } );
    m_layersStack->addWidget( m_layersEmptyState ); // Index 1: Empty State
    m_layersStack->setCurrentIndex( 1 ); // Initially empty
    expandLayers->setEnabled( false );
    collapseLayers->setEnabled( false );
    connect( addLayer, &QToolButton::clicked, this, &QgisDesktopWindow::importLayer );
    connect( expandLayers, &QToolButton::clicked, m_layerTreeView, &QTreeView::expandAll );
    connect( collapseLayers, &QToolButton::clicked, m_layerTreeView, &QTreeView::collapseAll );
    connect( m_layersStack, &QStackedWidget::currentChanged, this, [expandLayers, collapseLayers]( int index ) {
        expandLayers->setEnabled( index == 0 );
        collapseLayers->setEnabled( index == 0 );
    } );

    layersLayout->addWidget(m_layersStack);

    m_layersDock->setWidget(layersContainer);
    addDockWidget(Qt::LeftDockWidgetArea, m_layersDock);

    // Browser Panel (Left, below layers)
    m_browserModel = new QgsBrowserGuiModel( this );
    m_browserDock = new QgsBrowserDockWidget( tr( "File Browser" ), m_browserModel, this );
    m_browserDock->setObjectName( "browserDock" );
    m_browserDock->setAllowedAreas( Qt::LeftDockWidgetArea | Qt::RightDockWidgetArea );
    addDockWidget( Qt::LeftDockWidgetArea, m_browserDock );

    // Browser double-click / drag → add layer to project
    connect(m_browserDock, &QgsBrowserDockWidget::openFile, this, [this](const QString &fileName, const QString &fileTypeHint) {
        Q_UNUSED(fileTypeHint);
        if (fileName.isEmpty()) return;
        ( void ) m_activeViewHost->loadLayer( fileName );
    });

    // Tabify the left dock widgets
    tabifyDockWidget(m_layersDock, m_browserDock);
    m_layersDock->raise();
    // Data Manager panel is created later in setupDataManagerPanel() once
    // ProjectContext exists (setupDockWidgets runs before context creation).

    // Processing Toolbox Panel (Right, with Overview)
    m_processingDock = new QgsDockWidget( tr( "Processing Toolbox" ), this );
    m_processingDock->setObjectName("processingDock");
    m_processingDock->setAllowedAreas(Qt::LeftDockWidgetArea | Qt::RightDockWidgetArea);

    // Container with search box + tree view
    auto *toolboxContainer = new QWidget(m_processingDock);
    auto *toolboxLayout = SicnuUi::makePanelLayout( toolboxContainer );

    auto *searchEdit = new QgsFilterLineEdit(toolboxContainer);
    searchEdit->setObjectName( QStringLiteral( "rsToolboxSearch" ) );
    searchEdit->setShowSearchIcon(true);
    searchEdit->setPlaceholderText(tr("Search algorithms..."));
    searchEdit->setAccessibleName( searchEdit->placeholderText() );
    auto *runAlgorithm = new QPushButton( tr( "Run" ), toolboxContainer );
    runAlgorithm->setObjectName( QStringLiteral( "rsToolboxRun" ) );
    runAlgorithm->setToolTip( tr( "Open Algorithm" ) );
    SicnuUi::styleActionButton( *runAlgorithm, SicnuUi::ActionTone::Primary,
                                QIcon( SicnuIcons::kQuickRun ) );
    toolboxLayout->addLayout( SicnuUi::makeFieldActionRow( searchEdit, runAlgorithm ) );

    m_toolboxView = new QgsProcessingToolboxTreeView( toolboxContainer,
        QgsApplication::processingRegistry(),
        QgsGui::processingRecentAlgorithmLog(),
        QgsGui::processingFavoriteAlgorithmManager() );
    m_toolboxView->setObjectName( QStringLiteral( "rsToolboxTree" ) );
    m_toolboxView->setHeaderHidden( true );
    m_toolboxView->setAccessibleName( m_processingDock->windowTitle() );
    SicnuUi::stylePanelTree( *m_toolboxView );
    toolboxLayout->addWidget(m_toolboxView);

    m_processingDock->setWidget(toolboxContainer);
    addDockWidget(Qt::RightDockWidgetArea, m_processingDock);

    // Connect search filter
    connect(searchEdit, &QgsFilterLineEdit::textChanged,
            m_toolboxView, &QgsProcessingToolboxTreeView::setFilterString);
    const auto updateToolboxAction = [this, runAlgorithm] {
        runAlgorithm->setEnabled( m_toolboxView->currentIndex().isValid() &&
                                  m_toolboxView->algorithmForIndex( m_toolboxView->currentIndex() ) );
    };
    connect( m_toolboxView->selectionModel(), &QItemSelectionModel::currentChanged, this, updateToolboxAction );
    connect( m_toolboxView->model(), &QAbstractItemModel::modelReset, this, updateToolboxAction );
    connect( searchEdit, &QgsFilterLineEdit::textChanged, this, updateToolboxAction );
    updateToolboxAction();

#ifdef SICNU_EMBED_PYTHON
    // Python Console (lazy-loaded on first use)
    m_pythonDock = new QgsDockWidget(tr("Python Console"), this);
    m_pythonDock->setObjectName("pythonDock");
    m_pythonDock->setWidget(new QWidget(m_pythonDock)); // Placeholder
    addDockWidget(Qt::BottomDockWidgetArea, m_pythonDock);
    m_pythonDock->hide(); // Hidden until first use

    // Python Script Editor Dock (lazy-loaded on first use)
    m_pythonScriptEditorDock = new QgsDockWidget(tr("Python Script Editor"), this);
    m_pythonScriptEditorDock->setObjectName("pythonScriptEditorDock");
    m_pythonScriptEditorDock->setWidget(new QWidget(m_pythonScriptEditorDock)); // Placeholder
    addDockWidget(Qt::BottomDockWidgetArea, m_pythonScriptEditorDock);
    tabifyDockWidget(m_pythonDock, m_pythonScriptEditorDock);
    m_pythonScriptEditorDock->hide(); // Hidden until first use
#endif

    const auto openToolboxIndex = [this]( const QModelIndex &index ) {
        if ( !index.isValid() )
            return;
        const QgsProcessingAlgorithm *alg = m_toolboxView->algorithmForIndex(index);
        if (!alg)
            return;

        openProcessingAlgorithm(alg->id());
    };
    connect( m_toolboxView, &QgsProcessingToolboxTreeView::activated, this, openToolboxIndex );
    connect( runAlgorithm, &QPushButton::clicked, this, [this, openToolboxIndex] {
        openToolboxIndex( m_toolboxView->currentIndex() );
    } );
    connect( searchEdit, &QgsFilterLineEdit::returnPressed, runAlgorithm, &QPushButton::click );

    // Right-click context menu for favorites
    m_toolboxView->setContextMenuPolicy(Qt::CustomContextMenu);
    connect(m_toolboxView, &QgsProcessingToolboxTreeView::customContextMenuRequested, this,
        [this](const QPoint &pos) {
            QModelIndex index = m_toolboxView->indexAt(pos);
            const QgsProcessingAlgorithm *alg = m_toolboxView->algorithmForIndex(index);
            if (!alg)
                return;

            QMenu menu(this);
            QString algId = alg->id();

            // Check if already in favorites
            bool isFav = QgsGui::processingFavoriteAlgorithmManager()->isFavorite(algId);
            if (isFav) {
                QAction *removeFav = menu.addAction(tr("Remove from Favorites"));
                connect(removeFav, &QAction::triggered, this, [this, algId]() {
                    QgsGui::processingFavoriteAlgorithmManager()->remove(algId);
                });
            } else {
                QAction *addFav = menu.addAction(tr("Add to Favorites"));
                connect(addFav, &QAction::triggered, this, [this, algId]() {
                    QgsGui::processingFavoriteAlgorithmManager()->add(algId);
                });
            }

            // Open algorithm action
            QAction *openAlg = menu.addAction(tr("Open Algorithm"));
            connect(openAlg, &QAction::triggered, this, [this, algId]() {
                openProcessingAlgorithm(algId);
            });

            menu.exec(m_toolboxView->viewport()->mapToGlobal(pos));
        });


    // Overview Panel (Right, tabified with Processing Toolbox)
    m_overviewDock = new QgsDockWidget( tr( "Overview Map" ), this );
    m_overviewDock->setObjectName("overviewDock");
    m_overviewDock->setAllowedAreas(Qt::LeftDockWidgetArea | Qt::RightDockWidgetArea);
    m_overviewCanvas = new QgsMapOverviewCanvas(m_overviewDock, m_mapCanvas);
    m_overviewCanvas->enableAntiAliasing(true);
    m_overviewDock->setWidget(m_overviewCanvas);
    addDockWidget(Qt::RightDockWidgetArea, m_overviewDock);
    tabifyDockWidget(m_processingDock, m_overviewDock);
    m_processingDock->raise();

    // Identify Results Panel (Right, tabified with Processing/Overview)
    m_identifyDock = new QgsDockWidget(tr("Identify Features"), this);
    m_identifyDock->setObjectName("identifyDock");
    m_identifyDock->setAllowedAreas(Qt::LeftDockWidgetArea | Qt::RightDockWidgetArea);

    m_identifyResults = new QTextBrowser(m_identifyDock);
    m_identifyResults->setOpenExternalLinks(false);
    m_identifyResults->setPlaceholderText(tr("Click features on the map with the Identify tool to see their details."));
    m_identifyDock->setWidget(m_identifyResults);
    addDockWidget(Qt::RightDockWidgetArea, m_identifyDock);
    tabifyDockWidget(m_overviewDock, m_identifyDock);

    // Spectral Profile Panel (Right, tabified with Identify Results)
    m_spectralDock = new QgsDockWidget(tr("Spectral Curve"), this);
    m_spectralDock->setObjectName("spectralDock");
    m_spectralDock->setAllowedAreas(Qt::LeftDockWidgetArea | Qt::RightDockWidgetArea);

    m_spectralProfile = new SpectralProfileWidget(m_spectralDock);
    m_spectralDock->setWidget(m_spectralProfile);
    addDockWidget(Qt::RightDockWidgetArea, m_spectralDock);
    tabifyDockWidget(m_identifyDock, m_spectralDock);

    // Display stretch panel (renderer only — no export; like layer symbology stretch)
    m_histogramStretchDock = new QgsDockWidget( tr( "Display Stretch" ), this );
    m_histogramStretchDock->setObjectName( "histogramStretchDock" );
    m_histogramStretchDock->setAllowedAreas( Qt::LeftDockWidgetArea | Qt::RightDockWidgetArea );

    m_histogramStretch = new HistogramStretchWidget( m_histogramStretchDock );
    connect( m_histogramStretch, &HistogramStretchWidget::stretchApplied,
             this, [this]
    {
        // The renderer is replaced by the stretch widget. Force the canvas to
        // schedule a fresh map-render job after that replacement instead of
        // relying solely on the layer repaint notification.
        if ( m_mapCanvas )
            m_mapCanvas->refresh();
    } );
    m_histogramStretchDock->setWidget( m_histogramStretch );
    addDockWidget( Qt::RightDockWidgetArea, m_histogramStretchDock );
    tabifyDockWidget( m_spectralDock, m_histogramStretchDock );
    m_histogramStretchDock->hide();
    connect( m_histogramStretchDock, &QgsDockWidget::visibilityChanged, this,
             [this]( bool visible ) {
                 if ( !visible || !m_histogramStretch || !m_mapCanvas )
                     return;
                 auto *rl = qobject_cast<QgsRasterLayer *>( m_mapCanvas->currentLayer() );
                 if ( !rl )
                     return;
                 m_histogramStretch->setRasterLayer( rl );
                 m_histogramStretchDock->setWindowTitle(
                     tr( "Display Stretch — %1" ).arg( rl->name() ) );
             } );

    // Spectral Workbench 11 (endmember/table panel; independent dock, hidden
    // by default — the artifact path is loaded inside the panel).
    m_spectralWorkbenchDock = new QgsDockWidget( tr( "Spectral Workbench 11" ), this );
    m_spectralWorkbenchDock->setObjectName( "spectralWorkbenchDock" );
    m_spectralWorkbenchDock->setAllowedAreas( Qt::LeftDockWidgetArea | Qt::RightDockWidgetArea );
    m_spectralWorkbench = new SpectralWorkbenchPanel( m_spectralWorkbenchDock );
    m_spectralWorkbenchDock->setWidget( m_spectralWorkbench );
    addDockWidget( Qt::RightDockWidgetArea, m_spectralWorkbenchDock );
    tabifyDockWidget( m_histogramStretchDock, m_spectralWorkbenchDock );
    m_spectralWorkbenchDock->hide();

    // Log Panel (Bottom, tabified)
    m_logDock = new LogPanel(this);
    m_logDock->setObjectName("logDock");
    addDockWidget(Qt::BottomDockWidgetArea, m_logDock);

    // Unified Task Center projection panel (Bottom, tabified with Log).
    // Hidden by default — open from Ribbon 任务 → 任务中心 when needed.
    m_jobPanel = new RsJobPanel( this );
    // R25-D: result artifacts include vector outputs (rs:detect GPKG/SHP,
    // polygonize) — the kind-inferring seam (openPath) opens both; the
    // automatic post-task load path already uses it, the manual path must
    // not diverge.
    connect( m_jobPanel, &RsJobPanel::resultOpenRequested,
             this, [this]( const QString &path ) {
                 if ( !loadDataLayer( path ) )
                     statusBar()->showMessage(
                         tr( "Cannot open the artifacts on the map: %1" ).arg( path ), 5000 );
             } );
    addDockWidget( Qt::BottomDockWidgetArea, m_jobPanel );
    tabifyDockWidget( m_logDock, m_jobPanel );
    m_jobPanel->hide();
    ProcessingJobAdapter::registerProcessingJobExecutor();

    // Guided Workflow Panel (Right, tabified with processing)
    auto *workflowWidget = new GuidedWorkflowWidget(this);
    m_workflowDock = new QgsDockWidget(this);
    m_workflowDock->setObjectName("workflowDock");
    m_workflowDock->setWindowTitle(tr("Guided Workflow"));
    m_workflowDock->setWidget(workflowWidget);
    addDockWidget(Qt::RightDockWidgetArea, m_workflowDock);
    tabifyDockWidget(m_processingDock, m_workflowDock);

    // Undergraduate Lab Cockpit (Course Home + Guided Lab Workspace)
    {
        auto *cockpit = new sicnu::app::teaching::LabCockpitDock( this );
        cockpit->setOperatorLauncher( [this]( const QString &algorithmId,
                                              const QString &paramsJson ) {
            // Registered rs:/opencv: operators open in the EXISTING workbench
            // task panel (real registry schema form, TaskCenter run seam);
            // everything else keeps the QGIS Processing seam. paramsJson was
            // already validated by the cockpit and is PREFILL ONLY — the
            // form is filled, the student still presses Run.
            if ( sicnu::operators::RSOperatorRegistry::instance().hasOperator(
                   algorithmId.toStdString() )
                 && m_sessionController )
            {
                m_sessionController->openBareOperator( algorithmId );
                if ( m_taskPanel && !paramsJson.trimmed().isEmpty() ) {
                    const auto params =
                        sicnu::app::teaching::parseLabPrefillParams( paramsJson );
                    if ( params.isObject() && !params.empty() )
                        m_taskPanel->setFormValues( params );
                }
                return;
            }
            openProcessingAlgorithm( algorithmId ); // existing Processing seam
        } );
        cockpit->setCapsuleSourceProvider( [this]() -> sicnu::app::teaching::LabCapsuleSource {
            sicnu::app::teaching::LabCapsuleSource src;
            src.experimentDbPath = labExperimentDbPath();
            src.experimentId = labExperimentId();
            src.workspaceRoot = labWorkspaceRoot();
            return src;
        } );
        m_labCockpitDock = new QgsDockWidget( this );
        m_labCockpitDock->setObjectName( QStringLiteral( "labCockpitDock" ) );
        m_labCockpitDock->setWindowTitle( tr( "Undergraduate Lab Teaching Workbench" ) );
        m_labCockpitDock->setWidget( cockpit );
        addDockWidget( Qt::RightDockWidgetArea, m_labCockpitDock );
        tabifyDockWidget( m_workflowDock, m_labCockpitDock );
        m_labCockpitDock->hide();
    }

    // Teacher Authoring & Assessment Console (append-only; objectName distinct from #1237/#1238)
    {
        auto *admin = new sicnu::app::teaching_admin::TeachingAdminDock( this );
        m_teachingAdminDock = new QgsDockWidget( this );
        m_teachingAdminDock->setObjectName( QStringLiteral( "teachingAdminDock" ) );
        m_teachingAdminDock->setWindowTitle( tr( "Teacher Authoring & Assessment Console" ) );
        m_teachingAdminDock->setWidget( admin );
        addDockWidget( Qt::RightDockWidgetArea, m_teachingAdminDock );
        tabifyDockWidget( m_workflowDock, m_teachingAdminDock );
        m_teachingAdminDock->hide();
    }

    // AgentOps Control Center (R29-T03 WP09): the production session
    // driver's desktop face — run/resume/cancel/reconcile over the SAME
    // OpsDriver the MCP host (--mcp) and the CLI `session` command use
    // (seam bundle + live repair-capability provider), plus the human-only
    // repair-approval mint — the ONLY mint UI (#1733/#1760; previously the
    // dock class had no production instantiation, so a legitimately
    // approved science-changing repair was unreachable). Hidden by
    // default like the other power-user docks; toggled from the Window
    // menu below.
    {
        auto *dock =
            new ::sicnu::app::agent_ops::AgentOpsControlCenterDock( tr( "AgentOps Control Center" ), this );
        dock->setObjectName( QStringLiteral( "agentOpsControlCenterDock" ) );
        dock->setDriver( ::sicnu::agent::productionAgentOpsDriver() );
        m_agentOpsDock = dock;
        addDockWidget( Qt::RightDockWidgetArea, dock );
        tabifyDockWidget( m_workflowDock, dock );
        dock->hide();
    }

    // Data Doctor (track 02 WP A): the read-only doctor kernel's desktop
    // face — batch dataset examination runs on the bounded UI-scan pool;
    // the only repair path is an explicit operator task through the Task
    // Center seam. Hidden by default like the other power-user docks;
    // toggled from the Window menu below.
    {
        auto *dock = new QDockWidget( tr( "Data Doctor" ), this );
        dock->setObjectName( QStringLiteral( "DataDoctorDock" ) );
        dock->setWidget( new sicnu::app::DataDoctorDialog( dock ) );
        m_dataDoctorDock = dock;
        addDockWidget( Qt::RightDockWidgetArea, dock );
        tabifyDockWidget( m_workflowDock, dock );
        dock->hide();
    }

    // Runtime Observability (track 02 WP C): read-only projection over the
    // GPU plane, model session pool, agent.run.metrics trace events and the
    // fault registry. The panel never mutates what it shows; polling stops
    // when hidden. Hidden by default; toggled from the Window menu below.
    {
        auto *dock = new QDockWidget( tr( "Runtime Observability" ), this );
        dock->setObjectName( QStringLiteral( "RuntimeObservabilityDock" ) );
        dock->setWidget( new sicnu::app::RuntimeObservabilityDialog( dock ) );
        m_runtimeObservabilityDock = dock;
        addDockWidget( Qt::RightDockWidgetArea, dock );
        tabifyDockWidget( m_workflowDock, dock );
        dock->hide();
    }

    // Notification Center (GOAL 02 WP A): persistent cross-source alert
    // history (observability thresholds, Data Doctor batch, retention
    // dry-run, Task Center failures) over the Qt-free NotificationStore.
    // No main_window.h member (DECISIONS D-010): parented here, reachable
    // by objectName, toggled from the Window menu below. The history follows
    // the open workspace's governance DB via the store-path provider.
    {
        auto *dock = new QDockWidget( tr( "Notification Center" ), this );
        dock->setObjectName( QStringLiteral( "NotificationCenterDock" ) );
        auto *panel = new sicnu::app::NotificationCenterDialog( dock );
        panel->setStorePathProvider( [ this ]() -> std::string {
            sicnu::app::ProjectContext *context = projectContext();
            if ( !context )
                return {};
            const sicnu::workspace::WorkspaceService &service =
                context->workspaceService();
            return service.isStoreOpen() ? service.storePath().toStdString()
                                         : std::string();
        } );
        // Retention dry-run source (GOAL 02 source #3): dry-run plans land in
        // the history (DECISIONS D-012); toPurge > 0 reads as a warning.
        sicnu::outputs::setRetentionDryRunSink(
            []( const sicnu::outputs::RetentionPlan &plan )
            {
                sicnu::app::NotificationStore::instance().append(
                    "retention",
                    plan.toPurge > 0 ? "warning" : "info",
                    tr( "Retention dry-run plan ready" ).toStdString(),
                    tr( "%1 purge, %2 archive, %3 keep, %4 orphaned, %5 bytes live" )
                        .arg( plan.toPurge )
                        .arg( plan.toArchive )
                        .arg( plan.kept )
                        .arg( plan.markedOrphaned )
                        .arg( plan.totalBytes )
                        .toStdString() );
            } );
        if ( sicnu::app::ProjectContext *context = projectContext() )
        {
            const sicnu::workspace::WorkspaceService &service =
                context->workspaceService();
            if ( service.isStoreOpen() )
                sicnu::app::NotificationStore::instance().open(
                    service.storePath().toStdString() );
        }
        dock->setWidget( panel );
        // Action feedback (acknowledge/bundle results) surfaces on the
        // status bar like the other transient notices.
        connect( panel, &sicnu::app::NotificationCenterDialog::notificationActionFeedback,
                 this, [ this ]( const QString &message )
                 { statusBar()->showMessage( message, 5000 ); } );
        addDockWidget( Qt::RightDockWidgetArea, dock );
        tabifyDockWidget( m_workflowDock, dock );
        dock->hide();
    }

    // Run History (GOAL 04 WP B): persisted cross-session run records over
    // the Qt-free RunRecordStore (sicnu.run-record/1). No main_window.h
    // member (the GOAL 02 D-010 precedent): parented here, reachable by
    // objectName, toggled from the Window menu below. The history follows
    // the open workspace's governance DB via the store-path provider; the
    // terminal-hook warning sink lands in the notification center (D-11).
    {
        auto *dock = new QDockWidget( tr( "Run History" ), this );
        dock->setObjectName( QStringLiteral( "RunHistoryDock" ) );
        auto *panel = new sicnu::app::RunHistoryDialog( dock );
        panel->setStorePathProvider( [ this ]() -> std::string {
            sicnu::app::ProjectContext *context = projectContext();
            if ( !context )
                return {};
            const sicnu::workspace::WorkspaceService &service =
                context->workspaceService();
            return service.isStoreOpen() ? service.storePath().toStdString()
                                         : std::string();
        } );
        sicnu::run_history::setRunRecordWarningSink(
            []( const std::string &message )
            {
                sicnu::app::NotificationStore::instance().append(
                    "run-history", "warning",
                    QObject::tr( "Run history write degraded" ).toStdString(),
                    message );
            } );
        if ( sicnu::app::ProjectContext *context = projectContext() )
        {
            const sicnu::workspace::WorkspaceService &service =
                context->workspaceService();
            if ( service.isStoreOpen() )
                sicnu::run_history::RunRecordStore::instance().open(
                    service.storePath().toStdString() );
        }
        connect( panel, &sicnu::app::RunHistoryDialog::showOutputsRequested,
                 this, [ this ]( const QString &executionId )
                 {
                     showAgentCopilot();
                     if ( auto *copilot =
                              qobject_cast<sicnu::agent::AgentCopilotDockWidget *>(
                                  m_agentCopilotDock ) )
                         copilot->focusOutputsTab( executionId );
                 } );
        connect( panel, &sicnu::app::RunHistoryDialog::actionFeedback,
                 this, [ this ]( const QString &message )
                 { statusBar()->showMessage( message, 5000 ); } );
        // "All projects" jump (GOAL 05 WP A): open the aggregate row's
        // owning project through the regular project-open path.
        connect( panel, &sicnu::app::RunHistoryDialog::jumpToProjectRequested,
                 this, [ this ]( const QString &projectPath )
                 {
                     // false only after an attempted open fails. A declined
                     // guard returns true and must not claim the open failed.
                     if ( !openProjectInteractive( projectPath ) )
                         statusBar()->showMessage(
                             QObject::tr( "Could not open project %1" ).arg( projectPath ),
                             5000 );
                 } );
        dock->setWidget( panel );
        addDockWidget( Qt::RightDockWidgetArea, dock );
        tabifyDockWidget( m_workflowDock, dock );
        dock->hide();
    }

    // Window menu — add dock toggle actions
    // Data Manager toggle is added in setupDataManagerPanel() (created later).
    if (m_windowMenu) {
        m_windowMenu->addSeparator();
        m_windowMenu->addAction(m_layersDock->toggleViewAction());
        m_windowMenu->addAction(m_browserDock->toggleViewAction());
        m_windowMenu->addAction(m_processingDock->toggleViewAction());
        m_windowMenu->addAction(m_overviewDock->toggleViewAction());
        m_windowMenu->addAction(m_identifyDock->toggleViewAction());
        m_windowMenu->addAction(m_spectralDock->toggleViewAction());
        m_windowMenu->addAction(m_histogramStretchDock->toggleViewAction());
        if ( m_spectralWorkbenchDock )
            m_windowMenu->addAction( m_spectralWorkbenchDock->toggleViewAction() );
        m_windowMenu->addAction(m_logDock->toggleViewAction());
        if ( m_jobPanel )
          m_windowMenu->addAction( m_jobPanel->toggleViewAction() );
        m_windowMenu->addAction(m_workflowDock->toggleViewAction());
        if ( m_labCockpitDock )
            m_windowMenu->addAction( m_labCockpitDock->toggleViewAction() );
        if ( m_teachingAdminDock )
            m_windowMenu->addAction( m_teachingAdminDock->toggleViewAction() );
        if ( m_agentOpsDock )
            m_windowMenu->addAction( m_agentOpsDock->toggleViewAction() );
        if ( m_dataDoctorDock )
            m_windowMenu->addAction( m_dataDoctorDock->toggleViewAction() );
        if ( m_runtimeObservabilityDock )
            m_windowMenu->addAction( m_runtimeObservabilityDock->toggleViewAction() );
        // Notification Center has no main-window member (D-010); the toggle
        // action is owned by the dock, reachable through its objectName.
        if ( QDockWidget *notificationDock =
                 findChild<QDockWidget *>( QStringLiteral( "NotificationCenterDock" ) ) )
        {
            m_windowMenu->addAction( notificationDock->toggleViewAction() );
        }
        // Run History — same no-member objectName pattern (GOAL 04 WP B).
        if ( QDockWidget *runHistoryDock =
                 findChild<QDockWidget *>( QStringLiteral( "RunHistoryDock" ) ) )
        {
            m_windowMenu->addAction( runHistoryDock->toggleViewAction() );
        }
        // Task panel dock is created after setupDockWidgets (setupRibbonAndTaskPanel);
        // its toggle action is added there once the dock exists.
        m_windowMenu->addSeparator();

#ifdef SICNU_EMBED_PYTHON
        // Python Console (lazy-loaded) — use the dock's own toggleViewAction so
        // the Window menu stays in sync with the panel popup (#1097).
        {
            QAction *pythonAction = m_pythonDock->toggleViewAction();
            pythonAction->setText( tr( "Python Console" ) );
            m_windowMenu->addAction( pythonAction );
            connect( pythonAction, &QAction::toggled, this, [this]( bool visible ) {
                if ( !visible )
                    return;
                if ( !m_pythonConsole )
                {
                    statusBar()->showMessage( tr( "Initializing Python..." ) );
                    QWidget *placeholder = m_pythonDock->widget();
                    m_pythonConsole = new SicnuPythonConsole( m_pythonDock );
                    m_pythonDock->setWidget( m_pythonConsole.data() );
                    if ( placeholder && placeholder != m_pythonConsole.data() )
                        placeholder->deleteLater();
                    statusBar()->showMessage( tr( "Python ready" ), 3000 );
                }
                m_pythonDock->raise();
            } );
        }

        // Python Script Editor (lazy-loaded)
        {
            QAction *scriptEditorAction = m_pythonScriptEditorDock->toggleViewAction();
            scriptEditorAction->setText( tr( "Python Script Editor" ) );
            m_windowMenu->addAction( scriptEditorAction );
            connect( scriptEditorAction, &QAction::toggled, this, [this]( bool visible ) {
                if ( !visible )
                    return;
                if ( !m_pythonScriptEditor )
                {
                    statusBar()->showMessage( tr( "Initializing Python script editor..." ) );
                    QWidget *placeholder = m_pythonScriptEditorDock->widget();
                    m_pythonScriptEditor = new Sicnu::PythonScriptEditor( m_pythonScriptEditorDock );
                    connect( m_pythonScriptEditor.data(), &Sicnu::PythonScriptEditor::statusMessage,
                             this, [this]( const QString &message ) {
                                 statusBar()->showMessage( message, 3000 );
                             } );
                    m_pythonScriptEditorDock->setWidget( m_pythonScriptEditor.data() );
                    if ( placeholder && placeholder != m_pythonScriptEditor.data() )
                        placeholder->deleteLater();
                    statusBar()->showMessage( tr( "Python script editor ready" ), 3000 );
                }
                m_pythonScriptEditorDock->raise();
            } );
        }

m_windowMenu->addSeparator();
#endif
        QAction *resetLayoutAction = m_windowMenu->addAction(tr("Reset Layout"));
        connect(resetLayoutAction, &QAction::triggered, this, &QgisDesktopWindow::resetPanelLayout);
    }
}

void QgisDesktopWindow::setupDataManagerPanel()
{
    // Must run after ProjectContext is created.
    // Data Manager = project data catalog (elevated); layer tree = active view only.
    if ( !m_projectContext || m_dataManagerPanel )
        return;

    // Workspace Governance 3.0 browser (Platform 3.0 Phase S): paged,
    // virtualized view over the governance index — no per-asset widgets.
    // Backed by the ProjectContext WorkspaceService (Data vs Results/History
    // split: raw assets live in DataManagerPanel; governed entities here).
    m_workspaceBrowserPanel = new sicnu::app::WorkspaceBrowserPanel( this );
    m_workspaceBrowserPanel->setWorkspaceService(
        &m_projectContext->workspaceService() );
    m_workspaceBrowserDock = new QDockWidget( tr( "Workspace Governance" ), this );
    m_workspaceBrowserDock->setWidget( m_workspaceBrowserPanel );
    // Governance rows open on the map through the Data/Display seam.
    connect( m_workspaceBrowserPanel, &sicnu::app::WorkspaceBrowserPanel::openPathRequested,
             this, [this]( const QString &path ) {
                 if ( !loadDataLayer( path ) )
                     statusBar()->showMessage(
                         tr( "Cannot open the artifacts on the map: %1" ).arg( path ), 5000 );
             } );
    m_workspaceBrowserDock->setObjectName( QStringLiteral( "workspaceBrowserDock" ) );
    addDockWidget( Qt::LeftDockWidgetArea, m_workspaceBrowserDock );
    if ( m_dataManagerPanel )
        tabifyDockWidget( m_dataManagerPanel, m_workspaceBrowserDock );
    else if ( m_layersDock )
        tabifyDockWidget( m_layersDock, m_workspaceBrowserDock );
    m_workspaceBrowserDock->hide();

    m_dataManagerPanel =
        new sicnu::DataManagerPanel( &m_projectContext->dataManager(), this );
    m_dataManagerPanel->setWindowTitle( tr( "Data Management" ) );
    addDockWidget( Qt::LeftDockWidgetArea, m_dataManagerPanel );
    if ( m_layersDock )
        tabifyDockWidget( m_layersDock, m_dataManagerPanel );
    // Prefer catalog front after setup (product shell also raises it).
    m_dataManagerPanel->raise();

    connect( m_dataManagerPanel, &sicnu::DataManagerPanel::importRequested,
             this, [this]() { importLayer(); } );

    connect( m_dataManagerPanel, &sicnu::DataManagerPanel::displayRequested,
             this, [this]( sicnu::data::AssetId assetId ) {
        // ActiveViewHost owns active-view display routing (Wave C).
        if ( !m_activeViewHost
             || !m_activeViewHost->displayAsset( assetId ) )
        {
            QMessageBox::warning(
                this, tr( "Add to Display" ),
                tr( "Cannot add the data assets to the current view." ) );
        }
    } );

    enum class UnloadOneResult
    {
        Success,
        Failed,
        Cancelled
    };
    auto unloadOne = [this]( sicnu::data::AssetId assetId, bool confirm ) -> UnloadOneResult {
        if ( !m_projectContext )
            return UnloadOneResult::Failed;
        sicnu::data::DataManager &dataManager = m_projectContext->dataManager();
        const sicnu::data::UnloadPlan plan = dataManager.planUnload( assetId );
        if ( confirm )
        {
            QString detail = tr( "Unload this data asset from the project?" );
            if ( !plan.activeLeases().isEmpty() )
            {
                detail = tr( "This asset is referenced by %1 display / processing leases. Unloading removes the corresponding presentation.\n\n"
                             "Continue with the cascading unload?" )
                             .arg( plan.activeLeases().size() );
            }
            const auto choice = QMessageBox::question(
                this, tr( "Unload Data Assets" ), detail,
                QMessageBox::Yes | QMessageBox::No, QMessageBox::No );
            if ( choice != QMessageBox::Yes )
                return UnloadOneResult::Cancelled;
        }
        const sicnu::data::UnloadPlan confirmed =
            plan.activeLeases().isEmpty() ? plan : plan.confirmedCascade();
        return static_cast<bool>( dataManager.unload( confirmed ) )
                   ? UnloadOneResult::Success
                   : UnloadOneResult::Failed;
    };

    connect( m_dataManagerPanel, &sicnu::DataManagerPanel::unloadRequested,
             this, [this, unloadOne]( sicnu::data::AssetId assetId ) {
        if ( !m_projectContext )
            return;
        // Confirm path: use the same confirmation/cascade construction as the
        // batch path so the two cannot drift apart. If the user accepts and
        // unload fails, surface a warning.
        if ( unloadOne( assetId, true ) == UnloadOneResult::Failed )
        {
            QMessageBox::warning(
                this, tr( "Unload Data Assets" ),
                tr( "This data asset cannot be unloaded." ) );
        }
    } );

    connect( m_dataManagerPanel, &sicnu::DataManagerPanel::unloadRequestedMany,
             this, [this, unloadOne]( const QList<sicnu::data::AssetId> &ids ) {
        if ( ids.isEmpty() || !m_projectContext )
            return;
        const auto choice = QMessageBox::question(
            this, tr( "Batch Unload" ),
            tr( "Unload the selected %1 data assets from the project?\n"
                "If display / processing references exist, their presentations are removed cascadingly." )
              .arg( ids.size() ),
            QMessageBox::Yes | QMessageBox::No, QMessageBox::No );
        if ( choice != QMessageBox::Yes )
            return;

        int ok = 0;
        int failed = 0;
        for ( const sicnu::data::AssetId &id : ids )
        {
            if ( unloadOne( id, false ) == UnloadOneResult::Success )
                ++ok;
            else
                ++failed;
        }
        if ( failed > 0 )
        {
            QMessageBox::warning(
                this, tr( "Batch Unload" ),
                tr( "Finished: %1 succeeded, %2 failed." ).arg( ok ).arg( failed ) );
        }
        else if ( statusBar() )
        {
            statusBar()->showMessage( tr( "Unloaded %1 data assets" ).arg( ok ), 4000 );
        }
    } );

    connect( m_dataManagerPanel, &sicnu::DataManagerPanel::promoteRequested,
             this, [this]( sicnu::data::AssetId assetId ) {
        if ( !m_projectContext )
            return;
        const auto promoted = m_projectContext->dataManager().promote( assetId );
        if ( !promoted )
        {
            QMessageBox::warning(
                this, tr( "Promote to Project Persistent" ),
                tr( "This temporary data asset cannot be promoted." ) );
        }
    } );

    connect( m_dataManagerPanel, &sicnu::DataManagerPanel::relocateRequested,
             this, [this]( sicnu::data::AssetId assetId ) {
        if ( !m_projectContext )
            return;
        sicnu::data::DataManager &dataManager = m_projectContext->dataManager();
        const auto snapshot = dataManager.asset( assetId );
        if ( !snapshot )
        {
            QMessageBox::warning( this, tr( "Re-link Missing Source" ),
                                  tr( "This data asset cannot be found." ) );
            return;
        }
        const QString oldPath = snapshot->source().canonicalSource;
        const QString newPath = QFileDialog::getOpenFileName(
            this, tr( "Re-link Missing Source — choose a new source file" ), oldPath,
            tr( "All Supported Files (*.tif *.tiff *.vrt *.shp *.gpkg *.geojson);;" )
              + tr( "Rasters (*.tif *.tiff *.vrt);;" )
              + tr( "Vectors (*.shp *.gpkg *.geojson);;" )
              + tr( "All Files (*)" ) );
        if ( newPath.isEmpty() )
            return;
        sicnu::data::SourceDescriptor replacement = snapshot->source();
        replacement.canonicalSource = newPath;
        const auto result = dataManager.relocate(
            sicnu::data::RelocateRequest{ assetId, replacement } );
        if ( !result )
        {
            QString detail = tr( "This data asset cannot be re-linked." );
            if ( !result.diagnostics().isEmpty() )
                detail = result.diagnostics().constFirst().message;
            QMessageBox::warning( this, tr( "Re-link Missing Source" ), detail );
        }
        else if ( statusBar() )
        {
            statusBar()->showMessage(
                tr( "Re-linked asset %1 → %2" ).arg( assetId.toString() ).arg( newPath ), 5000 );
        }
    } );

    if ( m_windowMenu )
        m_windowMenu->addAction( m_dataManagerPanel->toggleViewAction() );
}

void QgisDesktopWindow::showDataManagerPanel()
{
    if ( !m_dataManagerPanel )
        setupDataManagerPanel();
    if ( !m_dataManagerPanel )
        return;
    m_dataManagerPanel->show();
    m_dataManagerPanel->raise();
}

void QgisDesktopWindow::showAgentCopilot()
{
    showRightWorkbenchDock( m_agentCopilotDock );
}

void QgisDesktopWindow::setupRibbonAndTaskPanel()
{
    // Right-side task panel for atomic workflow tools (primary RS tool surface).
    // Do not tabify with Processing Toolbox — that stack made two UIs fight for the
    // same dock area. Processing stays available from 窗口 menu for experts.
    m_taskPanel = new TaskPanelHost( this );
    m_taskPanelDock = new QgsDockWidget( tr( "Tasks" ), this );
    m_taskPanelDock->setObjectName( QStringLiteral( "rsTaskPanelDock" ) );
    m_taskPanelDock->setAllowedAreas( Qt::LeftDockWidgetArea | Qt::RightDockWidgetArea );
    m_taskPanelDock->setWidget( m_taskPanel );
    addDockWidget( Qt::RightDockWidgetArea, m_taskPanelDock );
    // Start hidden; openWorkflowTool() shows it when a tool is chosen.
    m_taskPanelDock->hide();

    if ( m_windowMenu )
        m_windowMenu->addAction( m_taskPanelDock->toggleViewAction() );

    // Single Task Center UI is the bottom RsJobPanel (rsJobPanelDock).
    // F-05/F-06 (ui-backend-state-parity-r4): auto-load requests are stamped
    // with the session that started the task (recorded at taskAdded). A
    // request arriving after the shell moved on — project open/new or Save
    // As bumped the epoch — is dropped with a status-bar trace instead of
    // landing in the context the user has already left.
    connect( &sicnu::TaskCenter::instance(), &sicnu::TaskCenter::taskAdded,
             this, [this]( const sicnu::AlgorithmTaskInfo &info ) {
                 if ( info.autoLoadLayer && !info.outputLayerPath.isEmpty() )
                 {
                     m_autoLoadTaskEpoch.insert( info.taskId, m_sessionEpoch );
                     // Bound the map: task ids are monotonic, so dropping the
                     // smallest keys retires the oldest submissions first.
                     while ( m_autoLoadTaskEpoch.size() > 256 )
                         m_autoLoadTaskEpoch.erase( m_autoLoadTaskEpoch.begin() );
                 }
             } );
    connect( &sicnu::TaskCenter::instance(), &sicnu::TaskCenter::layerAutoLoadRequested,
             this, [this]( const QString &path, long taskId ) {
                 // Pair by task id — a FIFO pop would mispair when tasks
                 // complete out of order, and an unpaired request (its task
                 // never registered, e.g. pre-window submission) is stale by
                 // definition and dropped with a trace.
                 const auto it = m_autoLoadTaskEpoch.constFind( taskId );
                 if ( it == m_autoLoadTaskEpoch.constEnd() )
                 {
                     statusBar()->showMessage(
                         tr( "Dropped stale task auto-load: %1" ).arg( path ), 5000 );
                     return;
                 }
                 const quint64 submittedEpoch = it.value();
                 m_autoLoadTaskEpoch.erase( it );
                 if ( submittedEpoch != m_sessionEpoch )
                 {
                     statusBar()->showMessage(
                         tr( "Dropped stale task auto-load: %1" ).arg( path ), 5000 );
                     return;
                 }
                 // Generic path open → DataManager + main Display View.
                 ( void ) loadDataLayer( path );
             } );

    // Session controller bridges TaskPanelHost ↔ WorkflowRuntime
    m_sessionController = new WorkflowSessionController( this );
    if ( m_projectContext )
    {
        m_sessionController->setDataManager( &m_projectContext->dataManager() );
        // Workbench 9.0 M6: the task panel's enum provider reads the
        // authoritative asset store for x-ui-enum-source "assets".
        if ( auto *provider = m_taskPanel->enumProvider() )
            provider->attachDataManager( &m_projectContext->dataManager() );
    }
    m_sessionController->registerBuiltins();
    m_sessionController->bindPanel( m_taskPanel );

    m_pipelineDock = new sicnu::workflow::gui::PipelineEditorDock( this );
    addDockWidget( Qt::RightDockWidgetArea, m_pipelineDock );
    m_pipelineDock->hide();

    auto *agentCopilotDock = new sicnu::agent::AgentCopilotDockWidget( this, sicnu::TaskCenter::instance() );
    m_agentCopilotDock = agentCopilotDock;
    addDockWidget( Qt::RightDockWidgetArea, agentCopilotDock );
    if ( m_projectContext )
    {
        agentCopilotDock->setContext( &m_projectContext->dataManager(),
                                      m_activeViewHost->mapCanvas() );
        // Workspace Governance 3.0 seam: governance tools read the
        // project-scoped WorkspaceService through AgentServices.
        sicnu::workspace::WorkspaceService *const scopedWorkspaceService =
            &m_projectContext->workspaceService();
        sicnu::agent::AgentServices::instance().setWorkspaceService(
            scopedWorkspaceService );
        // #1559: AgentServices is a process singleton that outlives this
        // window, so the seam must be released when the window dies —
        // governance tools would otherwise dereference a destroyed
        // WorkspaceService from their JobEngine worker threads (the same
        // dangling-pointer hazard as the TaskCenter/temporal catalog seams
        // cleared in ~QgisDesktopWindow, #1454). Release only while the seam
        // still names THIS window's service, so a window opened later keeps
        // the service it wired.
        connect( this, &QObject::destroyed, [scopedWorkspaceService]() {
            if ( sicnu::agent::AgentServices::instance().workspaceService()
                 == scopedWorkspaceService )
            {
                sicnu::agent::AgentServices::instance().setWorkspaceService(
                    nullptr );
            }
        } );
    }
    agentCopilotDock->hide();
    // First-class surface: the copilot must be discoverable from the 窗口
    // menu like every other panel (it is a QDockWidget, so it also joins the
    // chrome right-click popup via createPopupMenu automatically).
    if ( m_windowMenu )
        m_windowMenu->addAction( agentCopilotDock->toggleViewAction() );

    // Outputs encryption track (GOAL 04 / WP-C): pack an export directory
    // into a password-protected sicnu.export-vault/1 vault (this file owns
    // the one permitted call point; see the track planning notes).
    if ( m_windowMenu )
    {
        QAction *exportVaultAction = m_windowMenu->addAction( tr( "Encrypted Export Vault…" ) );
        connect( exportVaultAction, &QAction::triggered, this, [this] {
            ExportCryptoDialog dialog( this );
            dialog.exec();
        } );
    }

    // Auto-display normally presents committed assets. The explicit result
    // action also loads through the active view when auto-display is unavailable.

    connect( agentCopilotDock, &sicnu::agent::AgentCopilotDockWidget::showResultOnMapRequested,
             this, [this]( const QString &assetIdText ) {
        const auto assetId = sicnu::data::AssetId::fromString( assetIdText );
        if ( !assetId || !m_activeViewHost
             || !m_activeViewHost->displayAsset( *assetId, true ) )
        {
            QMessageBox::warning(
                this, tr( "Add to Display" ),
                tr( "Cannot add the data assets to the current view." ) );
        }
    } );

    connect( agentCopilotDock, &sicnu::agent::AgentCopilotDockWidget::viewPlanInCanvasRequested,
             this, [this]( const QJsonObject &planJson ) {
                 if ( !m_pipelineDock || !m_pipelineDock->pipelineCanvas() )
                 {
                     // Silently dropping the request left the user with no
                     // feedback at all (#2164).
                     statusBar()->showMessage(
                         tr( "The workflow editor is not available; the plan cannot be shown." ),
                         8000 );
                     return;
                 }

                 // The workflow editor joins the shared right tab group.
                 showRightWorkbenchDock( m_pipelineDock );

                 // Convert once through the shared QJson→Json::Value
                 // helper (ADR 0048) before applying plan id/title
                 // defaults.
                 Json::Value cppPlan = sicnu::processing::jsonValueFromQJson( planJson );

                 if ( !cppPlan.isMember( "id" ) )
                     cppPlan["id"] = "agent_plan";
                 if ( !cppPlan.isMember( "title" ) )
                     cppPlan["title"] = "AI Agent Generated Workflow";

                 sicnu::workflow::WorkflowDefinition def;
                 std::string parseErr;
                 if ( sicnu::workflow::workflowDefinitionFromJson( cppPlan, def, parseErr ) )
                 {
                     m_pipelineDock->pipelineCanvas()->loadWorkflowDefinition( def );
                 }
                 else
                 {
                     // A rejected plan must say why instead of appearing to
                     // do nothing (#2164).
                     statusBar()->showMessage(
                         tr( "Plan rejected: %1" )
                             .arg( QString::fromStdString( parseErr ) ),
                         8000 );
                     qWarning( "workflow plan rejected: %s", parseErr.c_str() );
                 }
             } );

    m_sessionController->bindCanvas( m_pipelineDock->pipelineCanvas() );

    connect( m_pipelineDock, &sicnu::workflow::gui::PipelineEditorDock::runFullWorkflowRequested,
             m_sessionController, &WorkflowSessionController::runFullWorkflow );
    connect( m_pipelineDock, &sicnu::workflow::gui::PipelineEditorDock::stopWorkflowRequested,
             m_sessionController, &WorkflowSessionController::stopWorkflow );

    connect( m_sessionController, &WorkflowSessionController::requestLoadRaster,
             this, [this]( const QString &path ) {
                 ( void ) loadDataLayer( path );
             } );
    connect( m_sessionController, &WorkflowSessionController::statusMessage,
             this, [this]( const QString &msg ) {
                 statusBar()->showMessage( msg, 5000 );
             } );
    connect( m_sessionController, &WorkflowSessionController::requestOpenWorkspace,
             this, [this]( const QString &kind ) {
                 if ( kind == QLatin1String( "obia" ) )
                     openObiaWindow();
                 else if ( kind == QLatin1String( "classify" ) )
                     openClassificationWindow();
             } );
    // Result artifacts open on the map through the Data/Display seam.
    connect( m_taskPanel, &TaskPanelHost::resultOpenRequested,
             this, [this]( const QString &path ) {
                 if ( !loadDataLayer( path ) )
                     statusBar()->showMessage(
                         tr( "Cannot open the artifacts on the map: %1" ).arg( path ), 5000 );
             } );
    connect( m_taskPanel, &TaskPanelHost::closeClicked, this, [this]() {
        if ( m_taskPanelDock )
            m_taskPanelDock->hide();
    } );

    // ArcGIS Pro style: full-width top chrome ABOVE left/right docks.
    // setMenuWidget() only gets a menubar-height slot in practice and compresses
    // the ribbon; top-dock + setCorner(Top*Corner, TopDock) is the reliable
    // way to 置顶拉通 across the whole window.
    m_ribbonController = new RibbonController( this, this );
    m_ribbonBar = m_ribbonController->createRibbonBar();
    connect( m_ribbonController, &RibbonController::openWorkflowTool,
             this, &QgisDesktopWindow::openWorkflowTool );
    connect( m_ribbonController, &RibbonController::ribbonCollapsedChanged,
             this, &QgisDesktopWindow::layoutToolbarsUnderRibbon );
    // A font/theme change only recomputes metrics — it must not be reported
    // as a collapse-state change (#1817 follow-up).
    connect( m_ribbonController, &RibbonController::ribbonMetricsChanged,
             this, &QgisDesktopWindow::layoutToolbarsUnderRibbon );
    // Restore the persisted collapse state (setter persists toggles).
    {
        QSettings settings;
        if ( settings.value( QStringLiteral( "ribbon/collapsed" ), false ).toBool() )
            m_ribbonController->setRibbonCollapsed( true );
    }

    auto *chrome = new QWidget;
    chrome->setObjectName( QStringLiteral( "rsTopChrome" ) );
    chrome->setSizePolicy( QSizePolicy::Expanding, QSizePolicy::Preferred );
    // Base: tabs(30) + content(96) = 126 (QAT inlined into tab row).
    // + optional toolbar strip (0–2 × 32) under the ribbon.
    constexpr int kRibbonOnlyH = 126;
    chrome->setMinimumHeight( kRibbonOnlyH );

    auto *chromeLay = new QVBoxLayout( chrome );
    chromeLay->setContentsMargins( 0, 0, 0, 0 );
    chromeLay->setSpacing( 0 );
    chromeLay->addWidget( m_ribbonBar );

    // Adaptive 1–2 row toolbar flow under the ribbon (draggable, resizable).
    m_toolbarStrip = new QWidget( chrome );
    m_toolbarStrip->setObjectName( QStringLiteral( "rsToolbarStrip" ) );
    m_toolbarStrip->setSizePolicy( QSizePolicy::Expanding, QSizePolicy::Fixed );
    m_toolbarStrip->setFixedHeight( 0 );
    m_toolbarStrip->hide();
    auto *stripLay = new QVBoxLayout( m_toolbarStrip );
    stripLay->setContentsMargins( 0, 0, 0, 0 );
    stripLay->setSpacing( 0 );
    m_toolbarFlowHost = new RsToolbarFlowHost( m_toolbarStrip );
    stripLay->addWidget( m_toolbarFlowHost );
    connect( m_toolbarFlowHost, &RsToolbarFlowHost::geometryChanged, this, [this]() {
        if ( m_layoutingToolbarsUnderRibbon )
            return;
        // Only adjust chrome height when user drags/resizes inside the flow host.
        const int stripH = m_toolbarFlowHost ? m_toolbarFlowHost->usedHeight() : 0;
        const int kBaseChrome = ( m_ribbonController && m_ribbonController->isRibbonCollapsed() )
                            ? qMax( 30, m_ribbonBar->fontMetrics().height() + 10 )
                            : qMax( 126, m_ribbonBar->sizeHint().height() );
        const int kRowH = SicnuUi::Tokens::toolbarRowHeight( m_ribbonBar->fontMetrics() );
        m_toolbarStrip->setFixedHeight( stripH );
        m_toolbarStrip->setMinimumHeight( stripH );
        m_toolbarStrip->setMaximumHeight( 2 * kRowH );
        if ( stripH > 0 )
            m_toolbarStrip->show();
        else
            m_toolbarStrip->hide();
        const int chromeH = kBaseChrome + stripH;
        if ( m_topChrome )
        {
            m_topChrome->setFixedHeight( chromeH );
            m_topChrome->setMinimumHeight( chromeH );
            m_topChrome->setMaximumHeight( kBaseChrome + 2 * kRowH );
            m_topChrome->updateGeometry();
        }
        if ( QDockWidget *ribbonDock = findChild<QDockWidget *>( QStringLiteral( "rsRibbonDock" ) ) )
        {
            ribbonDock->setFixedHeight( chromeH );
            ribbonDock->setMinimumHeight( chromeH );
            ribbonDock->setMaximumHeight( kBaseChrome + 2 * kRowH );
            ribbonDock->updateGeometry();
            // resizeDocks() rejects docks that are not yet in the main window's
            // dock layout ("one QDockWidget is not part of the layout"). The
            // setFixedHeight above is the authoritative sizing in that case.
            if ( dockWidgetArea( ribbonDock ) != Qt::NoDockWidgetArea )
                resizeDocks( { ribbonDock }, { chromeH }, Qt::Vertical );
        }
    } );
    chromeLay->addWidget( m_toolbarStrip );

    m_topChrome = chrome;

    // Ribbon right-click → panel/toolbar toggles (also on ribbon internals).
    auto installChromeMenu = [this]( QWidget *w ) {
        if ( !w )
            return;
        w->setContextMenuPolicy( Qt::CustomContextMenu );
        connect( w, &QWidget::customContextMenuRequested, this,
                 [this, w]( const QPoint &pos ) {
                     QMenu *menu = createPopupMenu();
                     if ( !menu )
                         return;
                     menu->setAttribute( Qt::WA_DeleteOnClose );
                     menu->popup( w->mapToGlobal( pos ) );
                 } );
    };
    installChromeMenu( chrome );

    // Corners claim the top strip so the dock spans over left/right docks.
    setCorner( Qt::TopLeftCorner, Qt::TopDockWidgetArea );
    setCorner( Qt::TopRightCorner, Qt::TopDockWidgetArea );

    auto *ribbonDock = new QDockWidget( this );
    ribbonDock->setObjectName( QStringLiteral( "rsRibbonDock" ) );
    ribbonDock->setWindowTitle( QString() );
    ribbonDock->setFeatures( QDockWidget::NoDockWidgetFeatures );
    ribbonDock->setAllowedAreas( Qt::TopDockWidgetArea );
    ribbonDock->setTitleBarWidget( new QWidget( ribbonDock ) ); // no title chrome
    ribbonDock->setWidget( chrome );
    ribbonDock->setSizePolicy( QSizePolicy::Expanding, QSizePolicy::Preferred );
    ribbonDock->setMinimumHeight( kRibbonOnlyH );
    ribbonDock->setMaximumHeight( kRibbonOnlyH + 64 ); // + 2×32 toolbar rows
    addDockWidget( Qt::TopDockWidgetArea, ribbonDock );
    // Ensure no menu-widget leftovers steal vertical space.
    setMenuWidget( nullptr );

    // Adopt product toolbars into the chrome strip (below band rail).
    layoutToolbarsUnderRibbon();
}

void QgisDesktopWindow::layoutToolbarsUnderRibbon()
{
    // Host product toolbars in RsToolbarFlowHost under the ribbon:
    // 1–2 adaptive rows, each bar draggable + resizable.
    //
    // Never use QMainWindow TopToolBarArea — it stacks above top docks.
    // Guard re-entry: show/hide syncs toggleViewAction and can loop.
    if ( !m_toolbarStrip || !m_toolbarFlowHost || m_layoutingToolbarsUnderRibbon )
        return;

    m_layoutingToolbarsUnderRibbon = true;
    struct LayoutGuard
    {
        bool &flag;
        ~LayoutGuard() { flag = false; }
    } guard{ m_layoutingToolbarsUnderRibbon };

    const QList<QToolBar *> ordered = { m_mapToolsToolBar, m_digitizeToolBar };

    QAction *mapToggle = m_mapToolsToolBar ? m_mapToolsToolBar->toggleViewAction() : nullptr;
    QAction *digToggle = m_digitizeToolBar ? m_digitizeToolBar->toggleViewAction() : nullptr;
    std::unique_ptr<QSignalBlocker> blockMap;
    std::unique_ptr<QSignalBlocker> blockDig;
    if ( mapToggle )
        blockMap = std::make_unique<QSignalBlocker>( mapToggle );
    if ( digToggle )
        blockDig = std::make_unique<QSignalBlocker>( digToggle );

    QHash<QToolBar *, bool> wantByBar;
    for ( QToolBar *tb : ordered )
    {
        if ( !tb )
            continue;
        QAction *toggle = tb->toggleViewAction();
        bool wantVisible = false;
        const QVariant forced = tb->property( "rsWantVisible" );
        if ( forced.isValid() )
        {
            wantVisible = forced.toBool();
            tb->setProperty( "rsWantVisible", QVariant() );
        }
        else
        {
            wantVisible = toggle ? toggle->isChecked() : true;
            if ( toggle && !toggle->isChecked() && !tb->isHidden() )
                wantVisible = true;
        }
        wantByBar.insert( tb, wantVisible );
        if ( toggle )
            toggle->setChecked( wantVisible );
    }

    // Drop non-product main-window toolbars from restoreState.
    for ( QToolBar *tb : findChildren<QToolBar *>() )
    {
        if ( !tb || tb == m_mapToolsToolBar || tb == m_digitizeToolBar )
            continue;
        tb->hide();
        if ( toolBarArea( tb ) != Qt::NoToolBarArea )
            removeToolBar( tb );
    }
    for ( QToolBar *tb : ordered )
    {
        if ( tb && toolBarArea( tb ) != Qt::NoToolBarArea )
            removeToolBar( tb );
        if ( tb )
        {
            tb->setWindowFlags( Qt::Widget );
            tb->setMovable( false );
            tb->setFloatable( false );
            tb->setAllowedAreas( {} );
        }
    }

    // Register bars once; subsequent layouts only update visibility / reflow.
    if ( !m_toolbarFlowHost->hasProductToolbars() )
        m_toolbarFlowHost->setProductToolbars( ordered );
    m_toolbarFlowHost->applyVisibility( wantByBar );

    const int kBaseChrome = ( m_ribbonController && m_ribbonController->isRibbonCollapsed() )
                            ? qMax( 30, m_ribbonBar->fontMetrics().height() + 10 )
                            : qMax( 126, m_ribbonBar->sizeHint().height() );
    const int kRowH = SicnuUi::Tokens::toolbarRowHeight( m_ribbonBar->fontMetrics() );
    const int stripH = m_toolbarFlowHost->usedHeight();

    m_toolbarStrip->setFixedHeight( stripH );
    m_toolbarStrip->setMinimumHeight( stripH );
    m_toolbarStrip->setMaximumHeight( 2 * kRowH );
    if ( stripH > 0 )
        m_toolbarStrip->show();
    else
        m_toolbarStrip->hide();

    const int chromeH = kBaseChrome + stripH;
    if ( m_topChrome )
    {
        m_topChrome->setFixedHeight( chromeH );
        m_topChrome->setMinimumHeight( chromeH );
        m_topChrome->setMaximumHeight( kBaseChrome + 2 * kRowH );
        m_topChrome->updateGeometry();
    }
    if ( QDockWidget *ribbonDock = findChild<QDockWidget *>( QStringLiteral( "rsRibbonDock" ) ) )
    {
        ribbonDock->setFixedHeight( chromeH );
        ribbonDock->setMinimumHeight( chromeH );
        ribbonDock->setMaximumHeight( kBaseChrome + 2 * kRowH );
        ribbonDock->updateGeometry();
        if ( dockWidgetArea( ribbonDock ) != Qt::NoDockWidgetArea )
            resizeDocks( { ribbonDock }, { chromeH }, Qt::Vertical );
    }
}

void QgisDesktopWindow::applyProductShellLayout()
{
    // Product shell: full-width Ribbon on top; optional classic toolbars under it
    // (max two rows — 导航与显示 / 数字化). Primary tools remain on the Ribbon.

    // Full-width top strip over left/right docks.
    setCorner( Qt::TopLeftCorner, Qt::TopDockWidgetArea );
    setCorner( Qt::TopRightCorner, Qt::TopDockWidgetArea );
    setMenuWidget( nullptr );

    // Default product bar: keep 导航与显示 on. Do NOT force-off 数字化 here —
    // that wiped the user's context-menu toggle after every shell re-apply.
    // Digitize default-off is set once in setupToolbars() / resetPanelLayout().
    if ( m_mapToolsToolBar )
    {
        m_mapToolsToolBar->show();
        if ( m_mapToolsToolBar->toggleViewAction() )
            m_mapToolsToolBar->toggleViewAction()->setChecked( true );
        m_mapToolsToolBar->setProperty( "rsWantVisible", true );
    }
    // Honor current digitize toggle (checked → second row).
    if ( m_digitizeToolBar && m_digitizeToolBar->toggleViewAction() )
    {
        const bool digOn = m_digitizeToolBar->toggleViewAction()->isChecked();
        m_digitizeToolBar->setProperty( "rsWantVisible", digOn );
    }
    layoutToolbarsUnderRibbon();

    auto hideDock = []( QDockWidget *dock ) {
        if ( dock )
            dock->hide();
    };
    hideDock( m_processingDock );
    hideDock( m_workflowDock );
    hideDock( m_overviewDock );
    hideDock( m_identifyDock );
    hideDock( m_spectralDock );
    hideDock( m_histogramStretchDock );
    // Log stays available but collapsed by default to reduce vertical noise.
    hideDock( m_logDock );
    // Task Center (RsJobPanel) is on-demand — empty list should not steal map height.
    // Open via Ribbon 任务 → 任务中心, or panel context menu.
    hideDock( m_jobPanel );

    // Left: Data Manager is the elevated catalog; view layer tree is secondary tab.
    // Browser stays hidden until needed.
    if ( m_browserDock )
        m_browserDock->hide();
    if ( m_layersDock )
        m_layersDock->show();
    // Data Manager = project data identity (ADR 0010). Raise over 视图图层.
    if ( m_dataManagerPanel )
    {
        m_dataManagerPanel->show();
        m_dataManagerPanel->raise();
    }
    else if ( m_layersDock )
    {
        m_layersDock->raise();
    }

    // Workflow tool host (rsTaskPanelDock) only when a tool is open.
    hideDock( m_taskPanelDock );

    // Pin ribbon dock to top with fixed product height.
    if ( QDockWidget *ribbonDock = findChild<QDockWidget *>( QStringLiteral( "rsRibbonDock" ) ) )
    {
        ribbonDock->setFeatures( QDockWidget::NoDockWidgetFeatures );
        ribbonDock->setAllowedAreas( Qt::TopDockWidgetArea );
        if ( !ribbonDock->titleBarWidget() )
            ribbonDock->setTitleBarWidget( new QWidget( ribbonDock ) );
        ribbonDock->show();
        addDockWidget( Qt::TopDockWidgetArea, ribbonDock );
        ribbonDock->raise();
    }
    if ( m_topChrome )
        m_topChrome->show();
    // Re-apply toolbar strip geometry after dock height pin.
    layoutToolbarsUnderRibbon();
    if ( m_ribbonBar )
        m_ribbonBar->show();

    // Keep the detached action-host menubar hidden (never install it).
    if ( m_hiddenMenuBar )
    {
        m_hiddenMenuBar->setNativeMenuBar( false );
        m_hiddenMenuBar->setMaximumHeight( 0 );
        m_hiddenMenuBar->hide();
    }
}

void QgisDesktopWindow::refreshWorkflowLayerChoices()
{
    if ( !m_sessionController )
        return;

    QStringList ids;
    QStringList names;
    const QMap<QString, QgsMapLayer *> layers = QgsProject::instance()->mapLayers();
    for ( auto it = layers.constBegin(); it != layers.constEnd(); ++it )
    {
        QgsMapLayer *layer = it.value();
        if ( !layer || !qobject_cast<QgsRasterLayer *>( layer ) )
            continue;
        ids.append( it.key() );
        names.append( layer->name() );
    }
    m_sessionController->setLayerChoices( ids, names );
}

void QgisDesktopWindow::openWorkflowTool( const QString &definitionId )
{
    if ( !m_sessionController || !m_taskPanelDock )
        return;

    refreshWorkflowLayerChoices();
    m_sessionController->openTool( definitionId );
    m_taskPanelDock->show();
    m_taskPanelDock->raise();
}
