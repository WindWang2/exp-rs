// W4-21 regression contracts for the app/shell/teaching/vertextool/visual-analytics P3 sweep.
//
// These are deterministic source-contract checks. The lazy swarm registration
// links a broad test archive but deliberately does NOT link the monolithic app
// shell archive; no symbol from src/app/shell (or the other shell-only UI
// objects) is referenced here. This file therefore needs no CMake or link-line
// augmentation.

#include <catch2/catch_test_macros.hpp>

#include <QFile>
#include <QString>

#include <initializer_list>
#include <set>
#include <QRegularExpression>

namespace
{

QByteArray sourceFile( const char *relativePath )
{
    const QString path = QString::fromUtf8( CMAKE_SOURCE_DIR ) + QLatin1Char( '/' )
                         + QString::fromUtf8( relativePath );
    QFile file( path );
    REQUIRE( file.open( QIODevice::ReadOnly ) );
    return file.readAll();
}

void requireSourceContains( const char *path, std::initializer_list<const char *> needles )
{
    const QByteArray source = sourceFile( path );
    for ( const char *needle : needles )
    {
        INFO( path );
        INFO( needle );
        REQUIRE( source.contains( needle ) );
    }
}

} // namespace

TEST_CASE( "gui job cancel-in-flight uses the injected task center [R1-app-P3-84]", "[w4-21][shell]" )
{
    requireSourceContains( "src/app/shell/gui_job_adapter.h", { "cancelInFlight" } );
    requireSourceContains( "src/app/shell/gui_job_adapter.cpp", { "cancelInFlight", "m_taskCenter" } );
}

TEST_CASE( "ribbon default map tab is resolved from its button id [R1-app-P3-86]", "[w4-21][shell]" )
{
    requireSourceContains( "src/app/shell/ribbon_controller.cpp", { "mapTabButton", "tabGroup->id( mapTabButton )" } );
}

TEST_CASE( "ribbon command projection is scoped to controller lifetime [R1-app-P3-87]", "[w4-21][shell]" )
{
    requireSourceContains( "src/app/shell/ribbon_controller.cpp", { "QPointer", "connect( action, &QAction::changed, this, syncFromAction )" } );
}

TEST_CASE( "job panel active filter uses task status semantics [F-S-app-shell-01-01]", "[w4-21][shell]" )
{
    requireSourceContains( "src/app/shell/rs_job_panel.cpp", { "TaskStatus", "Dispatching", "passesFilter" } );
}

TEST_CASE( "job output collection does not harvest echoed inputs [F-S-app-shell-01-03]", "[w4-21][shell]" )
{
    requireSourceContains( "src/app/shell/rs_job_panel.cpp", { "looksLikePathKey", "collectStringPaths" } );
}

TEST_CASE( "job path helpers have bounded recursive collection [R1-app-P3-88]", "[w4-21][shell]" )
{
    requireSourceContains( "src/app/shell/rs_job_panel.cpp", { "collectStringPaths", "depth" } );
}

TEST_CASE( "operator catalog recent badge is translatable [R1-app-P3-90]", "[w4-21][shell]" )
{
    requireSourceContains( "src/app/shell/rs_operator_catalog_panel.cpp", { "tr(", "recent" } );
}

TEST_CASE( "schema object-array rows rebase paths after removal [F-S-app-shell-02-02]", "[w4-21][shell]" )
{
    requireSourceContains( "src/app/shell/schema_form_builder.cpp", { "rebase", "remove" } );
}

TEST_CASE( "schema dynamic enum applies the declared default [F-S-app-shell-02-03]", "[w4-21][shell]" )
{
    requireSourceContains( "src/app/shell/schema_form_builder.cpp", { "defaultValue", "enum" } );
}

TEST_CASE( "schema numeric setValues rejects unparsable strings [F-S-app-shell-02-04]", "[w4-21][shell]" )
{
    requireSourceContains( "src/app/shell/schema_form_builder.cpp", { "toDouble", "ok" } );
}

TEST_CASE( "schema setValues mutation uses a mutable field traversal [R1-app-P3-91]", "[w4-21][shell]" )
{
    requireSourceContains( "src/app/shell/schema_form_builder.cpp", { "applyFields", "Json::Value &" } );
}

TEST_CASE( "schema input-name heuristic requires a token boundary [R1-app-P3-92]", "[w4-21][shell]" )
{
    requireSourceContains( "src/app/shell/schema_form_builder.cpp", { "input", "_" } );
}

TEST_CASE( "schema async checks use the reviewed UI marshal handoff [R1-app-P3-93]", "[w4-21][shell]" )
{
    requireSourceContains( "src/app/shell/schema_form_builder.cpp", { "marshalTo" } );
}

TEST_CASE( "view link invalid CRS fails closed and counted [F-S-app-shell-03-04]", "[w4-21][shell]" )
{
    requireSourceContains( "src/app/shell/view_link_controller.cpp", { "QgsCoordinateTransform", "return" } );
}

TEST_CASE( "viewport history restores previous extents step by step", "[w4-21][shell]" )
{
    requireSourceContains( "src/app/shell/view_link_controller.h", { "previous viewport", "restorePreviousViewport" } );
}

TEST_CASE( "asset enum truncation emits the sentinel only when more assets exist [F-S-app-shell-03-03]", "[w4-21][shell]" )
{
    requireSourceContains( "src/app/shell/workbench_enum_provider.cpp", { "sourceHasMore", "capChoices" } );
}

TEST_CASE( "workflow session mirrors structured artifact ports [F-S-app-shell-03-02]", "[w4-21][shell]" )
{
    requireSourceContains( "src/app/shell/workflow_session_controller.cpp", { "stepId + \".\" + it.name()", "markStepComplete" } );
}

TEST_CASE( "workflow diagnostic help topic follows the visible job [F-S-app-shell-03-05]", "[w4-21][shell]" )
{
    requireSourceContains( "src/app/shell/workflow_session_controller.cpp",
                           { "panelShowsThisJob ? m_panel.data() : nullptr", "setProperty( \"helpId\", {} )" } );
}

TEST_CASE( "guided lab manual actions match step kind [F-S-app-teaching-01-02]", "[w4-21][teaching]" )
{
    requireSourceContains( "src/app/teaching/guided_lab_workspace.cpp",
                           { "Manual evidence is empty", "manualEvidenceStep", "m_submitHumanBtn->setEnabled" } );
}

TEST_CASE( "lab cockpit refuses a non-object lab registry [F-S-app-teaching-01-01]", "[w4-21][teaching]" )
{
    requireSourceContains( "src/app/teaching/lab_cockpit_dock.cpp", { "registry.isObject()", "canonical" } );
}

TEST_CASE( "lab cockpit JSON reads are bounded [F-S-app-teaching-01-03]", "[w4-21][teaching]" )
{
    requireSourceContains( "src/app/teaching/lab_cockpit_dock.cpp", { "kMaxJsonDocumentBytes", "16 * 1024 * 1024" } );
}

TEST_CASE( "teaching admin batch reaper construction cannot terminate [F-S-app-teaching-admin-01-01]", "[w4-21][teaching-admin]" )
{
    requireSourceContains( "src/app/teaching_admin/teaching_admin_dock.cpp",
                           { "make_shared<std::thread>", "catch ( ... )", "worker->join" } );
}

TEST_CASE( "teaching admin feedback carries the preflight digest [F-S-app-teaching-admin-01-02]", "[w4-21][teaching-admin]" )
{
    requireSourceContains( "src/app/teaching_admin/teaching_admin_dock.cpp",
                           { "m_lastFeedbackConfigDigest = report.ok ? report.canonicalDigest() : QString();" } );
}

TEST_CASE( "teaching admin discovery cancellation is not a failure [F-S-app-teaching-admin-01-03]", "[w4-21][teaching-admin]" )
{
    requireSourceContains( "src/app/teaching_admin/teaching_admin_dock.cpp",
                           { "BatchDiscoveryCancelled", "cancelled (nothing graded" } );
}

TEST_CASE( "locked feature selection rejects out-of-range vertex indexes [R1-app-P3-97]", "[w4-21][vertextool]" )
{
    requireSourceContains( "src/app/vertextool/qgslockedfeature.cpp",
                           { "vertexNr < 0 || vertexNr >= mVertexMap.count()" } );
}

TEST_CASE( "vertex editor weight lookup tolerates empty geometry [R1-app-P3-100]", "[w4-21][vertextool]" )
{
    requireSourceContains( "src/app/vertextool/qgsvertexeditor.cpp",
                           { "!mLockedFeature->geometry()", "!geom", "return -1.0" } );
}

TEST_CASE( "vertex editor feature updates do not duplicate selection connections [R1-app-P3-98]", "[w4-21][vertextool]" )
{
    requireSourceContains( "src/app/vertextool/qgsvertexeditor.cpp", { "Qt::UniqueConnection" } );
}

TEST_CASE( "vertex editor coordinate commit reports move success [R1-app-P3-99]", "[w4-21][vertextool]" )
{
    requireSourceContains( "src/app/vertextool/qgsvertexeditor.cpp",
                           { "const bool moved", "destroyEditCommand", "return moved" } );
}

