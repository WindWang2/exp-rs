// main_window_project.cpp — Project I/O and data import
#include "main_window.h"

#include "app_paths.h"
#include "active_view_host.h"
#include "experiment/bridge/execution_event_conversion.h"
#include "experiment/bridge/lab_report.h"
#include "experiment/bridge/lab_report_writers.h"
#include "experiment/bridge/lab_run_recorder.h"
#include "preview/asset_preview_service.h"
#include "project_context.h"
#include "dialogs/stac_browser_dialog.h"
#include "dialogs/product_import_dialog.h"
#include "operators/framework/rs_operation_logger.h"
#include "panels/data_manager_panel.h"
#include "workflow/workflow_run_coordinator.h"
#include "workbench/mission_timeline_panel.h"
#include "workbench/mission_context_store.h"
#include "workbench/project_session_boundary.h"
#include "teaching/lab_cockpit_dock.h"
#include "workbench/selection_context.h"
#include "workbench/step_explanation_section.h"
#include "data_project_serializer.h"
#include "session/crash_record.h"
#include "session/recent_projects.h"
#include "session/session_paths.h"

#include <QCoreApplication>
#include <QBuffer>
#include <QDateTime>
#include <QDir>
#include <QFile>
#include <QFileDialog>
#include <QFileInfo>
#include <QSaveFile>
#include <QSignalBlocker>
#include <QInputDialog>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QLineEdit>
#include <QMessageBox>
#include <qgsmessagebar.h>
#include <QSettings>
#include <qgscoordinatereferencesystem.h>
#include <QStatusBar>
#include <QStringList>

#include <qgsproject.h>
#include <qgsmapcanvas.h>
#include <layout/qgsprintlayout.h>
#include <layout/qgslayoutmanager.h>
#include <layout/qgslayoutdesignerdialog.h>

// ── Project Actions ────────────────────────────────────────────────────────

void QgisDesktopWindow::setLabRecordingContext( const QString &dbPath,
                                                const QString &experimentId,
                                                const QString &workspaceRoot )
{
    m_labExperimentDbPath = dbPath;
    m_labExperimentId = experimentId;
    m_labWorkspaceRoot = workspaceRoot;
    // Project boundary: the cockpit must drop artifact/run/capsule refs and
    // validation summaries recorded under the PREVIOUS context — a stale
    // runId otherwise binds the next capsule export to another project's
    // experiment store. Also fires on the opt-out path (empty context).
    if ( m_labCockpitDock ) {
        if ( auto *cockpit = qobject_cast<sicnu::app::teaching::LabCockpitDock *>(
                 m_labCockpitDock->widget() ) )
            cockpit->onRecordingContextChanged();
    }
}

