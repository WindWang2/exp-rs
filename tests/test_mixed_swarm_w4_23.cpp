// tests/test_mixed_swarm_w4_23.cpp — W4-23 workbench regression lanes.
//
// Most defects in this cluster live in Qt shell/widgets whose direct test
// harness is not registered during the sweep. These cases therefore pin the
// production seams as source contracts: each assertion names the exact
// mechanism whose removal would reintroduce a user-visible false fact.
#include <catch2/catch_test_macros.hpp>

#include <filesystem>
#include <fstream>
#include <initializer_list>
#include <sstream>
#include <string>

namespace
{

std::string readRepoText( const std::string &relativePath )
{
    std::ifstream in( ( std::filesystem::path( CMAKE_SOURCE_DIR ) / relativePath ).string(),
                      std::ios::binary );
    REQUIRE( in.good() );
    std::ostringstream ss;
    ss << in.rdbuf();
    return ss.str();
}

void requireAll( const std::string &text, std::initializer_list<const char *> needles )
{
    for ( const char *needle : needles )
    {
        CAPTURE( needle );
        REQUIRE( text.find( needle ) != std::string::npos );
    }
}

} // namespace

TEST_CASE( "classification wand keeps holes exact and NoData evidence-free [F-S-app-workbench-01-02/03]",
           "[mixed][w4_23][classification]" )
{
    // UI3-03-F04: the growth mechanism moved to the Qt-free core
    // (src/analysis/classification/rs_magic_wand.cpp); the widget keeps the
    // mask-outline projection and the ROI signals. Behavioral parity of the
    // core (holes exact, budget truncation, NoData evidence-free) is
    // additionally pinned per-pixel by test_magic_wand_core.
    const std::string core = readRepoText( "src/analysis/classification/rs_magic_wand.cpp" );
    requireAll( core, {
        "block.valid.assign( pixels, 0 )",
        "NoData: never seed",
        "!cache.validAt( params.seedX, params.seedY )",
        "visited[nIdx] || !cache.validAt( nx, ny )",
        "region.mask[idx] = 1;",
    } );
    const std::string cpp = readRepoText( "src/app/workbench/classification_studio_widget.cpp" );
    const std::string h = readRepoText( "src/app/workbench/classification_studio_widget.h" );
    requireAll( cpp, {
        "extractRegionPath",
        "path.addPolygon",
        "Qt::OddEvenFill",
    } );
    requireAll( h, {
        "QPainterPath extractRegionPath",
        "Compatibility projection: outer boundary only",
        "roiPathExtracted",
    } );
}

TEST_CASE( "classification selection and scatter ranges cannot silently target class zero or NaN-collapse",
           "[mixed][w4_23][classification]" )
{
    const std::string cpp = readRepoText( "src/app/workbench/classification_studio_widget.cpp" );
    requireAll( cpp, {
        "QTableWidget::currentCellChanged",
        "mCurrentClassId = idItem->text().toInt()",
        "mClassTable->currentRow() < 0",
        "bool haveFinite = false",
        "!std::isfinite( mX[i] )",
    } );
}

TEST_CASE( "command projections install shortcuts independent of creation order and never hide refusal",
           "[mixed][w4_23][commands]" )
{
    const std::string registry = readRepoText( "src/app/workbench/command_registry.cpp" );
    requireAll( registry, {
        "runs for cached actions too",
        "m_shortcutOwners.insert( id )",
        "This command is currently unavailable.",
    } );

    const std::string defs = readRepoText( "src/app/workbench/command_defs.cpp" );
    requireAll( defs, {
        "QgsMapCanvas::mapToolSet",
        "qobject_cast<QgsMapToolPan *>( canvas->mapTool() )",
        "qobject_cast<CustomIdentifyTool *>( canvas->mapTool() )",
        "MeasureTool::Distance",
        "MeasureTool::Area",
        "if ( QgsMapCanvas *canvas = window->mapCanvas() )",
    } );
}

TEST_CASE( "dataset panel failure states reset stale projections and preserve pins only for same experiment",
           "[mixed][w4_23][dataset]" )
{
    const std::string cpp = readRepoText( "src/app/workbench/dataset_experiment_panel.cpp" );
    requireAll( cpp, {
        "resetDatasetViews();",
        "resetExperimentViews();",
        "previousExperimentId",
        "same experiment refresh/page: pins survive",
        "m_runPageLabel->setText( tr( \"Read failed\" ) )",
        "escapeCell( version.note() )",
        "escapeCell( version.fingerprint()",
        "escapeCell( schemaId )",
    } );
}

TEST_CASE( "georef dual window exposes the workflow and does not present stale or zero-fit residuals",
           "[mixed][w4_23][georef]" )
{
    const std::string cpp = readRepoText( "src/app/workbench/georef_dual_window.cpp" );
    requireAll( cpp, {
        "Load Source...",
        "Load Reference...",
        "Add GCP Pair...",
        "Delete Selected GCP",
        "Execute Warp",
        "QgsVertexMarker",
        "crosshairRegistry()[this]",
        "point.residualTotal = 0.0",
        "if (mFitted.success)",
        "mFitted.success ? QString::number(point.residualTotal",
    } );
}