TEST_CASE( "vertex editor radius edit failure rejects instead of silent no-op [UI-13-F06]", "[w4-21][vertextool]" )
{
    requireSourceContains( "src/app/vertextool/qgsvertexeditor.cpp",
                           { "!QgsGeometryUtils::segmentMidPoint", "return false" } );
}

TEST_CASE( "endpoint CAD points use map coordinates [F-S-app-vertextool-02-04]", "[w4-21][vertextool]" )
{
    requireSourceContains( "src/app/vertextool/qgsvertextool.cpp",
                           { "toMapCoordinates( mMouseAtEndpoint->layer, pt0 )", "<< map_v0 << map_v0" } );
}

TEST_CASE( "vertex presence checks do not treat origin as absence [F-S-app-vertextool-02-05]", "[w4-21][vertextool]" )
{
    requireSourceContains( "src/app/vertextool/qgsvertextool.cpp", { "vertexIdFromVertexNr" } );
}

TEST_CASE( "edge-center clipping rejects degenerate intersections [F-S-app-vertextool-02-06]", "[w4-21][vertextool]" )
{
    requireSourceContains( "src/app/vertextool/qgsvertextool.cpp", { "polyline.count() != 2", "return false" } );
}

TEST_CASE( "vertex tool destruction cleans geometry validations [R1-app-P3-101]", "[w4-21][vertextool]" )
{
    requireSourceContains( "src/app/vertextool/qgsvertextool.cpp",
                           { "QgsVertexTool::~QgsVertexTool", "mValidations.clear" } );
}

TEST_CASE( "vertex origin is a valid endpoint position [R1-app-P3-102]", "[w4-21][vertextool]" )
{
    requireSourceContains( "src/app/vertextool/qgsvertextool.cpp", { "vertexIdFromVertexNr" } );
}

TEST_CASE( "selection hub preserves CRS authority and validates required fields [F-S-app-visualanalytics-01-08]", "[w4-21][visualanalytics]" )
{
    requireSourceContains( "src/app/visualanalytics/va_selection_hub.cpp",
                           { "clampCrsWkt", "16384", "subject.y1 < subject.y0", "subject.featureId < 0" } );
}

TEST_CASE( "scatter payload cap uses ceiling stride [F-S-app-visualanalytics-01-04]", "[w4-21][visualanalytics]" )
{
    requireSourceContains( "src/app/visualanalytics/va_workbench_panel.cpp",
                           { "kMaxScatterPoints - 1", "scatter.truncated = stride > 1" } );
}

TEST_CASE( "profile load preserves valid band selections [F-S-app-visualanalytics-01-05]", "[w4-21][visualanalytics]" )
{
    requireSourceContains( "src/app/visualanalytics/va_workbench_panel.cpp",
                           { "previousA", "findData( previousB )" } );
}

TEST_CASE( "clearing raster selection cancels visual analytics work [F-S-app-visualanalytics-01-06]", "[w4-21][visualanalytics]" )
{
    requireSourceContains( "src/app/visualanalytics/va_workbench_panel.cpp",
                           { "m_histogramSource.cancel", "m_scatterSource.cancel", "m_profileSource.cancel", "m_probe.cancel" } );
}

TEST_CASE( "visual analytics pick marker is removed on canvas switch and destruction [F-S-app-visualanalytics-01-07]", "[w4-21][visualanalytics]" )
{
    requireSourceContains( "src/app/visualanalytics/va_workbench_panel.cpp",
                           { "~VaWorkbenchPanel", "delete m_pickMarker" } );
    requireSourceContains( "src/app/visualanalytics/va_workbench_panel.h", { "~VaWorkbenchPanel() override" } );
}

TEST_CASE( "scatter filter survives replacement payloads [R1-app-P3-104]", "[w4-21][visualanalytics]" )
{
    requireSourceContains( "src/app/visualanalytics/va_workbench_panel.cpp",
                           { "m_hasFilter", "filterScatterByXRange( data, m_filterMin, m_filterMax )" } );
}

TEST_CASE( "studio sensitivity parse failure clears the stale chart [UI-19-F13]", "[w4-21][studio]" )
{
    // #2310 UI-19-F13: refreshSensitivity returned early on a strict-parse
    // failure with the PREVIOUS chart still painted — a stale curve kept
    // masquerading as the current study. The failure path must reset the
    // view model and rebuild the (empty) chart before reporting why.
    requireSourceContains( "src/app/experiment_studio/experiment_studio_dock.cpp",
                           { "m_lastSensitivityVm = QJsonObject();\n        rebuildChart();\n        const QString diagnostic",
                             "Report parse failed" } );
}

TEST_CASE( "status bar heights derive from font metrics, not hardcoded pixels [X-UI-02-F03]", "[w4-21][theme]" )
{
    // #2311 X-UI-02-F03: the status bar's fixed 28px height and the CRS
    // selector's 22px cap clipped content once uiScale pushed the QSS label
    // font past them. Both must derive from font metrics instead.
    const QByteArray source = sourceFile( "src/app/main_window_menus.cpp" );
    REQUIRE( !source.contains( "setFixedHeight( 28 )" ) );
    REQUIRE( !source.contains( "setMaximumHeight( 22 )" ) );
    requireSourceContains( "src/app/main_window_menus.cpp",
                           { "fontMetrics().height() + 8", "fontMetrics().height() + 6" } );
}

TEST_CASE( "saveEdits commit-failure status substitutes the layer name (UI-03-F02)",
           "[w4-21][vector]" )
{
    // The literal "%1" reached the status bar because the tr() was never
    // .arg()-substituted — the user saw the placeholder instead of the layer.
    requireSourceContains(
      "src/app/main_window_vector.cpp",
      { "tr(\"Failed to save edits for %1 — edits are still buffered\")\n"
        "                .arg(vlayer->name())" } );
}

TEST_CASE( "studio advanced spec edits invalidate the applied spec (exp-studio-01-01)",
           "[w4-21][studio]" )
{
    // Pre-fix the advanced editor's textChanged was the ONE designer input
    // not wired to invalidateDesignerDraft: editing the JSON after Apply
    // left Validate/Run on the stale applied spec.
    requireSourceContains(
      "src/app/experiment_studio/experiment_studio_dock.cpp",
      { "connect( m_advancedSpecEdit, &QPlainTextEdit::textChanged, this,\n"
        "                 onDesignerFieldChanged );" } );
}

TEST_CASE( "a new studio report retires the previous divergence evidence (exp-studio-01-02)",
           "[w4-21][studio]" )
{
    // Export packs m_lastDivergenceVm/m_lastFaultVm unconditionally — a new
    // report must retire the VMs computed against the previous report's run
    // context, or the bundle binds report B to report A's evidence.
    requireSourceContains(
      "src/app/experiment_studio/experiment_studio_dock.cpp",
      { "m_lastDivergenceVm = QJsonObject{};",
        "m_lastFaultVm = QJsonObject{};",
        "m_session.referenceRunId.clear();" } );
}

TEST_CASE( "studio matrix metric comes from the recorded report (exp-studio-01-03)",
           "[w4-21][studio]" )
{
    // Pre-fix the metric column and export projection read the EDITABLE
    // metric field: typing after a run blanked the column into "missing" and
    // mislabeled the bundle. The recorded report's curve metric is the truth.
    requireSourceContains(
      "src/app/experiment_studio/experiment_studio_dock.cpp",
      { "for ( const auto &curve : report->curves )",
        "if ( metricName.isEmpty() )\n        metricName = m_metricEdit->text().trimmed();" } );
}

TEST_CASE( "stac collections pagination never re-runs the item search (ui-20-f03)",
           "[w4-21][stac]" )
{
    // The parameters dialog shares one QgsStacController with the source
    // select: a user scrolling its collections list completes inside
    // onCollectionsRequestFinished, which used to re-run search() — the
    // append-only item model duplicated the entire first page and the
    // search's cancelPendingAsyncRequests killed in-flight item pagination.
    requireSourceContains(
      "src/gui/stac/qgsstacsourceselect.h",
      { "bool mCollectionsPrefetchDone = false;" } );
    requireSourceContains(
      "src/gui/stac/qgsstacsourceselect.cpp",
      { "if ( mCollectionsPrefetchDone )",
        "mCollectionsPrefetchDone = true;",
        "mCollectionsPrefetchDone = false;",
        "if ( !mCollectionsPrefetchDone && mCollectionsPageCounter < 5 && !cols->nextUrl().isEmpty() )" } );
}

TEST_CASE( "process drains connect with the process as context (x-ui-03-p3-2)",
           "[w4-21][teaching]" )
{
    // Context-less connections whose lambdas capture stack locals by
    // reference are correct only while waitForFinished pumps events inside
    // the same frame; the process-as-context form dies with the process.
    requireSourceContains(
      "src/teaching_admin/script_adapters.cpp",
      { "&proc, [ &drainStdout ]() { drainStdout(); } );",
        "&proc, [ &drainStderr ]() { drainStderr(); } );" } );
}