namespace
{
// D5 lab-report wiring. The recorder is recreated per opened project: the
// bridge deliberately refuses re-binding a live recorder to a second db
// (ADR 0143), and project switches must never land one lab's runs in
// another project's experiment store.
sicnu::experiment::LabRunRecorder *s_labRecorder = nullptr;

constexpr const char *kLabAutoRecordKey = "lab/autoRecordExperimentRuns";
constexpr const char *kLabStudentKey = "lab/studentName";
constexpr const char *kLabSessionKey = "lab/sessionName";
constexpr int kMaxReportThumbnails = 8;

// RS14-15 R3: a project switch is a story boundary for the why-this-step
// surface too. The D17 designer dock (and the last run's provenance evidence
// attached to the section) survives the switch, so the session boundary must
// drop both the evidence and the stale pipeline-node selection.
void resetStepExplanationSession( QgisDesktopWindow *win )
{
    if ( !win )
        return;
    if ( auto *section = win->findChild<sicnu::app::StepExplanationSection *>() )
        section->clearRunEvidence();
    if ( auto *context = win->findChild<sicnu::app::SelectionContext *>() )
        context->notifyPipelineNodeSelection( QString() );
}

/// Auto-recording per ADR 0143 / goal D5: every lab execution of the opened
/// project registers an experiment run. Opt-out (never opt-in) via
/// QSettings `lab/autoRecordExperimentRuns`; a bound recorder keeps its
/// already-started stories truthful when disabled mid-flight.
void ensureLabRecordingForProject( QgisDesktopWindow *win, const QString &projectPath )
{
    QSettings settings;
    if ( !settings.value( QLatin1String( kLabAutoRecordKey ), true ).toBool() ) {
        // Recording opted out: the cockpit must see "no recording context",
        // not a stale one from a previously opened project.
        if ( win )
            win->setLabRecordingContext( QString(), QString(), QString() );
        return;
    }

    const QFileInfo projectInfo( projectPath );
    if ( projectInfo.fileName().isEmpty() ) {
        if ( win )
            win->setLabRecordingContext( QString(), QString(), QString() );
        return;
    }

    const QString dbPath =
        projectInfo.dir().filePath( QStringLiteral( ".sicnu/lab/experiments.db" ) );
    QDir().mkpath( QFileInfo( dbPath ).absolutePath() );

    if ( s_labRecorder )
    {
        // Queued events for the old instance are dropped with it; a project
        // switch is a story boundary, not a mid-run event.
        s_labRecorder->deleteLater();
        s_labRecorder = nullptr;
    }
    s_labRecorder = new sicnu::experiment::LabRunRecorder(
        sicnu::workflow::WorkflowRunCoordinator::instance(), QCoreApplication::instance() );
    // The operation trail (RSOperationLogger, jsoncpp) rides into the run
    // evidence through the injected source; the science side never links the
    // operator stack.
    s_labRecorder->setOperationTrailSource( []() {
        return sicnu::experiment::jsonCppToQJson(
                   sicnu::operators::RSOperationLogger::instance().toJson() )
            .toArray();
    } );

    QString error;
    const QString experimentId =
        QStringLiteral( "lab-%1" ).arg( projectInfo.completeBaseName() );
    if ( !s_labRecorder->enable( dbPath, experimentId, projectInfo.completeBaseName(),
                                 QStringLiteral( "课堂实验记录" ), QString(), &error ) )
    {
        s_labRecorder->deleteLater();
        s_labRecorder = nullptr;
        qWarning( "lab recording not enabled: %s", qUtf8Printable( error ) );
        if ( win )
            win->setLabRecordingContext( QString(), QString(), QString() );
        return;
    }
    if ( win )
        win->setLabRecordingContext( dbPath, experimentId,
                                     projectInfo.dir().absolutePath() );
}

void stopLabRecording()
{
    // The cleared project has no lab anymore: no NEW stories may land in the
    // previous project's store. Already-recorded runs keep their records.
    if ( s_labRecorder )
        s_labRecorder->setRecordingEnabled( false );
}

/// The session is empty (New Project, or Open Project past the point of no
/// return): the previous project's mission must not survive the boundary.
/// A live m_mission/m_missionRuntime left over from the old project used to
/// leak across — the first save of the next project then hit the "no
/// authority at the target path → first publication" branch of
/// onProjectWrite and published the OLD mission into the NEW project's
/// sidecar and project XML. Mirrors stopLabRecording()'s story boundary for
/// the mission authority; the panel and the out-of-process sidecar watcher
/// must follow the state, not keep presenting the dead project's timeline.
void resetMissionSessionState( sicnu::app::MissionContext &mission,
                               sicnu::app::MissionRuntimeState &runtime,
                               sicnu::app::MissionTimelinePanel *panel,
                               QFileSystemWatcher *watcher )
{
    mission = {};
    runtime = {};
    if ( panel )
    {
        panel->setTimeline( sicnu::app::MissionTimeline{} );
        panel->setMissionHeader( QString(), sicnu::app::MissionStage::Import, 0, 0 );
    }
    if ( watcher && !watcher->files().isEmpty() )
        watcher->removePaths( watcher->files() );
}

/// Thumbnails for the report, generated through the existing bounded raster
/// preview path (overview-backed, no upsampling); PNG at ≤512 px long edge.
QVector<sicnu::experiment::LabReportThumbnail> collectThumbnails( const QString &labId )
{
    QVector<sicnu::experiment::LabReportThumbnail> thumbnails;
    if ( !s_labRecorder || !s_labRecorder->store() )
        return thumbnails;

    const auto runs =
        s_labRecorder->store()->listRuns( labId, QString(), QString(), 0, 50 );
    if ( !runs )
        return thumbnails;

    const QStringList renderableSuffixes{
        QStringLiteral( "tif" ), QStringLiteral( "tiff" ), QStringLiteral( "png" ),
        QStringLiteral( "jpg" ), QStringLiteral( "jpeg" ),
    };
    for ( const auto &run : runs.value().second )
    {
        for ( const auto &artifact : run.artifacts() )
        {
            if ( thumbnails.size() >= kMaxReportThumbnails )
                return thumbnails;
            QFileInfo info( artifact.path );
            if ( !renderableSuffixes.contains( info.suffix().toLower() ) )
                continue;
            sicnu::experiment::LabReportThumbnail thumbnail;
            thumbnail.sourcePath = artifact.path;
            thumbnail.sourceSizeBytes = info.size();
            const auto preview =
                sicnu::app::renderRasterPreview( artifact.path, QSize( 512, 512 ) );
            if ( preview.status == sicnu::app::PreviewRender::Status::Ready )
            {
                QBuffer pngBuffer;
                if ( preview.image.save( &pngBuffer, "PNG" ) )
                    thumbnail.pngBytes = pngBuffer.buffer();
                else
                    thumbnail.error = QStringLiteral( "PNG encoding failed" );
            }
            else
            {
                thumbnail.error = preview.error;
            }
            thumbnails.append( thumbnail );
        }
    }
    return thumbnails;
}

/// Bytes of one mission authority file, taken before QgsProject::write so a
/// writeProject that publishes the sidecar and rotates .last-good can be
/// undone when the project file itself is not committed.
struct AuthorityFileSnapshot
{
    QString path;
    bool existed = false;
    QByteArray bytes;
};

AuthorityFileSnapshot captureAuthorityFile( const QString &path, QString *error )
{
    AuthorityFileSnapshot snap;
    snap.path = path;
    if ( path.isEmpty() || !QFileInfo::exists( path ) )
        return snap;
    snap.existed = true;
    QFile file( path );
    if ( !file.open( QIODevice::ReadOnly ) )
    {
        if ( error && error->isEmpty() )
            *error = path;
        return snap;
    }
    snap.bytes = file.readAll();
    if ( file.error() != QFile::NoError && error && error->isEmpty() )
        *error = path;
    return snap;
}

bool restoreAuthorityFile( const AuthorityFileSnapshot &snap )
{
    if ( snap.path.isEmpty() )
        return true;
    if ( !snap.existed )
    {
        if ( !QFileInfo::exists( snap.path ) )
            return true;
        return QFile::remove( snap.path );
    }
    QSaveFile out( snap.path );
    if ( !out.open( QIODevice::WriteOnly ) )
        return false;
    if ( out.write( snap.bytes ) != static_cast<qint64>( snap.bytes.size() ) )
    {
        out.cancelWriting();
        return false;
    }
    return out.commit();
}

} // namespace