TEST_CASE( "inspector facts use real raster resolution, unknown counts, and idempotent attachment",
           "[mixed][w4_23][inspector]" )
{
    const std::string host = readRepoText( "src/app/workbench/inspector_host.cpp" );
    REQUIRE( host.find( "Qt::UniqueConnection" ) != std::string::npos );

    const std::string sections = readRepoText( "src/app/workbench/layer_sections.cpp" );
    requireAll( sections, {
        "rasterUnitsPerPixelX",
        "rasterUnitsPerPixelY",
        "tr( \"unknown\" )",
    } );
}

TEST_CASE( "mission context/stage retain strict integer and truncation facts deterministically",
           "[mixed][w4_23][mission]" )
{
    const std::string context = readRepoText( "src/app/workbench/mission_context.cpp" );
    REQUIRE( context.find( "pending_failures\" ), QJsonArray()" ) == std::string::npos );
    REQUIRE( context.find( "No run-observer feed reaches this value type" ) != std::string::npos );

    const std::string stage = readRepoText( "src/app/workbench/mission_stage.cpp" );
    requireAll( stage, {
        "strictIntFromJson",
        "std::trunc( number ) != number",
        "invalid_attempts",
        "invalid_event_seq",
        "fileEventsTruncated",
        "orderedDistinct.sort()",
    } );
    const std::string header = readRepoText( "src/app/workbench/mission_stage.h" );
    REQUIRE( header.find( "const QVector<MissionTask> &tasks() const" ) != std::string::npos );
}

TEST_CASE( "model table rebuild rebinds selection identity and carries no dead refresh timer",
           "[mixed][w4_23][model]" )
{
    const std::string cpp = readRepoText( "src/app/workbench/model_workbench_panel.cpp" );
    requireAll( cpp, {
        "previousSelection",
        "restoreRow",
        "emit modelSelectionChanged( {} )",
    } );
    const std::string h = readRepoText( "src/app/workbench/model_workbench_panel.h" );
    REQUIRE( h.find( "m_refreshTimer" ) == std::string::npos );
}

TEST_CASE( "processing history truncation is per-projection, bounded, and workflow elapsed time terminates",
           "[mixed][w4_23][history]" )
{
    const std::string model = readRepoText( "src/app/workbench/processing_history_model.cpp" );
    requireAll( model, {
        "std::partial_sort",
        "fact of THIS projection",
        "m_droppedCount = droppedRows ? static_cast<long long>",
    } );
    const std::string panel = readRepoText( "src/app/workbench/processing_history_panel.cpp" );
    requireAll( panel, {
        "entry.ended = QDateTime::fromString( updated, Qt::ISODate )",
        "rows match the current filters",
    } );
}

TEST_CASE( "provenance and scientific codecs reject ambiguous evidence instead of repainting it",
           "[mixed][w4_23][provenance]" )
{
    const std::string provenance = readRepoText( "src/app/workbench/provenance_section.cpp" );
    REQUIRE( provenance.find( ".arg( escapeCell( unresolved ) )" ) == std::string::npos );
    REQUIRE( provenance.find( "escapeCell( record->collectionId->toString() )" ) != std::string::npos );

    const std::string sci = readRepoText( "src/app/workbench/scientific/sci_inspection.cpp" );
    requireAll( sci, {
        "target 必须是对象",
        "缺少字符串 kind/id",
        "facts 必须是数组",
        "findings 必须是数组",
    } );
}

TEST_CASE( "selection facts include the active canvas layer and workflow-surface commands stay truthful",
           "[mixed][w4_23][selection]" )
{
    const std::string cpp = readRepoText( "src/app/workbench/selection_context.cpp" );
    requireAll( cpp, {
        "active layer first, then tree selection",
        "snap.activeLayer",
        "sarCandidates.prepend( snap.activeLayer )",
        "workflowSurfaceCommands",
        "rs.bandMath",
        "rs.fusion",
    } );
}

TEST_CASE( "temporal rendering is HiDPI-clean and unknown dates never occupy epoch zero",
           "[mixed][w4_23][temporal]" )
{
    const std::string profile = readRepoText( "src/app/workbench/temporal_timeline_widget.cpp" );
    requireAll( profile, {
        "setDevicePixelRatio",
        "deviceIndependentSize().toSize()",
    } );

    const std::string panel = readRepoText( "src/app/workbench/temporal_workbench_panel.cpp" );
    // temporal_workbench_panel.cpp now parses via sicnu::jsonio::parseBounded
    // with an explicit depth pin of 64 and byte cap (16 MiB), returning false
    // (typed refusal) on malformed/deep documents instead of throwing. That
    // subsumes CharReaderBuilder + stackLimit + catch(...). All remaining
    // temporal contract needles below are unchanged.
    requireAll( panel, {
        "parseBounded",
        "&errors, 64,",
        "validTimeRange",
        "unknown-date scenes in gutter",
        "gutter entries have no temporal position to click",
        "QDate( 1970, 1, 1 )",
    } );
    REQUIRE( panel.find( "Json::Reader reader" ) == std::string::npos );
}