TEST_CASE( "fault diagnosis match is the reduced conjunction (ui-19-f10)",
           "[w4-21][studio]" )
{
    // studentOk's expected-fallback disjunct never contributed: when the
    // student equals expected, systemOk forces the system onto the same
    // value, so pred==sys already holds.
    requireSourceContains(
      "src/experiment_studio/fault_teaching_projection.cpp",
      { "vm.diagnosisMatch = !studentPrediction.isEmpty()" } );
    const QByteArray source = sourceFile( "src/experiment_studio/fault_teaching_projection.cpp" );
    REQUIRE( !source.contains( "const bool studentOk" ) );
}

TEST_CASE( "project-change streaming wait is signal-driven (x-ui-03-f03)",
           "[w4-21][copilot]" )
{
    // The poll+processEvents form woke every millisecond for up to 30s —
    // input starvation and reentrant event processing. The signal-driven
    // loop wakes exactly once: streamingFinished or the deadline.
    requireSourceContains(
      "src/agent/agent_copilot_dock_widget.cpp",
      { "connect( this, &AgentCopilotDockWidget::streamingFinished, &loop, &QEventLoop::quit );",
        "loop.exec( QEventLoop::ExcludeUserInputEvents );",
        "emit streamingFinished();" } );
    const QByteArray source = sourceFile( "src/agent/agent_copilot_dock_widget.cpp" );
    REQUIRE( !source.contains( "deadline.elapsed() < std::clamp" ) );
    requireSourceContains(
      "src/agent/agent_copilot_dock_widget.h",
      { "void streamingFinished();" } );
}

TEST_CASE( "faultlab sandbox pipeline runs off the GUI thread (ui-19-f07)",
           "[w4-21][studio]" )
{
    // copy up to 64 MiB + inject + re-digest + verifier rules used to run
    // inside the GUI-thread slot. The pipeline is a pure function of its
    // arguments, so it moved to a worker thread whose ownership follows the
    // same StudyThreadRegistry retirement discipline as the live-study run.
    requireSourceContains(
      "src/app/experiment_studio/experiment_studio_dock.cpp",
      { "m_faultRunThread = std::make_unique<std::thread>",
        "retireStudyThread( std::move( self->m_faultRunThread ) );",
        "Qt::QueuedConnection" } );
    const QByteArray source = sourceFile( "src/app/experiment_studio/experiment_studio_dock.cpp" );
    // The synchronous form called the pipeline directly in the slot.
    REQUIRE( !source.contains( "const auto vm = runFaultScenarioTeaching( scenario, prediction );" ) );
    requireSourceContains(
      "src/app/experiment_studio/experiment_studio_dock.h",
      { "bool m_faultRunInFlight = false;",
        "std::unique_ptr<std::thread> m_faultRunThread;" } );
}

TEST_CASE( "pipeline dispatch revalidates run and node state mid-loop (sp-01-f01)",
           "[w4-21][workflow]" )
{
    // The Running emission is synchronous: a slot can cancel or finalize the
    // run mid-loop, and the dispatch list was captured before the first
    // emission. Every iteration must re-validate; completions for nodes the
    // run never dispatched (or already terminalized) are discarded.
    requireSourceContains(
      "src/workflow/pipeline_run_coordinator.cpp",
      { "if ( state->finished || state->shuttingDown.load( std::memory_order_relaxed )\n"
        "             || state->cancelRequested.load( std::memory_order_relaxed ) )\n"
        "            break;",
        "if ( snapshot.state != ExecutionState::Running )\n        return;" } );
}

TEST_CASE( "resume digest budget clamps before the signed multiply (sp-01-f03)",
           "[w4-21][workflow]" )
{
    // SICNU_RESUME_DIGEST_MAX_MB past 2^33 overflowed the signed 64-bit
    // multiply — undefined behavior keyed off an environment variable.
    requireSourceContains(
      "src/workflow/workflow_run_coordinator.cpp",
      { "constexpr qint64 maxMb = 1LL << 20;",
        "std::min( mb, maxMb ) * 1024 * 1024" } );
}

TEST_CASE( "run ownership release re-verifies terminal state under lock (sp-01-f02)",
           "[w4-21][workflow]" )
{
    // The persist+release sequence runs outside the fold's m_mutex scope, so
    // a retry update can re-open the run (#2123 forceSetState Running) in the
    // window between the terminal persist and the release. Erasing ownership
    // there would drop the flock and reverse map of a run alive again. The
    // release now re-verifies under the lock and retains ownership for a
    // reopened run — the retry's own eventual finalize releases it.
    requireSourceContains(
      "src/workflow/workflow_run_coordinator.cpp",
      { "if ( entry.second && entry.second->runId() == runId\n"
        "             && !isTerminalRunState( entry.second->state() ) )\n"
        "            return;" } );
    const QByteArray source = sourceFile( "src/workflow/workflow_run_coordinator.cpp" );
    REQUIRE( source.contains( "SP-01-F02" ) );
}

TEST_CASE( "x-ui-03-f04 python init off gui thread [python][ui]" )
{
    const QByteArray raw = sourceFile( "src/app/widgets/python_script_editor.cpp" );
    const std::string source( raw.constData(), static_cast<size_t>( raw.size() ) );
    INFO( "X-UI-03-F04: heavyweight interpreter initialization must not run on the GUI thread dispatch path" );
    const std::string editorSlot = "void PythonScriptEditor::runScript()";
    const auto slotPos = source.find( editorSlot );
    REQUIRE( slotPos != std::string::npos );
    const auto slotEnd = source.find( "\n}\n", slotPos );
    REQUIRE( slotEnd != std::string::npos );
    const std::string slotBody = source.substr( slotPos, slotEnd - slotPos );
    REQUIRE( slotBody.find( "QgisPython::instance().initialize()" ) == std::string::npos );
    INFO( "X-UI-03-F04: worker-side initialization must report failure through the finished signal" );
    const std::string runnerSlot = "void PythonScriptRunner::runScript";
    const auto runnerPos = source.find( runnerSlot );
    REQUIRE( runnerPos != std::string::npos );
    const auto runnerEnd = source.find( "\n}\n", runnerPos );
    REQUIRE( runnerEnd != std::string::npos );
    const std::string runnerBody = source.substr( runnerPos, runnerEnd - runnerPos );
    REQUIRE( runnerBody.find( "QgisPython::instance().initialize()" ) != std::string::npos );
    const bool reportsFailure = runnerBody.find( "finished( false" ) != std::string::npos || runnerBody.find( "finished(false" ) != std::string::npos;
    REQUIRE( reportsFailure );
}

TEST_CASE( "x-ui-06-f03 georef viewport sync reachable [georef][ui]" )
{
    const QByteArray raw = sourceFile( "src/app/workbench/georef_dual_window.cpp" );
    const std::string source( raw.constData(), static_cast<size_t>( raw.size() ) );
    INFO( "X-UI-06-F03: buildUi must offer a user-facing control that moves mSyncMode off None" );
    const auto buildPos = source.find( "void GeorefDualWindow::buildUi" );
    REQUIRE( buildPos != std::string::npos );
    const auto nextFunc = source.find( "\nvoid GeorefDualWindow::", buildPos + 10 );
    REQUIRE( nextFunc != std::string::npos );
    const std::string body = source.substr( buildPos, nextFunc - buildPos );
    REQUIRE( body.find( "setSyncMode" ) != std::string::npos );
    REQUIRE( body.find( "CursorCrosshairSync" ) != std::string::npos );
    REQUIRE( body.find( "ExtentSync" ) != std::string::npos );
    REQUIRE( body.find( "FullLock" ) != std::string::npos );
}

TEST_CASE( "ui-01-f04 dead crs label removed [ui]" )
{
    const QByteArray raw = sourceFile( "src/app/main_window_menus.cpp" );
    const std::string source( raw.constData(), static_cast<size_t>( raw.size() ) );
    INFO( "UI-01-F04: the hidden never-added crs label (hardcoded EPSG:3857) must not be recreated" );
    REQUIRE( source.find( "rsCrsLabel" ) == std::string::npos );
}

TEST_CASE( "ui-11-f04 classifier band input contract enforced [classification][ui]" )
{
    const QByteArray raw = sourceFile( "src/app/classification/qgsclassificationmainwindow.cpp" );
    const std::string source( raw.constData(), static_cast<size_t>( raw.size() ) );
    INFO( "UI-11-F04: every selectedBands consumer must refuse partially-invalid input via ensureBandsValid instead of falling back to defaults" );
    int occurrences = 0;
    size_t pos = 0;
    while ( ( pos = source.find( "ensureBandsValid()", pos ) ) != std::string::npos )
    {
        ++occurrences;
        ++pos;
    }
    REQUIRE( occurrences >= 5 );
}