void QgisDesktopWindow::resetSessionStoryState()
{
    // F-05 (ui-backend-state-parity-r4): the session story changed — every
    // task auto-load submitted before this point belongs to a dead session.
    ++m_sessionEpoch;
    // The cleared project has no lab: stop recording so later runs cannot
    // land in the previous project's experiment store, and clear the
    // recording context so no consumer (lab cockpit, cockpit capsule export)
    // keeps presenting the dead project's experiment db.
    stopLabRecording();
    setLabRecordingContext( QString(), QString(), QString() );
    // Story boundary: the empty session owns no mission either.
    resetMissionSessionState( m_mission, m_missionRuntime, m_missionPanel,
                              m_missionSidecarWatcher );
    // …and no why-this-step scope from the previous project's runs (RS14-15 R3).
    resetStepExplanationSession( this );
}

void QgisDesktopWindow::newProject()
{
    if (!confirmWorkbenchShutdown(tr("New Project")))
        return;
    if (!checkUnsavedChanges())
        return;

    if ( !m_projectContext )
    {
        QMessageBox::warning( this, tr( "New Project" ),
                              tr( "The project Data Context is unavailable." ) );
        return;
    }

    if ( m_mapCanvas )
        m_mapCanvas->stopRenderingAndSettle();

    const auto cleared =
        m_projectContext->clearProject( *QgsProject::instance() );
    if ( !cleared )
    {
        QStringList details;
        for ( const auto &diagnostic : cleared.diagnostics() )
            details.append( QStringLiteral( "[%1] %2" )
                                .arg( diagnostic.code, diagnostic.message ) );
        QMessageBox::warning(
            this, tr( "New Project" ),
            tr( "Failed to clear the project data context:\n%1" )
                .arg( details.join( '\n' ) ) );
        return;
    }

    resetSessionStoryState();

    // Session resilience (WP-B): the empty session owns no crash-recovery
    // project either.
    sicnu::app::session::CrashRecord::updateSessionProject(
        sicnu::app::session::sessionDataDir().toStdString(), std::string() );

    // #2309: the Preferences tip says new projects use preferences/defaultCrs.
    // Saving the preference only rewrote the live project; a new project
    // kept whatever CRS clearProject left behind.
    {
      const QString auth = QSettings().value( QStringLiteral( "preferences/defaultCrs" ),
                                              QStringLiteral( "EPSG:4326" ) ).toString();
      const QgsCoordinateReferenceSystem crs( auth );
      if ( crs.isValid() )
        QgsProject::instance()->setCrs( crs );
    }

    renderEmptySessionShell();
    statusBar()->showMessage(tr("New project created"), 3000);
}