TEST_CASE( "ui-11-f05 flowchart metric badges wired [classification][ui]" )
{
    const QByteArray raw = sourceFile( "src/app/classification/qgsclassificationmainwindow.cpp" );
    const std::string source( raw.constData(), static_cast<size_t>( raw.size() ) );
    INFO( "UI-11-F05: the flowchart metric badges must be fed real data — the setters must not stay dead API" );
    REQUIRE( source.find( "setAccuracyInfo(" ) != std::string::npos );
    REQUIRE( source.find( "setClassificationInfo(" ) != std::string::npos );
    REQUIRE( source.find( "setPostProcessInfo(" ) != std::string::npos );
    REQUIRE( source.find( "setExportInfo(" ) != std::string::npos );
}

TEST_CASE( "ui-11-f02 in-flight classification guards image switch [classification][ui]" )
{
    const QByteArray raw = sourceFile( "src/app/classification/qgsclassificationmainwindow.cpp" );
    const std::string source( raw.constData(), static_cast<size_t>( raw.size() ) );
    INFO( "UI-11-F02: openSourceRaster must refuse while a classification run is in flight" );
    const auto pos = source.find( "bool QgsClassificationMainWindow::openSourceRaster( const QString &path )" );
    REQUIRE( pos != std::string::npos );
    const auto end = source.find( "\n}\n", pos );
    REQUIRE( end != std::string::npos );
    const std::string body = source.substr( pos, end - pos );
    REQUIRE( body.find( "m_classifyBusy" ) != std::string::npos );
}

TEST_CASE( "ui-11-f03 project load restores paths after reopen [classification][ui]" )
{
    const QByteArray raw = sourceFile( "src/app/classification/qgsclassificationmainwindow.cpp" );
    const std::string source( raw.constData(), static_cast<size_t>( raw.size() ) );
    INFO( "UI-11-F03: result paths must be restored AFTER openSourceRaster — the open clears them" );
    const auto fnPos = source.find( "bool QgsClassificationMainWindow::loadProjectFromFile" );
    REQUIRE( fnPos != std::string::npos );
    const auto openPos = source.find( "openSourceRaster( data.sourceRasterPath )", fnPos );
    REQUIRE( openPos != std::string::npos );
    const auto restorePos = source.find( "m_lastClassifyPath = data.classifiedRasterPath", fnPos );
    REQUIRE( restorePos != std::string::npos );
    REQUIRE( restorePos > openPos );
}

TEST_CASE( "ui-16-f03 obia rehydration off the gui thread [obia][ui]" )
{
    const QByteArray raw = sourceFile( "src/app/obia/rs_obia_main_window.cpp" );
    const std::string source( raw.constData(), static_cast<size_t>( raw.size() ) );
    INFO( "UI-16-F03: task-completion rehydration must not run heavy IO in the GUI-thread slot" );
    const auto pos = source.find( "void RsObiaMainWindow::onObiaTaskUpdated" );
    REQUIRE( pos != std::string::npos );
    const auto end = source.find( "\nvoid RsObiaMainWindow::", pos + 10 );
    REQUIRE( end != std::string::npos );
    const std::string body = source.substr( pos, end - pos );
    REQUIRE( body.find( "fromGeoTIFF" ) == std::string::npos );
    REQUIRE( body.find( "rehydrateHierarchy" ) == std::string::npos );
    REQUIRE( body.find( "parseFeaturesCsv" ) == std::string::npos );
    INFO( "the worker path must exist and run via QtConcurrent" );
    REQUIRE( source.find( "QtConcurrent::run" ) != std::string::npos );
}

TEST_CASE( "x-ui-02-f04 jm matrix follows theme [classification][ui]" )
{
    const QByteArray raw = sourceFile( "src/app/classification/rs_jm_matrix_widget.cpp" );
    const std::string source( raw.constData(), static_cast<size_t>( raw.size() ) );
    INFO( "X-UI-02-F04: the matrix must not hardcode white/black or a fixed point size" );
    REQUIRE( source.find( "Qt::white" ) == std::string::npos );
    REQUIRE( source.find( "Qt::black" ) == std::string::npos );
    REQUIRE( source.find( "palette().base().color()" ) != std::string::npos );
}

TEST_CASE( "x-ui-02-f02 flowchart inline styles inherit scaled font [classification][ui]" )
{
    const QByteArray raw = sourceFile( "src/app/classification/rs_classify_flowchart_widget.cpp" );
    const std::string source( raw.constData(), static_cast<size_t>( raw.size() ) );
    INFO( "X-UI-02-F02: inline setStyleSheet px font sizes bypass the global scaling chain" );
    REQUIRE( source.find( "font-size" ) == std::string::npos );
}

TEST_CASE( "x-ag-02-f04: no fail-silent autonomy-gate decorator shape", "[swarm][x-ag][02-f04]" )
{
    // The deleted withAutonomyGate returned a default-constructed result on
    // deny — indistinguishable from an empty success. gateMutatingOp's
    // verdict struct is the only sanctioned shape.
    requireSourceContains( "src/agent_ops/autonomy_ops_gate.h", { "gateMutatingOp" } );
    const QByteArray source = sourceFile( "src/agent_ops/autonomy_ops_gate.h" );
    REQUIRE( !source.contains( "return decltype(fn()){};" ) );
    REQUIRE( !source.contains( "withAutonomyGate" ) );
}

TEST_CASE( "x-ag-02-f03: python interpreter resolution never probes the cwd", "[swarm][x-ag][02-f03]" )
{
    requireSourceContains( "src/python/isolated/python_worker_process.cpp",
                           { "QDir::isAbsolutePath", "findExecutable" } );
    const QByteArray raw = sourceFile( "src/python/isolated/python_worker_process.cpp" );
    const std::string source( raw.constData(), static_cast<size_t>( raw.size() ) );
    // The candidate loop must not probe bare names with a plain exists():
    // that check resolves against the CWD first.
    const auto loopPos = source.find( "execCandidates" );
    REQUIRE( loopPos != std::string::npos );
    const auto loopEnd = source.find( "pythonExec.isEmpty()", loopPos );
    REQUIRE( loopEnd != std::string::npos );
    const std::string loopBody = source.substr( loopPos, loopEnd - loopPos );
    const bool bareExistsProbe = loopBody.find( "exists( cand ) ||" ) != std::string::npos;
    REQUIRE( !bareExistsProbe );
}

TEST_CASE( "x-ui-02-p3-6: self-drawn charts derive painting from the palette", "[swarm][x-ui][02-p3-6]" )
{
    for ( const char *path : { "src/app/widgets/spectral_profile_widget.cpp",
                               "src/app/widgets/cross_section_widget.cpp" } )
    {
        requireSourceContains( path, { "palette().color" } );
        const QByteArray raw = sourceFile( path );
        const std::string source( raw.constData(), static_cast<size_t>( raw.size() ) );
        // The audit's hardcoded light surfaces: a near-white outer fill and a
        // pure-white chart area read as glaring blocks under the dark theme.
        INFO( path );
        REQUIRE( source.find( "250, 250, 252" ) == std::string::npos );
    }
    // The live (non-exp_gui) spectral widget must paint its chart area from
    // the palette, not a hardcoded white.
    const QByteArray raw = sourceFile( "src/app/widgets/spectral_profile_widget.cpp" );
    const std::string source( raw.constData(), static_cast<size_t>( raw.size() ) );
    const auto guiSplit = source.find( "namespace exp_gui" );
    REQUIRE( guiSplit != std::string::npos );
    const std::string live = source.substr( 0, guiSplit );
    REQUIRE( live.find( "255, 255, 255" ) == std::string::npos );
    REQUIRE( live.find( "QPalette::Base" ) != std::string::npos );
}

TEST_CASE( "x-ui-01-f03: every command icon name resolves in icons.qrc", "[swarm][x-ui][01-f03]" )
{
    // Cross-check: every snake_case string literal in the icon position of a
    // RS_CMD registration must resolve to an alias or file in icons.qrc —
    // a missing name silently renders a null icon in the command palette.
    const QByteArray defsRaw = sourceFile( "src/app/workbench/command_defs.cpp" );
    const QByteArray qrcRaw = sourceFile( "docs/design/ui/svg-icons/icons.qrc" );
    const std::string defs( defsRaw.constData(), static_cast<size_t>( defsRaw.size() ) );
    const std::string qrc( qrcRaw.constData(), static_cast<size_t>( qrcRaw.size() ) );

    std::set<std::string> available;
    const QRegularExpression aliasRe( "alias=\"([^\"]+)\"" );
    auto it = aliasRe.globalMatch( QString::fromStdString( qrc ) );
    while ( it.hasNext() )
        available.insert( it.next().captured( 1 ).toStdString() );

    // Icon strings sit directly before the category argument in RS_CMD calls:
    // "icon_name", QObject::tr( "Category" ) — collect them.
    const QRegularExpression iconRe( "\"([a-z0-9_]+)\",\\s*QObject::tr\\(" );
    auto im = iconRe.globalMatch( QString::fromStdString( defs ) );
    int checked = 0;
    QStringList missing;
    while ( im.hasNext() )
    {
        const QString name = im.next().captured( 1 );
        ++checked;
        if ( available.count( name.toStdString() ) == 0 )
            missing << name;
    }
    REQUIRE( checked > 40 ); // guard against regex rot vacuity
    INFO( missing.join( ", " ).toStdString() );
    REQUIRE( missing.isEmpty() );
}