void QgisDesktopWindow::renderEmptySessionShell()
{
    if ( m_mapCanvas )
    {
        // The wiped session owns no edit context either: the editing
        // actions are disabled below, so an edit tool left active would
        // keep the canvas dispatching clicks into a project that no
        // longer exists (stale tool vs. dead actions).
        m_mapCanvas->setMapTool( m_panTool );
        m_mapCanvas->setLayers({});
        m_mapCanvas->refresh();
    }
    updateCanvasEmptyState();
    updateLayersEmptyState();
    updateEditingUI(nullptr);
    updateWindowTitle();
    refreshWorkspaceBrowser();
}

void QgisDesktopWindow::newLayout()
{
    // Create a new print layout and register with project layout manager
    QgsPrintLayout *layout = new QgsPrintLayout( QgsProject::instance() );
    layout->initializeDefaults();
    QgsProject::instance()->layoutManager()->addLayout( layout );

    // Create and show the layout designer
    auto *designer = new QgsLayoutDesignerDialog( layout, m_mapCanvas, this );
    designer->window()->setAttribute( Qt::WA_DeleteOnClose );
    designer->window()->show();
}

bool QgisDesktopWindow::openProjectFrom(const QString &filePath)
{
    if ( !m_projectContext )
    {
        QMessageBox::warning(
            this, tr( "Open Project" ),
            tr( "The project Data Context is unavailable." ) );
        return false;
    }

    if ( m_mapCanvas )
        m_mapCanvas->stopRenderingAndSettle();

    // One open transaction (probe → clear → story boundary → store →
    // read, with the failure rollback) lives in
    // workbench/project_session_boundary — the window only renders the
    // typed outcome.
    const auto outcome = openProjectSession(
        *m_projectContext, *QgsProject::instance(), filePath,
        [this] {
            // Session is empty now: the previous project's story (lab
            // recording, mission authority) must not leak into whatever
            // the read below brings — or fails to bring.
            resetSessionStoryState();
        } );

    switch ( outcome.stage )
    {
        case sicnu::app::ProjectSessionOpenResult::Stage::ProbeFailed:
        case sicnu::app::ProjectSessionOpenResult::Stage::ReadFailed:
        {
            QMessageBox::warning(
                this, tr( "Open Project" ),
                tr( "Failed to open project:\n%1" ).arg( filePath ) );
            if ( outcome.stage ==
                 sicnu::app::ProjectSessionOpenResult::Stage::ReadFailed )
            {
                // The session is now the consistent EMPTY state (the
                // transaction rolled the phantom fileName/store back):
                // mirror newProject's empty-session rendering so the
                // canvas, empty-state overlays and the title cannot
                // keep presenting the failed target.
                renderEmptySessionShell();
                sicnu::app::session::CrashRecord::updateSessionProject(
                    sicnu::app::session::sessionDataDir().toStdString(), std::string() );
                statusBar()->showMessage(
                    tr( "Open failed — session reset to an empty project" ), 4000 );
            }
            // Lab already stopped and its context cleared (ReadFailed) or
            // never touched (ProbeFailed): nothing about the failed target
            // advanced, and a later save still targets the session's real
            // (previous) file — never the failed one.
            return false;
        }
        case sicnu::app::ProjectSessionOpenResult::Stage::ClearFailed:
        {
            QMessageBox::warning(
                this, tr( "Open Project" ),
                tr( "Failed to release the current project data:\n%1" )
                    .arg( outcome.diagnostics.join( '\n' ) ) );
            return false;
        }
        case sicnu::app::ProjectSessionOpenResult::Stage::Succeeded:
            break;
    }

    refreshCanvasLayers();
    updateCanvasEmptyState();
    updateLayersEmptyState();
    updateCrsDisplay();
    updateEditingUI(currentVectorLayer());
    updateWindowTitle();
    refreshWorkspaceBrowser();
    // WP07 (R28-T04 A4): a digitizing/measure tool left mounted from the
    // previous project must not carry into the newly opened one — reset to
    // pan (the empty-shell path already did this).
    if ( m_mapCanvas && m_panTool )
        m_mapCanvas->setMapTool( m_panTool );
    // D5: this project's lab executions now register as experiment runs
    // (opt-out via QSettings lab/autoRecordExperimentRuns).
    ensureLabRecordingForProject( this, filePath );
    // Session resilience (GOAL 02 WP-A): the autosave cadence restarts for
    // the new target. The target's existing sidecar is deliberately KEPT —
    // recovery (WP-B) may still need it, and opening is not a save.
    m_lastAutosaveMs = 0;
    m_autosavePreflightNotified = false;
    // WP-B: the crash record must name the project whose sidecar recovery
    // should offer after an unclean exit.
    sicnu::app::session::CrashRecord::updateSessionProject(
        sicnu::app::session::sessionDataDir().toStdString(), filePath.toStdString() );
    // WP-C: the successful open lands in the recent-projects store.
    sicnu::app::session::RecentProjects::recordOpen(
        sicnu::app::session::sessionDataDir().toStdString(), filePath.toStdString(), 0 );
    if ( !outcome.governanceStoreOpened )
    {
        // The open line used to replace this warning. Keep both: the status
        // text names the project, and the warning stays on the message bar.
        statusBar()->showMessage(
            tr( "Opened project: %1 — governance store unavailable: workspace state runs in memory-only mode" )
                .arg( filePath ),
            8000 );
        if ( m_messageBar )
        {
            m_messageBar->pushMessage(
                tr( "Open Project" ),
                tr( "Governance store unavailable: workspace state runs in memory-only mode" ),
                Qgis::MessageLevel::Warning,
                0 );
        }
    }
    else
    {
        statusBar()->showMessage( tr( "Opened project: %1" ).arg( filePath ), 3000 );
    }
    return true;
}