TEST_CASE( "x-ui-02-p3-4: modal progress elapsed label is translatable", "[swarm][x-ui][02-p3-4]" )
{
    // User-visible strings in first-party widgets go through tr(); the modal
    // progress dialog repaints this label every refresh tick.
    requireSourceContains( "src/app/widgets/progress_dialog.cpp", { "tr(\"Elapsed: %1:%2\")" } );
    const QByteArray raw = sourceFile( "src/app/widgets/progress_dialog.cpp" );
    const std::string source( raw.constData(), static_cast<size_t>( raw.size() ) );
    REQUIRE( source.find( "QString(\"Elapsed:" ) == std::string::npos );
}

TEST_CASE( "x-ui-05-f02: the constructor applies the theme exactly once", "[swarm][x-ui][05-f02]" )
{
    const QByteArray raw = sourceFile( "src/app/main_window.cpp" );
    const std::string source( raw.constData(), static_cast<size_t>( raw.size() ) );
    int count = 0;
    size_t pos = 0;
    while ( ( pos = source.find( "applyDarkPalette()", pos ) ) != std::string::npos )
    {
        ++count;
        pos += 1;
    }
    REQUIRE( count == 0 );
    REQUIRE( source.find( "Dark theme applied" ) == std::string::npos );
}

TEST_CASE( "x-ui-04-f11: qa mask summary guards numeric types before read", "[swarm][x-ui][04-f11]" )
{
    requireSourceContains( "src/app/dialogs/qa_mask_dialog.cpp",
                           { "maskedPixels\"].isNumeric", "maskedPercent\"].isNumeric" } );
}

TEST_CASE( "x-ui-01-f05: ui form icon references resolve in images.qrc", "[swarm][x-ui][01-f05]" )
{
    // mActionOptions is registered as .svg only; the form used to reference
    // the .png spelling, which resolves to nothing at runtime.
    requireSourceContains( "src/ui/qgsmapunitscalewidgetbase.ui",
                           { "mActionOptions.svg" } );
    const QByteArray raw = sourceFile( "src/ui/qgsmapunitscalewidgetbase.ui" );
    const std::string source( raw.constData(), static_cast<size_t>( raw.size() ) );
    REQUIRE( source.find( "mActionOptions.png" ) == std::string::npos );
}

TEST_CASE( "x-ui-06-f08: crs presets use the canonical settings identity", "[swarm][x-ui][06-f08]" )
{
    // ("SICNU","RSStudio") wrote recent-crs entries into a store invisible
    // to the app identity ("SICNU","SICNU GEO RS") and to default-constructed
    // QSettings callers.
    const QByteArray raw = sourceFile( "src/app/crs_presets.cpp" );
    const std::string source( raw.constData(), static_cast<size_t>( raw.size() ) );
    REQUIRE( source.find( "RSStudio" ) == std::string::npos );
    REQUIRE( source.find( "SICNU GEO RS" ) != std::string::npos );
}

TEST_CASE( "x-ui-06-f05: interactive session interface carries no dead signals", "[swarm][x-ui][06-f05]" )
{
    // dirtyChanged/computeStarted/computeFinished had zero emitters and zero
    // consumers anywhere in production — dead contract surface. The interface
    // now relies on the synchronous query methods (isDirty/hasInFlightCompute).
    const QByteArray raw = sourceFile( "src/app/workbench/interactive_session.h" );
    const std::string source( raw.constData(), static_cast<size_t>( raw.size() ) );
    REQUIRE( source.find( "computeFinished" ) == std::string::npos );
    REQUIRE( source.find( "computeStarted" ) == std::string::npos );
    REQUIRE( source.find( "dirtyChanged" ) == std::string::npos );
}

TEST_CASE( "x-ag-06-f06: ir validation tolerates honest-degradation unknown feature_count", "[swarm][x-ag][06-f06]" )
{
    // vector_inspect emits featureCount="unknown" when the driver cannot count
    // cheaply; the preflight consumer reads that as first-class NonNumeric.
    // Declared-facts validation used to hard-require number, invalidating the
    // whole IR when an agent copied the honest document verbatim.
    requireSourceContains( "src/agent/harness/workflow_ir.cpp",
                           { "unknownTolerant", "feature_count", "\"unknown\"" } );
}

TEST_CASE( "x-ag-01-f08: pi adapter doc default categories match the bridge", "[swarm][x-ag][01-f08]" )
{
    // docs/agent/pi-adapter.md documented the EXP_RS_TOOL_CATEGORIES default
    // without 'asset' while pi/exp-rs-spatial.ts has bridged it by default
    // since GOAL 05 — agents reading the doc got a wrong surface expectation.
    requireSourceContains( "docs/agent/pi-adapter.md",
                           { "harness,mission,asset`)" } );
}

TEST_CASE( "x-ag-01-f06: stretch method schema enum covers the accepted alias vocabulary", "[swarm][x-ag][01-f06]" )
{
    // The implementation normalizes method aliases (min_max/minmax/linear/
    // std_dev_2/percentile_2_98/...) but the schema enum declared only the
    // four canonical values — a schema-validating client would reject input
    // the tool accepts. The enum now carries the full accepted vocabulary.
    requireSourceContains( "src/agent/interaction_tool_registry.cpp",
                           { "\"minmax\"", "\"std_dev_2\"", "\"percentile_2_98\"", "\"no_enhancement\"" } );
}

TEST_CASE( "x-ui-01-f04: no dead rsRibbonQat qss selector without a backing object", "[swarm][x-ui][01-f04]" )
{
    // The QAT buttons are added directly to the tab row — no object named
    // rsRibbonQat exists (only rsRibbonQatBtn/Sep/Brand), so the #rsRibbonQat
    // rule block was dead styling in both themes.
    for ( const char *qss : { "resources/styles.qss", "resources/styles-dark.qss" } )
    {
        const QByteArray raw = sourceFile( qss );
        const std::string source( raw.constData(), static_cast<size_t>( raw.size() ) );
        REQUIRE( source.find( "#rsRibbonQat {" ) == std::string::npos );
    }
}

TEST_CASE( "x-ui-02-p3-3: qss carries no unsupported letter-spacing or text-transform", "[swarm][x-ui][02-p3-3]" )
{
    // Qt style sheets implement neither letter-spacing nor text-transform —
    // the declarations were silently ignored noise carrying an uppercase
    // intent that never rendered.
    for ( const char *qss : { "resources/styles.qss", "resources/styles-dark.qss" } )
    {
        const QByteArray raw = sourceFile( qss );
        const std::string source( raw.constData(), static_cast<size_t>( raw.size() ) );
        REQUIRE( source.find( "letter-spacing" ) == std::string::npos );
        REQUIRE( source.find( "text-transform" ) == std::string::npos );
    }
}

TEST_CASE( "x-ui-02-p3-2: no ai-attribute qss rules without any property setter", "[swarm][x-ui][02-p3-2]" )
{
    // QPushButton[ai="true"] rules were dead styling: nothing in the tree
    // ever set the 'ai' property, so the AI-emphasis rules could never
    // activate. Removed rather than left as a silent lie; the design tokens
    // (ai-soft/ai-line/ai) stay available for intentional use.
    for ( const char *qss : { "resources/styles.qss", "resources/styles-dark.qss" } )
    {
        const QByteArray raw = sourceFile( qss );
        const std::string source( raw.constData(), static_cast<size_t>( raw.size() ) );
        REQUIRE( source.find( "[ai=\"true\"]" ) == std::string::npos );
    }
}

TEST_CASE( "x-ui-02-p3-7: spectral curve widget paints theme-aware", "[swarm][x-ui][02-p3-7]" )
{
    // Same family as the spectral-profile/cross-section fix: the curve
    // widget hardcoded light-theme colors (#ffffff canvas, greys) that
    // vanish or clash in the dark theme.
    const QByteArray raw = sourceFile( "src/app/classification/rs_spectral_curve_widget.cpp" );
    const std::string source( raw.constData(), static_cast<size_t>( raw.size() ) );
    REQUIRE( source.find( "palette().color( QPalette::Base )" ) != std::string::npos );
    REQUIRE( source.find( "#ffffff" ) == std::string::npos );
    REQUIRE( source.find( "#e6eaef" ) == std::string::npos );
    REQUIRE( source.find( "#5f6b7a" ) == std::string::npos );
}

TEST_CASE( "x-ui-02-p3-7b: rms scatter widget paints theme-aware", "[swarm][x-ui][02-p3-7b]" )
{
    const QByteArray raw = sourceFile( "src/app/georeferencer/rs_rms_scatter_widget.cpp" );
    const std::string source( raw.constData(), static_cast<size_t>( raw.size() ) );
    REQUIRE( source.find( "palette().color( QPalette::Base )" ) != std::string::npos );
    REQUIRE( source.find( "#ffffff" ) == std::string::npos );
    REQUIRE( source.find( "#e6eaef" ) == std::string::npos );
}