void QgisDesktopWindow::openProject()
{
    if (!confirmWorkbenchShutdown(tr("Open Project")))
        return;
    if (!checkUnsavedChanges())
        return;

    QString filePath = QFileDialog::getOpenFileName(
        this, tr("Open Project"), "",
        tr("QGIS Project Files (*.qgs *.qgz);;All Files (*)")
    );
    if (!filePath.isEmpty())
        openProjectFrom(filePath);
}

bool QgisDesktopWindow::openProjectInteractive(const QString &filePath)
{
    // A declined guard is not a failed open: the run-history jump reserves
    // the false return for openProjectFrom's failure status.
    if (!confirmWorkbenchShutdown(tr("Open Project")))
        return true;
    if (!checkUnsavedChanges())
        return true;
    return openProjectFrom(filePath);
}

bool QgisDesktopWindow::refuseUnserializableProjectData()
{
    // #1747: a downgrade refusal inside QgsProject::writeProject cannot
    // abort the save — the file was still overwritten with no SICNU
    // extension block, destroying the governed state the guard protects.
    // Refuse BEFORE the write so the on-disk project stays untouched.
    if ( !m_projectContext )
        return false;
    const sicnu::data::Result<void> preflight =
        sicnu::app::DataProjectSerializer::canWrite( *m_projectContext );
    if ( preflight )
        return false;

    QStringList details;
    for ( const sicnu::data::Diagnostic &diagnostic : preflight.diagnostics() )
        details.append( QStringLiteral( "[%1] %2" )
                            .arg( diagnostic.code, diagnostic.message ) );
    QMessageBox::warning(
        this, tr( "Save Refused" ),
        tr( "The project was NOT saved:\n%1\n\n"
            "Saving in this state would strip the SICNU data catalog from "
            "the project file. Re-open the project (to restore the "
            "governance store) or restore the store, then save again." )
            .arg( details.join( QLatin1Char( '\n' ) ) ) );
    if ( statusBar() )
        statusBar()->showMessage( tr( "Save refused — project data would be lost" ), 6000 );
    return true;
}

void QgisDesktopWindow::saveProject()
{
    if (QgsProject::instance()->fileName().isEmpty()) {
        saveProjectAs();
    } else if (refuseUnserializableProjectData()) {
        // Downgrade refusal: the on-disk file keeps its SICNU block (#1747).
        updateWindowTitle();
    } else if (QgsProject::instance()->write()) {
        updateWindowTitle();
        statusBar()->showMessage(tr("Project saved"), 3000);
        const QString projectSaveNotice =
            property( "sicnuPendingProjectSaveNotice" ).toString();
        setProperty( "sicnuPendingProjectSaveNotice", QString() );
        if ( !projectSaveNotice.isEmpty() )
            QMessageBox::warning( this, tr( "Mission Context" ), projectSaveNotice );
        // Session resilience (GOAL 02 WP-A): a real save supersedes the
        // autosave sidecar — drop it so recovery never offers stale state.
        clearAutosaveSidecar(QgsProject::instance()->fileName());
    } else {
        // #1052: a failed write must never be reported as success — the user
        // would exit believing the work persisted. Drop any notice staged
        // by writeProject; the file was not committed.
        setProperty( "sicnuPendingProjectSaveNotice", QString() );
        QMessageBox::warning(
            this, tr("Save Project"),
            tr("Failed to save project:\n%1").arg(QgsProject::instance()->fileName()) );
        statusBar()->showMessage( tr( "Failed to save project" ), 4000 );
        updateWindowTitle();
    }
}