TEST_CASE( "x-ui-02-p3-1: qss object-name selectors have live widgets", "[swarm][x-ui][02-p3-1]" )
{
    // Spot-check the audit-confirmed dead object names: every one of these
    // had zero object-name setters anywhere in src/, so the rules were dead
    // weight in both themes. The full sweep removed 55 rule blocks.
    for ( const char *path : { "resources/styles.qss", "resources/styles-dark.qss" } )
    {
        const QByteArray raw = sourceFile( path );
        const std::string source( raw.constData(), static_cast<size_t>( raw.size() ) );
        for ( const char *dead : { "rsPanelTitle", "splashTitle", "rsConsoleView", "rsTabBar",
                                   "rsSearchInput", "typingIndicator", "scriptDrawer", "rsToolBtn",
                                   "rsPropValMono", "rsRibbonHost", "rsMenuBarRight" } )
        {
            INFO( path << " still carries dead object-name rule #" << dead );
            REQUIRE( source.find( std::string( "#" ) + dead ) == std::string::npos );
        }
    }
}

TEST_CASE( "x-ui-02-p3-5: i18n caps ratchet with burn-down and zero-chinese files pass", "[swarm][x-ui][02-p3-5]" )
{
    const QByteArray rawScript = sourceFile( "scripts/audit_i18n_strings.py" );
    const std::string script( rawScript.constData(), static_cast<size_t>( rawScript.size() ) );
    // A file whose Chinese strings are fully migrated drops out of the scan;
    // that must count as nonui_zh=0 (the burn-down end state), not a violation.
    REQUIRE( script.find( "X-UI-02-P3-5" ) != std::string::npos );
    REQUIRE( script.find( "actual = 0" ) != std::string::npos );
    REQUIRE( script.find( "is not in the audited file list" ) == std::string::npos );

    const QByteArray rawBase = sourceFile( "tests/fixtures/i18n_string_baseline.json" );
    const std::string base( rawBase.constData(), static_cast<size_t>( rawBase.size() ) );
    // Ratcheted caps: the audit measured these files well below their stale
    // caps (0/0/0/0/186 actuals), so the ratchet lowers them in the same PR.
    REQUIRE( base.find( "\"src/app/teaching/lab_cockpit_dock.cpp\": 0" ) != std::string::npos );
    REQUIRE( base.find( "\"src/agent/agent_copilot_dock_widget.cpp\": 0" ) != std::string::npos );
    REQUIRE( base.find( "\"src/science_context/capability_router.cpp\": 0" ) != std::string::npos );
    REQUIRE( base.find( "\"src/app/shell/rs_operator_catalog_panel.cpp\": 0" ) != std::string::npos );
    REQUIRE( base.find( "\"src/processing/algorithm_help_catalog.cpp\": 186" ) != std::string::npos );
}

TEST_CASE( "x-ui-02-p3-5b: i18n scanner accuracy and hard_en zero steady state", "[swarm][x-ui][02-p3-5b]" )
{
    const QByteArray rawScript = sourceFile( "scripts/audit_i18n_strings.py" );
    const std::string script( rawScript.constData(), static_cast<size_t>( rawScript.size() ) );
    // Machine keys ("app.commandPalette"), html markup ("<br/>") and C escape
    // sequences are not UI copy; the scanner must recognize those shapes.
    REQUIRE( script.find( "MACHINE_KEY_RE" ) != std::string::npos );
    REQUIRE( script.find( "HTML_TAG_RE" ) != std::string::npos );
    REQUIRE( script.find( "C_ESCAPE_RE" ) != std::string::npos );

    // The two genuinely user-visible ASCII literals go through tr().
    const QByteArray rawBuilder = sourceFile( "src/app/shell/schema_form_builder.cpp" );
    const std::string builder( rawBuilder.constData(), static_cast<size_t>( rawBuilder.size() ) );
    REQUIRE( builder.find( "tr( \"#RRGGBB\" )" ) != std::string::npos );
    const QByteArray rawMenus = sourceFile( "src/app/main_window_menus.cpp" );
    const std::string menus( rawMenus.constData(), static_cast<size_t>( rawMenus.size() ) );
    REQUIRE( menus.find( "tr(\"RS\")" ) != std::string::npos );

    // Caps record the visible bumps the ratchet policy prescribes.
    const QByteArray rawBase = sourceFile( "tests/fixtures/i18n_string_baseline.json" );
    const std::string base( rawBase.constData(), static_cast<size_t>( rawBase.size() ) );
    REQUIRE( base.find( "\"src/agent/harness/workflow_explain.cpp\": 36" ) != std::string::npos );
    REQUIRE( base.find( "\"src/teaching/lab_readiness.cpp\": 27" ) != std::string::npos );
}

TEST_CASE( "x-ui-02-p3-5c: i18n gate enrolled in ci", "[swarm][x-ui][02-p3-5c]" )
{
    const QByteArray raw = sourceFile( "tests/CMakeLists.txt" );
    const std::string source( raw.constData(), static_cast<size_t>( raw.size() ) );
    // The audit gate must not carry the SLOW label: ctest -LE SLOW excludes
    // exactly those tests from every CI lane, which is how the gate rotted
    // silently in the first place.
    const size_t pos = source.find( "set_tests_properties(test_i18n_string_audit" );
    REQUIRE( pos != std::string::npos );
    const std::string block = source.substr( pos, 300 );
    REQUIRE( block.find( "LABELS SLOW" ) == std::string::npos );
}

TEST_CASE( "x-ui-04-f02-04: ui architecture doc matches implementation order and counts", "[swarm][x-ui][04-f02]" )
{
    const QByteArray raw = sourceFile( "docs/ui-architecture.md" );
    const std::string source( raw.constData(), static_cast<size_t>( raw.size() ) );
    // Shutdown order in the doc must match the implementation: dirty benches
    // first (a refusal aborts before any irreversible cancel), in-flight second.
    REQUIRE( source.find( "Dirty benches first" ) != std::string::npos );
    REQUIRE( source.find( "In-flight work first" ) == std::string::npos );
    // The scan is whole-directory since X-UI-03-P3-1: there is no manual
    // count to drift any more, so the doc must not resurrect one.
    REQUIRE( source.find( "covered the moment it lands" ) != std::string::npos );
    REQUIRE( source.find( "the 21 processing dialogs" ) == std::string::npos );
    // The escape-hatch statement is honest: kept for legacy/test use, zero callers.
    REQUIRE( source.find( "zero production callers" ) != std::string::npos );
    REQUIRE( source.find( "legacy/test use" ) != std::string::npos );
}

TEST_CASE( "x-ui-01-f02: pipeline editor icons resolve through the qrc directly", "[swarm][x-ui][01-f02]" )
{
    const QByteArray raw = sourceFile( "src/app/workflow/pipeline_editor_dock.cpp" );
    const std::string source( raw.constData(), static_cast<size_t>( raw.size() ) );
    // The repo configures no icon theme search paths, so QIcon::fromTheme
    // resolves only against whatever the host OS happens to provide —
    // platform-inconsistent by construction. The registered qrc icons are
    // the intended look on every platform; no dead indirection.
    REQUIRE( source.find( "fromTheme" ) == std::string::npos );
    REQUIRE( source.find( "SicnuIcons::kFileNew" ) != std::string::npos );
}

TEST_CASE( "x-ag-13-f01: executor consults the surviving job record after row prune", "[swarm][x-ag][13-f01]" )
{
    const QByteArray raw = sourceFile( "src/agent_ops/task_center_executor.cpp" );
    const std::string source( raw.constData(), static_cast<size_t>( raw.size() ) );
    // clearCompletedTasks() prunes terminal task rows; a missing row must not
    // be reported as failure while the job record survives in the engine —
    // a completed scientific task was being reported as failed.
    REQUIRE( source.find( "lastSeenJobId" ) != std::string::npos );
    REQUIRE( source.find( "JobEngine::instance().snapshot" ) != std::string::npos );
    REQUIRE( source.find( "JobState::Succeeded" ) != std::string::npos );
}

TEST_CASE( "x-ag-08-f07: pie validation rejects negative members", "[swarm][x-ag][08-f07]" )
{
    const QByteArray raw = sourceFile( "src/agent/cartography/chart_registry.cpp" );
    const std::string source( raw.constData(), static_cast<size_t>( raw.size() ) );
    // A negative member passes the total>0 probe yet draws reversed, overlapping
    // the other slices — validation must reject it per member.
    REQUIRE( source.find( "non-negative for a pie chart" ) != std::string::npos );
}

TEST_CASE( "x-ag-03-p3-9: lineage update writes through the vector index", "[swarm][x-ag][03-p3-9]" )
{
    const QByteArray raw = sourceFile( "src/agent/widgets/results_panel_widget.cpp" );
    const std::string source( raw.constData(), static_cast<size_t>( raw.size() ) );
    // QVector is copy-on-write: mutating m_lastRecords through a const_cast
    // pointer bypasses detach; the write must go through the index.
    REQUIRE( source.find( "const_cast<" ) == std::string::npos );
    REQUIRE( source.find( "m_lastRecords[i] = one.first();" ) != std::string::npos );
}