bool QgisDesktopWindow::saveProjectAsTo(const QString &filePath)
{
    // A directory target cannot become a project file: refuse before the
    // transaction mutates anything. (QgsProject::write emits writeProject
    // before any target I/O, so a doomed write would still publish the
    // mission sidecar beside the target.)
    if ( QFileInfo( filePath ).isDir() )
    {
        QMessageBox::warning(
            this, tr("Save Project"),
            tr("Cannot save to:\n%1\n(the path is a directory)").arg(filePath) );
        return false;
    }

    // #1747: same preflight as saveProject — a Save As whose serialization
    // would be refused must not run (the writeProject refusal cannot abort
    // the write, and the new file would carry no SICNU block).
    if ( refuseUnserializableProjectData() )
        return false;

    // #1097: QgsProject::write(filename) sets mFile BEFORE the write. Hold
    // prior identity/governance until the write succeeds so a failure does
    // not leave title/store pointing at a file that was never saved.
    const QString previousPath = QgsProject::instance()->fileName();
    // onProjectWrite publishes the mission sidecar and rotates .last-good
    // during writeProject, before the project file is committed. Snapshot
    // the previous authority (and the in-memory timeline) so a failed write
    // cannot leave a newer sidecar or last-good behind.
    const sicnu::app::MissionContext previousMission = m_mission;
    const sicnu::app::MissionRuntimeState previousRuntime = m_missionRuntime;
    const QString targetSidecar =
        sicnu::app::missionSidecarPathForProject( filePath );
    const QString targetLastGood =
        sicnu::app::missionRuntimeLastGoodPathForProject( filePath );
    QString snapshotError;
    const AuthorityFileSnapshot sidecarSnap =
        captureAuthorityFile( targetSidecar, &snapshotError );
    const AuthorityFileSnapshot lastGoodSnap =
        captureAuthorityFile( targetLastGood, &snapshotError );
    if ( !snapshotError.isEmpty() )
    {
        QMessageBox::warning(
            this, tr( "Save Project" ),
            tr( "Cannot save to:\n%1\n\nThe existing mission authority could not be read, "
                "so a failed save would destroy it:\n%2" )
                .arg( filePath, snapshotError ) );
        return false;
    }

    // The mission authority follows this session: re-home its recorded
    // project ref BEFORE the write, so the sidecar published beside the new
    // file already carries the new identity. A stale ref is not cosmetic —
    // mission reconciliation refuses to run while context.projectRef differs
    // from the open file, so a moved project would silently lose it. A
    // failed write rolls the whole in-memory mission back.
    if ( m_mission.projectRef != filePath )
        m_mission.projectRef = filePath;
    if ( m_missionRuntime.timeline.projectRef() != filePath )
        m_missionRuntime.timeline.setProjectRef( filePath );

    if ( QgsProject::instance()->write(filePath) )
    {
        const bool workspaceReady = !m_projectContext ||
            m_projectContext->reopenWorkspaceStore( filePath );
        // The mission sidecar now lives next to the NEW project file (the
        // save itself wrote it): re-arm the out-of-process watcher on the
        // new path, or agent commits land next to the new file without
        // the GUI ever noticing while the old path kept triggering.
        armMissionSidecarWatcher();
        updateWindowTitle();
        refreshWorkspaceBrowser();
        // F-06 (ui-backend-state-parity-r4): Save As re-homes the session
        // identity — task auto-loads submitted under the previous identity
        // must not land into the re-homed context.
        ++m_sessionEpoch;
        // Session resilience (GOAL 02 WP-A): both the old and the new file
        // are fully saved — neither may keep a pending autosave sidecar.
        clearAutosaveSidecar(previousPath);
        clearAutosaveSidecar(filePath);
        sicnu::app::session::CrashRecord::updateSessionProject(
            sicnu::app::session::sessionDataDir().toStdString(), filePath.toStdString() );
        sicnu::app::session::RecentProjects::recordOpen(
            sicnu::app::session::sessionDataDir().toStdString(), filePath.toStdString(), 0 );
        if ( workspaceReady )
            statusBar()->showMessage(tr("Project saved to: %1").arg(filePath), 3000);
        else
            QMessageBox::warning( this, tr( "Save Project" ),
                tr( "The project was saved to %1. Its governance database could not be opened "
                    "or populated. The saved workspace document will be used until the database is available." )
                    .arg( filePath ) );
        const QString projectSaveNotice =
            property( "sicnuPendingProjectSaveNotice" ).toString();
        setProperty( "sicnuPendingProjectSaveNotice", QString() );
        if ( !projectSaveNotice.isEmpty() )
            QMessageBox::warning( this, tr( "Mission Context" ), projectSaveNotice );
        return true;
    }

    setProperty( "sicnuPendingProjectSaveNotice", QString() );

    // writeProject already replaced the sidecar, rotated .last-good, and may
    // have adopted the target's timeline into memory. Put both back; a
    // nested refresh from the watcher must not republish the failed save.
    QSignalBlocker sidecarWatcherBlock( m_missionSidecarWatcher );
    Q_UNUSED( sidecarWatcherBlock );
    m_mission = previousMission;
    m_missionRuntime = previousRuntime;
    if ( m_missionPanel )
    {
        m_missionPanel->setTimeline( m_missionRuntime.timeline );
        m_missionPanel->setMissionHeader(
            m_mission.missionId, m_missionRuntime.timeline.currentStage(),
            m_missionRuntime.timeline.revision(),
            m_missionRuntime.timeline.lastEventSeq() );
    }
    QStringList restoreProblems;
    if ( !restoreAuthorityFile( sidecarSnap ) )
        restoreProblems.append( sidecarSnap.path );
    if ( !restoreAuthorityFile( lastGoodSnap ) )
        restoreProblems.append( lastGoodSnap.path );
    QgsProject::instance()->setFileName( previousPath );
    updateWindowTitle();
    QString message = tr( "Failed to save project to:\n%1" ).arg( filePath );
    if ( !restoreProblems.isEmpty() )
        message += tr( "\n\nThe previous mission sidecar could not be restored:\n%1" )
                       .arg( restoreProblems.join( QLatin1Char( '\n' ) ) );
    QMessageBox::warning( this, tr( "Save Project" ), message );
    statusBar()->showMessage( tr( "Failed to save project" ), 4000 );
    return false;
}

void QgisDesktopWindow::saveProjectAs()
{
    QString filePath = QFileDialog::getSaveFileName(
        this, tr("Save Project"), "",
        tr("QGIS Project Files (*.qgs);;All Files (*)")
    );
    if (!filePath.isEmpty())
        saveProjectAsTo(filePath);
}

void QgisDesktopWindow::importLayer()
{
    // Raster includes ENVI (.dat / .hdr; extensionless binaries via All files)
    const QString filter = tr(
      "All supported files (*.tif *.tiff *.img *.jp2 *.png *.jpg *.jpeg *.asc *.dat *.hdr *.bil *.bsq *.bip *.shp *.gpkg *.geojson *.kml *.gml);;"
      "Raster files (*.tif *.tiff *.img *.jp2 *.png *.jpg *.jpeg *.asc *.dat *.hdr *.bil *.bsq *.bip);;"
      "ENVI raster (*.dat *.hdr *.img *.bil *.bsq *.bip);;"
      "Vector files (*.shp *.gpkg *.geojson *.kml *.gml);;"
      "All files (*)" );
    const QStringList paths = QFileDialog::getOpenFileNames(
      this, tr( "Import Data (multi-select)" ), AppPaths::dataDir(), filter );
    if ( paths.isEmpty() || !m_activeViewHost )
      return;

    int ok = 0;
    int failed = 0;
    for ( const QString &path : paths )
    {
      if ( path.isEmpty() )
        continue;
      if ( m_activeViewHost->loadLayer( path ) )
        ++ok;
      else
        ++failed;
    }

    if ( m_dataManagerPanel )
    {
      m_dataManagerPanel->show();
      m_dataManagerPanel->raise();
      m_dataManagerPanel->refresh();
    }

    if ( failed == 0 )
    {
      statusBar()->showMessage(
        tr( "Imported %1 files" ).arg( ok ), 4000 );
    }
    else
    {
      statusBar()->showMessage(
        tr( "Import finished: %1 succeeded, %2 failed" ).arg( ok ).arg( failed ), 6000 );
    }
}

void QgisDesktopWindow::browseStacCatalog()
{
    StacBrowserDialog dlg(m_mapCanvas, this);
    dlg.exec();
}

void QgisDesktopWindow::openProductImportDialog(const QString &family)
{
    if ( !m_projectContext )
    {
        QMessageBox::information( this, tr( "Import Product" ),
                                  tr( "The project data context is unavailable." ) );
        return;
    }

    ProductImportDialog dialog( this );
    dialog.setDataManager( &m_projectContext->dataManager() );
    dialog.setProductFamily( family );
    // The dialog runs the probe-preview-commit transaction itself; on accept
    // the collection + selected band children are registered and the Data
    // Manager panel refreshes via collectionAdded/assetAdded.
    dialog.exec();
}