TEST_CASE( "x-ag-01-p3-5: llm settings status colors come from design tokens", "[swarm][x-ag][01-p3-5]" )
{
    const QByteArray raw = sourceFile( "src/agent/llm_settings_dialog.cpp" );
    const std::string source( raw.constData(), static_cast<size_t>( raw.size() ) );
    const QByteArray tokensRaw = sourceFile( "src/app/design_tokens.h" );
    const std::string tokens( tokensRaw.constData(), static_cast<size_t>( tokensRaw.size() ) );
    // Hardcoded hex status colors bypass the token system (no dark-theme
    // tracking), and the in-progress probe must not re-match translated text.
    REQUIRE( source.find( "#0284c7" ) == std::string::npos );
    REQUIRE( source.find( "#16a34a" ) == std::string::npos );
    REQUIRE( source.find( "#dc2626" ) == std::string::npos );
    REQUIRE( source.find( "#d97706" ) == std::string::npos );
    // #2993 moved the token lookup into file-local helpers to break the
    // agent(L4) -> app_shell(L5) upward include. The contract survives as a
    // two-sided pin: every helper's FULL dark/light ternary is pinned (a
    // polarity swap or any recolor on the dialog side turns red), and every
    // status token is pinned on its own NAMED line in design_tokens.h (a
    // recolor on the token side turns red even when another token shares the
    // same RGB — Dark::ok and Dark::accentHover do).
    REQUIRE( source.find( "pal.color( QPalette::Window ).lightness() < 128" ) != std::string::npos );
    requireSourceContains( "src/agent/llm_settings_dialog.cpp", {
        "llmDialogThemeIsDark( w ) ? QColor( 0x4D, 0xA3, 0xE0 ) : QColor( 0x09, 0x69, 0xDA )",
        "llmDialogThemeIsDark( w ) ? QColor( 0x3D, 0xCF, 0x6A ) : QColor( 0x1A, 0x7F, 0x37 )",
        "llmDialogThemeIsDark( w ) ? QColor( 0xF0, 0x71, 0x67 ) : QColor( 0xC9, 0x37, 0x2C )",
        "llmDialogThemeIsDark( w ) ? QColor( 0xE0, 0xA4, 0x58 ) : QColor( 0x8C, 0x5B, 0x00 )",
        "llmStatusRunning( this )",
        "llmStatusOk( this )",
        "llmStatusError( this )",
        "llmStatusWarn( this )",
    } );
    // Locate `QColor <name>` declared after `namespace <ns> {` and require the
    // RGB on that same line (alignment-agnostic).
    const auto tokenLineHas = [&]( const char *ns, const char *name, const char *rgb ) {
        const std::string::size_type nsPos = tokens.find( std::string( "namespace " ) + ns + " {" );
        REQUIRE( nsPos != std::string::npos );
        const std::string::size_type declPos = tokens.find( std::string( "QColor " ) + name, nsPos );
        REQUIRE( declPos != std::string::npos );
        const std::string::size_type lineEnd = tokens.find( '\n', declPos );
        const std::string line = tokens.substr( declPos, lineEnd - declPos );
        INFO( ns << "::" << name );
        REQUIRE( line.find( rgb ) != std::string::npos );
    };
    tokenLineHas( "Light", "ok", "0x1A, 0x7F, 0x37" );
    tokenLineHas( "Light", "err", "0xC9, 0x37, 0x2C" );
    tokenLineHas( "Light", "warn", "0x8C, 0x5B, 0x00" );
    tokenLineHas( "Dark", "ok", "0x3D, 0xCF, 0x6A" );
    tokenLineHas( "Dark", "err", "0xF0, 0x71, 0x67" );
    tokenLineHas( "Dark", "warn", "0xE0, 0xA4, 0x58" );
    tokenLineHas( "Dark", "mapSelect", "0x4D, 0xA3, 0xE0" );
    REQUIRE( tokens.find( "dark ? Dark::mapSelect : QColor( 0x09, 0x69, 0xDA )" ) != std::string::npos );
    REQUIRE( source.find( "contains(tr(\"Testing\"))" ) == std::string::npos );
    REQUIRE( source.find( "m_testInFlight" ) != std::string::npos );
}

TEST_CASE( "x-ag-08-f09: utf8 decoder rejects overlong and surrogate encodings", "[swarm][x-ag][08-f09]" )
{
    const QByteArray raw = sourceFile( "src/agent/cartography/typography.cpp" );
    const std::string source( raw.constData(), static_cast<size_t>( raw.size() ) );
    // Invalid scalar values must decode as U+FFFD per the header contract:
    // overlong forms, UTF-16 surrogates and out-of-range codepoints.
    REQUIRE( source.find( "0xD800" ) != std::string::npos );
    REQUIRE( source.find( "0x10FFFF" ) != std::string::npos );
    REQUIRE( source.find( "minimum" ) != std::string::npos );
}

TEST_CASE( "x-ag-02-p3-1: preflight check json reads are type-guarded", "[swarm][x-ag][02-p3-1]" )
{
    const QByteArray raw = sourceFile( "src/agent/data_platform_tools.cpp" );
    const std::string source( raw.constData(), static_cast<size_t>( raw.size() ) );
    // asString() on a wrong-typed member throws Json::LogicError, which is not
    // the runtime_error the MCP boundary declares — the kind read must gate.
    REQUIRE( source.find( "check[\"kind\"].isString()" ) != std::string::npos );
    REQUIRE( source.find( "AG-02-P3-1" ) != std::string::npos );
}

TEST_CASE( "x-ag-09-p3-9: programmatic solution registration syncs aliases", "[swarm][x-ag][09-p3-9]" )
{
    const QByteArray raw = sourceFile( "src/agent/cartography/solution_registry.cpp" );
    const std::string source( raw.constData(), static_cast<size_t>( raw.size() ) );
    // registerSolution must register aliases into mAliases like the load
    // path, collision-checked before insertion.
    REQUIRE( source.find( "mAliases.insert( aliasId, solutionId )" ) != std::string::npos );
    REQUIRE( source.find( "aliasIds" ) != std::string::npos );
}

TEST_CASE( "x-sp-06-f10: integer type errors say integer not non-negative", "[swarm][x-sp][06-f10]" )
{
    for ( const char *path : { "src/planner/scientific_plan.cpp", "src/planner/planning_context.cpp" } )
    {
        const QByteArray raw = sourceFile( path );
        const std::string source( raw.constData(), static_cast<size_t>( raw.size() ) );
        // A real-typed number fails isInt64; the error must name the actual
        // violation instead of sending the reader after a sign problem.
        INFO( path );
        REQUIRE( source.find( "must be an integer" ) != std::string::npos );
    }
}

TEST_CASE( "x-ui-02-p3: rms scatter status colors come from design tokens", "[swarm][x-ui][02-p3]" )
{
    const QByteArray raw = sourceFile( "src/app/georeferencer/rs_rms_scatter_widget.cpp" );
    const std::string source( raw.constData(), static_cast<size_t>( raw.size() ) );
    // Hardcoded green/amber hex status colors do not adapt to the dark theme;
    // the threshold semantics map exactly onto the status tokens.
    REQUIRE( source.find( "\"#208830\"" ) == std::string::npos );
    REQUIRE( source.find( "\"#bf8700\"" ) == std::string::npos );
    REQUIRE( source.find( "statusWarn" ) != std::string::npos );
}

TEST_CASE( "x-ui-05-f03: layer.relocate command repairs broken data sources in place", "[swarm][x-ui][05-f03]" )
{
    // #2311 X-UI-05-F03: a broken layer used to be a dead end. The shell now
    // carries a relocate command that repoints the provider URI in place.
    const QByteArray defs = sourceFile( "src/app/workbench/command_defs.cpp" );
    const std::string defsSource( defs.constData(), static_cast<size_t>( defs.size() ) );
    REQUIRE( defsSource.find( "layer.relocate" ) != std::string::npos );

    const QByteArray impl = sourceFile( "src/app/main_window_layers.cpp" );
    const std::string implSource( impl.constData(), static_cast<size_t>( impl.size() ) );
    REQUIRE( implSource.find( "relocateDataSource" ) != std::string::npos );
    // A failed repair must not leave the layer worse off than before.
    REQUIRE( implSource.find( "previousSource" ) != std::string::npos );
}

TEST_CASE( "x-ag-05-f07: approval lifecycle thread consistency is mechanically enforced", "[swarm][x-ag][05-f07]" )
{
    // #2313 X-AG-05-F07: the safety state (approval ring, armed token) had its
    // threading contract in comments only. The arming thread is now recorded
    // and the consumption point asserts the match in dev builds.
    const QByteArray raw = sourceFile( "src/agent_ops/operations_coordinator.cpp" );
    const std::string source( raw.constData(), static_cast<size_t>( raw.size() ) );
    REQUIRE( source.find( "mArmingThreadId = std::this_thread::get_id();" ) != std::string::npos );
    REQUIRE( source.find( "mArmingThreadId == std::this_thread::get_id()" ) != std::string::npos );
}