void QgisDesktopWindow::exportLabReport()
{
    auto &logger = sicnu::operators::RSOperationLogger::instance();
    sicnu::experiment::LabRunRecorder *recorder = s_labRecorder;
    // A disabled recorder may still finish runs for the previous session.
    // Only the experiment bound to this window can supply its report.
    if ( !recorder || m_labExperimentId.isEmpty() ||
         recorder->experimentId() != m_labExperimentId ||
         recorder->experimentDbPath() != m_labExperimentDbPath )
    {
        QMessageBox::information( this, tr( "Export Lab Report" ),
                                  tr( "No experiment is open for the current project." ) );
        return;
    }
    sicnu::experiment::ExperimentStore *store = recorder->store();

    // listRuns fails as an empty Result. value() on that Result throws
    // bad_optional_access out of this GUI slot (#1934).
    bool storeHasRuns = false;
    if ( store )
    {
        const auto listed =
            store->listRuns( recorder->experimentId(), QString(), QString(), 0, 1 );
        if ( listed )
            storeHasRuns = !listed.value().second.isEmpty();
    }
    if ( logger.recordCount() == 0 && !storeHasRuns )
    {
        QMessageBox::information( this, tr( "Export Lab Report" ),
                                  tr( "No operations have been recorded yet." ) );
        return;
    }
    // The report anchors on registered experiment runs (lineage + replay
    // need a run identity). The store — not this session's recorder memory —
    // decides: runs recorded by a previous session export fine (the trail is
    // read back from the run evidence). With auto-recording opted out there
    // is no store to anchor to — say so instead of exporting an unanchored
    // trail.
    if ( !store || !storeHasRuns )
    {
        QMessageBox::information(
            this, tr( "Export Lab Report" ),
            tr( "No experiment runs are registered for this project.\n\n"
                "Lab auto-recording is opt-out: it enables when a project is "
                "opened (setting: %1)." )
                .arg( QLatin1String( kLabAutoRecordKey ) ) );
        return;
    }

    // Header metadata: asked once per export, prefilled + persisted — the
    // report never invents a student or session identity.
    QSettings settings;
    bool ok = false;
    const QString student = QInputDialog::getText(
        this, tr( "Export Lab Report" ), tr( "Student name:" ), QLineEdit::Normal,
        settings.value( QLatin1String( kLabStudentKey ) ).toString(), &ok );
    if ( !ok )
        return;
    const QString session = QInputDialog::getText(
        this, tr( "Export Lab Report" ), tr( "Lab session (class/cohort):" ), QLineEdit::Normal,
        settings.value( QLatin1String( kLabSessionKey ) ).toString(), &ok );
    if ( !ok )
        return;
    settings.setValue( QLatin1String( kLabStudentKey ), student );
    settings.setValue( QLatin1String( kLabSessionKey ), session );

    sicnu::experiment::LabReportRequest request;
    request.labId = recorder->experimentId();
    request.student = student;
    request.session = session;
    request.operationTrail =
        sicnu::experiment::jsonCppToQJson( logger.toJson() ).toArray();
    request.thumbnails = collectThumbnails( request.labId );
    // Grade seam: D4's LabGradeResult is not merged; the typed
    // "unavailable" status is the honest embedding (never a fake score).
    request.grade = sicnu::experiment::LabGradeEmbedding::unavailable();

    sicnu::experiment::LabReportBuilder builder( *store, nullptr );
    auto document = builder.build( request );
    if ( !document )
    {
        const QString message = document.diagnostics().isEmpty()
                                    ? QStringLiteral( "failed without a diagnostic" )
                                    : document.diagnostics().first().message;
        QMessageBox::warning( this, tr( "Export Lab Report" ),
                              tr( "Failed to build the lab report:\n%1" ).arg( message ) );
        return;
    }

    QString filePath = QFileDialog::getSaveFileName(
        this, tr( "Export Lab Report" ), QStringLiteral( "lab-report" ),
        tr( "Printable HTML report (*.html);;JSON (*.json);;Markdown (*.md)" ) );
    if ( filePath.isEmpty() )
        return;

    // One base path, three format siblings (json/md/html) of the SAME schema.
    const QFileInfo targetInfo( filePath );
    const QString basePath =
        targetInfo.dir().filePath( targetInfo.completeBaseName() );
    auto written =
        sicnu::experiment::writeLabReportFiles( document.value(), basePath );
    if ( !written )
    {
        const QString message = written.diagnostics().isEmpty()
                                    ? QStringLiteral( "failed without a diagnostic" )
                                    : written.diagnostics().first().message;
        QMessageBox::warning( this, tr( "Export Lab Report" ),
                              tr( "Failed to export report:\n%1" ).arg( message ) );
        return;
    }

    statusBar()->showMessage(
        tr( "Lab report exported: %1" ).arg( written.value().join( QStringLiteral( ", " ) ) ),
        5000 );
}