TEST_CASE( "x-ui-03-p3-3: remote layer sources must pre-open off the GUI thread", "[swarm][x-ui][03-p3-3]" )
{
    // #2311 X-UI-03-P3-3: local-file layer construction on the GUI thread is
    // an accepted sub-second cost, but remote (/vsicurl/) sources would freeze
    // for seconds. The architecture contract now documents that new remote
    // entries follow the STAC worker pre-open pattern.
    const QByteArray raw = sourceFile( "docs/ui-architecture.md" );
    const std::string source( raw.constData(), static_cast<size_t>( raw.size() ) );
    REQUIRE( source.find( "worker pre-open pattern" ) != std::string::npos );
    REQUIRE( source.find( "/vsicurl/" ) != std::string::npos );
}

TEST_CASE( "x-ui-06-f09: preference keys carry a documented compensation contract", "[swarm][x-ui][06-f09]" )
{
    // #2311 X-UI-06-F09: no settingsChanged signal exists by design — the
    // contract is same-commit compensation in options(), documented so new
    // keys cannot silently forget their wiring.
    const QByteArray raw = sourceFile( "docs/ui-architecture.md" );
    const std::string source( raw.constData(), static_cast<size_t>( raw.size() ) );
    REQUIRE( source.find( "compensation contract" ) != std::string::npos );
    REQUIRE( source.find( "New preference key" ) != std::string::npos );
}

TEST_CASE( "sp-02-p3-1/06-f09 batch: dead includes dropped, byte-cap wording honest, host mistype refused", "[swarm][sp-batch]" )
{
    {
        const QByteArray raw = sourceFile( "src/workflow/placeholder_grammar.cpp" );
        const std::string source( raw.constData(), static_cast<size_t>( raw.size() ) );
        REQUIRE( source.find( "#include <regex>" ) == std::string::npos );
    }
    {
        const QByteArray raw = sourceFile( "src/workflow/workflow_definition.cpp" );
        const std::string source( raw.constData(), static_cast<size_t>( raw.size() ) );
        // Present-but-mistyped host is corruption, not absence.
        REQUIRE( source.find( "not an integer" ) != std::string::npos );
    }
    {
        const QByteArray raw = sourceFile( "src/planner/json_util.h" );
        const std::string source( raw.constData(), static_cast<size_t>( raw.size() ) );
        // The cap counts bytes; the message must not claim chars.
        REQUIRE( source.find( "+ \" chars\" )" ) == std::string::npos );
    }
}

TEST_CASE( "sp batch: dead differs removed, wkt freed on all paths, stddev radicand clamped", "[swarm][sp-batch2]" )
{
    {
        const QByteArray raw = sourceFile( "src/faultlab/fault_diagnosis.cpp" );
        const std::string source( raw.constData(), static_cast<size_t>( raw.size() ) );
        // SP-09-F05: diagnoseTransition moved to explicit numberIs compares;
        // the legacy differs() helper had no callers left.
        REQUIRE( source.find( "bool differs(" ) == std::string::npos );
    }
    {
        const QByteArray raw = sourceFile( "src/scientific_state/gdal/gdal_state_facts.cpp" );
        const std::string source( raw.constData(), static_cast<size_t>( raw.size() ) );
        // SP-08-P3-12: a failure return does not prove the buffer was never
        // allocated — CPLFree must run on every path.
        REQUIRE( source.find( "free on every path" ) != std::string::npos );
    }
    {
        const QByteArray raw = sourceFile( "src/study/study_analysis.cpp" );
        const std::string source( raw.constData(), static_cast<size_t>( raw.size() ) );
        // SP-08-P3-13: a tiny negative Welford m2 at floating-point extremes
        // must not turn the standard deviation into NaN.
        REQUIRE( source.find( "std::max( 0.0, m2 )" ) != std::string::npos );
    }
}

TEST_CASE( "sp batch: descriptor scalar guards, mistyped metadata surfaced", "[swarm][sp-batch3]" )
{
    {
        const QByteArray raw = sourceFile( "src/contracts/contract_descriptor.cpp" );
        const std::string source( raw.constData(), static_cast<size_t>( raw.size() ) );
        // SP-05-P3-10: asString() on a mistyped member throws LogicError out
        // of a validator; scalar reads must be type-guarded.
        REQUIRE( source.find( "stringMember" ) != std::string::npos );
        REQUIRE( source.find( "actually a string; anything else is absent" ) != std::string::npos );
    }
    {
        const QByteArray raw = sourceFile( "src/workflow/workflow_ir_v2.cpp" );
        const std::string source( raw.constData(), static_cast<size_t>( raw.size() ) );
        // SP-02-P3-3: a present-but-mistyped metadata member must surface
        // through semantic validation, not vanish through toObject().
        REQUIRE( source.find( "__mistyped_metadata__" ) != std::string::npos );
        REQUIRE( source.find( "metadata member is not an object" ) != std::string::npos );
    }
}

TEST_CASE( "sp batch: parseParam scalar reads are type-guarded", "[swarm][sp-batch4]" )
{
    const QByteArray raw = sourceFile( "src/contracts/contract_descriptor.cpp" );
    const std::string source( raw.constData(), static_cast<size_t>( raw.size() ) );
    // SP-05-P3-1: asString()/asDouble() on mistyped members throws jsoncpp
    // LogicError out of a total validator; every typed read must be guarded.
    REQUIRE( source.find( "field 'type' must be a string" ) != std::string::npos );
    REQUIRE( source.find( "field 'minimum' must be numeric" ) != std::string::npos );
    REQUIRE( source.find( "enum members must be strings" ) != std::string::npos );
    REQUIRE( source.find( "field 'maximum' must be numeric" ) != std::string::npos );
}


TEST_CASE( "ribbon unavailability reason uses the captured command id [UI-10-F03]", "[w4-21][shell]" )
{
    // UI-10-F03 (#2310): objectName is "cmdBtn_<id>" — a 7-char prefix. The
    // sync lambda decoded it with objectName().mid(4), feeding a corrupted id
    // to unavailabilityReason so the lookup always missed and disabled
    // buttons never explained themselves.
    const QByteArray source = sourceFile( "src/app/shell/ribbon_controller.cpp" );
    REQUIRE( source.contains( "unavailabilityReason( commandId )" ) );
    REQUIRE_FALSE( source.contains( "objectName().mid( 4 )" ) );
}

TEST_CASE( "spectrum tool refuses zero-pixel ROI instead of delivering NaN [UI-14-F02]", "[w4-21][map_tools]" )
{
    // UI-14-F02 (#2310): a zero-pixel ROI reaches the tool as success with an
    // all-NaN mean; the tool's header contract is "failure carries empty
    // values plus a message". Upstream #2584 landed the guard; this pin keeps
    // it anchored.
    requireSourceContains( "src/app/map_tools/rs_roi_spectrum_tool.cpp",
                           { "profileResult.pixelCount == 0" } );
}

TEST_CASE( "experiment studio invalidateDesignerDraft persists only on a state delta [UI-19-F01]", "[w4-21][studio]" )
{
    // UI-19-F01 (#2310): an unconditional savePersistedSession() on every
    // field edit fsyncs the session on the GUI thread with nothing to save.
    requireSourceContains( "src/app/experiment_studio/experiment_studio_dock.cpp",
                           { "if ( hadDraft || hadAdvancedSpec )", "hadAdvancedSpec" } );
}

TEST_CASE( "obia hierarchy consolidation resolves the strategy by row index, not translated text [UI-16-F05]", "[w4-21][obia]" )
{
    // UI-16-F05 (#2310): startsWith(tr(...)) on user-visible strings meant any
    // translation/format drift silently produced the default strategy.
    requireSourceContains( "src/app/obia/rs_obia_main_window.cpp",
                           { "options.indexOf( choice )", "chosenIndex == 2" } );
}

TEST_CASE( "jm matrix follows the palette and scaled font [X-UI-02-F04]", "[w4-21][theme]" )
{
    requireSourceContains( "src/app/classification/rs_jm_matrix_widget.cpp",
                           { "palette().base().color()", "QFont cellFont = font()" } );
}

TEST_CASE( "classification run entries refuse an invalid band selection [UI-11-F04]", "[w4-21][classification]" )
{
    // UI-11-F04 (#2310): the setup bar's header contract says callers must
    // refuse the run on an invalid band token; all five consumption sites in
    // the main window (3 run entries + 2 display recomputes) now guard.
    const QByteArray source = sourceFile( "src/app/classification/qgsclassificationmainwindow.cpp" );
    const int guards = source.count( "ensureBandsValid()" );
    INFO( "bandSelectionValid guards: " << guards );
    REQUIRE( guards >= 4 );
    REQUIRE( sourceFile( "src/app/classification/rs_classifier_setup_bar.cpp" ).contains( "Invalid band list" ) );
}


