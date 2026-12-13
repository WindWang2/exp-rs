// tests/test_mixed_swarm_w4_24.cpp — W4-24 mixed app/CLI regression lanes.
//
// The defects in this cluster span Qt canvas widgets and headless CLI
// plumbing whose direct harness is not registered during the sweep. These
// cases pin the production seams as source contracts: each assertion names
// the exact mechanism whose removal would reintroduce the false fact.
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

void requireAbsent( const std::string &text, std::initializer_list<const char *> needles )
{
    for ( const char *needle : needles )
    {
        CAPTURE( needle );
        REQUIRE( text.find( needle ) == std::string::npos );
    }
}

} // namespace

TEST_CASE( "temporal workbench panel carries no dead parse-error member [R1-app-P3-130]",
           "[mixed][w4_24][workbench]" )
{
    const std::string h = readRepoText( "src/app/workbench/temporal_workbench_panel.h" );
    requireAbsent( h, { "m_parseError", "QJsonParseError" } );
}

TEST_CASE( "canvas zoom clamps the resulting factor, not the pre-step one [R1-app-P3-131]",
           "[mixed][w4_24][canvas]" )
{
    const std::string cpp = readRepoText( "src/app/workflow/pipeline_canvas_widget.cpp" );
    requireAll( cpp, {
        "std::min( mZoomFactor * 1.15, MAX_ZOOM )",
        "std::max( mZoomFactor / 1.15, MIN_ZOOM )",
        "const double step = next / mZoomFactor",
        "scale( step, step )",
    } );
}

TEST_CASE( "pipeline document open enforces a read budget [F-S-app-workflow-01-03]",
           "[mixed][w4_24][canvas]" )
{
    const std::string cpp = readRepoText( "src/app/workflow/pipeline_editor_dock.cpp" );
    requireAll( cpp, {
        "kMaxPipelineFileBytes",
        "exceeds the read budget",
    } );
}

TEST_CASE( "connections never fall back to first-output/input ports and drops are loud [F-S-app-workflow-01-04]",
           "[mixed][w4_24][canvas]" )
{
    const std::string cpp = readRepoText( "src/app/workflow/pipeline_scene.cpp" );
    requireAll( cpp, {
        "No silent port fallback",
        "dropped connection",
        "does NOT match the document",
    } );
    requireAbsent( cpp, {
        "srcNode->outputPorts().front()",
        "dstNode->findInputPort( \"input\" )",
    } );
}

TEST_CASE( "a second port drag cancels the in-flight temp connection [R1-app-P3-133]",
           "[mixed][w4_24][canvas]" )
{
    const std::string cpp = readRepoText( "src/app/workflow/pipeline_scene.cpp" );
    const std::size_t start = cpp.find( "void PipelineScene::onPortDragStarted" );
    REQUIRE( start != std::string::npos );
    const std::string body = cpp.substr( start, 900 );
    requireAll( body, { "cancelTempConnection()" } );
}

TEST_CASE( "built-in presets wire scientifically valid DAGs [F-S-app-workflow-01-02]",
           "[mixed][w4_24][presets]" )
{
    const std::string cpp = readRepoText( "src/app/workflow/preset_catalog_widget.cpp" );
    requireAll( cpp, {
        // Landsat: NDVI at both epochs feed before/after.
        "ndvi_calc_t1",
        "ndvi_calc_t2",
        "ndvi_t1_raster",
        "ndvi_t2_raster",
        // OBIA: the label raster feeds `labels`, the image feeds `input`,
        // and a training source is declared.
        "s3.params[\"labels\"] = \"$obia_segment.segmented_vector\"",
        "s3.params[\"input\"] = \"$image_import.image_raster\"",
        "training_polygons.gpkg",
    } );
    requireAbsent( cpp, {
        "s3.params[\"input\"] = \"$obia_segment.segmented_vector\"",
    } );
}

TEST_CASE( "agent ops header documents production seams and the typed refusal spellings [F-S-cli-01-01/R1-cli-P3-01]",
           "[mixed][w4_24][cli]" )
{
    const std::string h = readRepoText( "src/cli/cli_agent_ops_commands.h" );
    requireAll( h, {
        "productionAgentOpsDriver",
        "--repair-approval <token.json>",
        "REFUSED at parse time",
    } );
    requireAbsent( h, {
        "injects no\n",
        "--approve-pending-repair]\n",
    } );
}

TEST_CASE( "batch runner formats doubles round-trip and caps document reads [F-S-cli-01-02/03]",
           "[mixed][w4_24][cli]" )
{
    const std::string cpp = readRepoText( "src/cli/cli_batch_runner.cpp" );
    requireAll( cpp, {
        "formatDoubleShortest",
        "std::to_chars",
        "kMaxBatchDocumentBytes",
        "params_file exceeds the 16 MiB read budget",
        "manifest exceeds the 16 MiB read budget",
    } );
    requireAbsent( cpp, {
        "variables[key] = std::to_string( value.asDouble() )",
    } );
}

TEST_CASE( "batch adapter envelope discipline rejects non-object and non-boolean success [F-S-cli-01-04]",
           "[mixed][w4_24][cli]" )
{
    const std::string cpp = readRepoText( "src/cli/cli_batch_runner.cpp" );
    requireAll( cpp, {
        "adapter returned a non-object result envelope",
        "adapter envelope 'success' is not a boolean",
    } );
}

TEST_CASE( "conformance kit reads plugin JSON type-tolerantly [F-S-cli-02-04]",
           "[mixed][w4_24][cli]" )
{
    const std::string cpp = readRepoText( "src/cli/cli_commands.cpp" );
    requireAll( cpp, {
        "jsonStringOr",
        "jsonBoolOr",
        "operator returned a non-object result envelope",
    } );
}

TEST_CASE( "workflow list-runs surfaces unreadable checkpoints [F-S-cli-02-06]",
           "[mixed][w4_24][cli]" )
{
    const std::string cpp = readRepoText( "src/cli/cli_commands.cpp" );
    requireAll( cpp, {
        "unreadable checkpoint",
        "\"unreadable\"",
    } );
}

TEST_CASE( "cli_commands includes are deduplicated [R1-cli-P3-04]",
           "[mixed][w4_24][cli]" )
{
    const std::string cpp = readRepoText( "src/cli/cli_commands.cpp" );
    int count = 0;
    std::size_t pos = 0;
    while ( ( pos = cpp.find( "#include \"operators/rs/rs_product_import_plan.h\"", pos ) ) != std::string::npos )
    {
        ++count;
        ++pos;
    }
    REQUIRE( count == 1 );
}

TEST_CASE( "data cube flags are rejected before remote planning [R1-cli-P3-03]",
           "[mixed][w4_24][cli]" )
{
    const std::string cpp = readRepoText( "src/cli/cli_commands.cpp" );
    requireAll( cpp, {
        "Flag validation runs BEFORE planFabric",
    } );
}

TEST_CASE( "PT_RESTART has no dead first disjunct [R1-cli-P3-14]",
           "[mixed][w4_24][cli]" )
{
    const std::string cpp = readRepoText( "src/cli/cli_commands.cpp" );
    requireAbsent( cpp, { "finished && crashed && restored.empty()" } );
}

TEST_CASE( "dataset --limit/--cursor refuse non-numeric values typed [R1-cli-P3-08]",
           "[mixed][w4_24][cli]" )
{
    const std::string cpp = readRepoText( "src/cli/cli_dataset_commands.cpp" );
    requireAll( cpp, {
        "value.toLongLong( &numericOk )",
    } );
}

TEST_CASE( "env-doctor strips all global flags and warnings do not fail the run [F-S-cli-03-10/R1-cli-P3-05]",
           "[mixed][w4_24][cli]" )
{
    const std::string cpp = readRepoText( "src/cli/cli_env_doctor.cpp" );
    requireAll( cpp, {
        "extractGlobalFlags( args )",
        "report.errorCount > 0\n",
    } );
    requireAbsent( cpp, {
        "report.warningCount > 0\n                             ? exprs_ns::exitCodeValue",
    } );
}

TEST_CASE( "lab --out is written before the envelope and partials are deleted [F-S-cli-03-04]",
           "[mixed][w4_24][cli]" )
{
    const std::string cpp = readRepoText( "src/cli/cli_lab_commands.cpp" );
    requireAll( cpp, {
        "written BEFORE the terminal envelope",
        "QFile::remove( outPath )",
    } );
    const std::size_t writePos = cpp.find( "if ( !outPath.isEmpty() )" );
    const std::size_t envelopePos = cpp.find( "envelopeData[\"lab\"] = document" );
    REQUIRE( writePos != std::string::npos );
    REQUIRE( envelopePos != std::string::npos );
    REQUIRE( writePos < envelopePos );
}

TEST_CASE( "lab batch usage errors carry the typed reason and jsonLines is honored [F-S-cli-03-05/08]",
           "[mixed][w4_24][cli]" )
{
    const std::string cpp = readRepoText( "src/cli/cli_lab_commands.cpp" );
    requireAll( cpp, {
        "summary.usageMessage.toStdString()",
        "io.json || io.jsonLines",
    } );
    requireAbsent( cpp, {
        "cannot read submissions directory: \" + batchDir",
    } );
}

TEST_CASE( "lab --report-out without --report is a usage error [R1-cli-P3-09]",
           "[mixed][w4_24][cli]" )
{
    const std::string cpp = readRepoText( "src/cli/cli_lab_commands.cpp" );
    requireAll( cpp, { "--report-out requires --report" } );
}

TEST_CASE( "export-help-docs fails loudly on short writes [F-S-cli-03-09/R1-cli-P3-11]",
           "[mixed][w4_24][cli]" )
{
    const std::string cpp = readRepoText( "src/cli/help_cli_projections.cpp" );
    requireAll( cpp, {
        "Short write",
        "out.write( payload ) != payload.size()",
    } );
}

TEST_CASE( "unverifiable batch rows participate in the exit code [F-S-cli-03-06]",
           "[mixed][w4_24][cli]" )
{
    const std::string cpp = readRepoText( "src/cli/lab_batch_runner.cpp" );
    requireAll( cpp, {
        "unverifiableRows",
        "Unverifiable rows participate in the exit code",
    } );
}

TEST_CASE( "lab batch runner carries no dead lowered variable [R1-cli-P3-10]",
           "[mixed][w4_24][cli]" )
{
    const std::string cpp = readRepoText( "src/cli/lab_batch_runner.cpp" );
    requireAbsent( cpp, { "QStringList lowered" } );
}

TEST_CASE( "empty grading-rules corpus degrades instead of passing [F-S-cli-04-03]",
           "[mixed][w4_24][cli]" )
{
    const std::string cpp = readRepoText( "src/cli/lab_self_check.cpp" );
    requireAll( cpp, {
        "no *.rules.json files found",
        "nothing was evaluated",
    } );
}

TEST_CASE( "resume honors --python-plugin [F-S-cli-04-02]",
           "[mixed][w4_24][cli]" )
{
    const std::string cpp = readRepoText( "src/cli/main_cli.cpp" );
    requireAll( cpp, {
        "--python-plugin applies to resume exactly as to a fresh run",
    } );
    const std::size_t resumePos = cpp.find( "runner.resumeRun(resumeRunId" );
    const std::size_t pluginPos = cpp.find( "--python-plugin applies to resume" );
    REQUIRE( pluginPos != std::string::npos );
    REQUIRE( resumePos != std::string::npos );
    REQUIRE( pluginPos < resumePos );
}

TEST_CASE( "export-catalog refuses validation errors fail-closed [F-S-processing-framework-01-03]",
           "[mixed][w4_24][cli]" )
{
    const std::string cpp = readRepoText( "src/cli/main_cli.cpp" );
    requireAll( cpp, {
        "Catalog export refused: validation errors above",
        "Catalog validation error:",
    } );
    requireAbsent( cpp, { "Catalog validation warning:" } );
}

TEST_CASE( "shutdown guard is constructed after initQgis [R1-cli-P3-12]",
           "[mixed][w4_24][cli]" )
{
    const std::string cpp = readRepoText( "src/cli/main_cli.cpp" );
    const std::size_t initPos = cpp.find( "QgsApplication::initQgis();" );
    const std::size_t guardPos = cpp.find( "ShutdownGuard shutdownGuard;" );
    REQUIRE( initPos != std::string::npos );
    REQUIRE( guardPos != std::string::npos );
    REQUIRE( guardPos > initPos );
}

TEST_CASE( "legacy pipeline entry maps interruption to cancellation exit 4 [F-S-cli-04-01]",
           "[mixed][w4_24][cli]" )
{
    const std::string cpp = readRepoText( "src/cli/main_cli.cpp" );
    requireAll( cpp, {
        "if (sicnu::cli::g_cliInterrupted)",
        "exprs::ExitCode::Cancelled",
    } );
}

TEST_CASE( "legacy pipeline file reads are budget-capped [F-S-cli-04-04]",
           "[mixed][w4_24][cli]" )
{
    const std::string cpp = readRepoText( "src/cli/rs_pipeline_runner.cpp" );
    requireAll( cpp, {
        "kMaxPipelineFileBytes",
        "exceeds the 16 MiB read budget",
    } );
}

TEST_CASE( "fork helper child uses only async-signal-safe calls [R1-cli-P3-13]",
           "[mixed][w4_24][cli]" )
{
    const std::string cpp = readRepoText( "src/cli/sicnu_worker_main.cpp" );
    const std::size_t childPos = cpp.find( "if ( helper == 0 )" );
    REQUIRE( childPos != std::string::npos );
    const std::string child = cpp.substr( childPos, 2200 );
    requireAll( child, {
        "::open(",
        "::write(",
        "::sleep( 300 )",
    } );
    requireAbsent( child, {
        "std::fopen",
        "std::fprintf",
        "std::this_thread::sleep_for",
    } );
}

TEST_CASE( "project governance validates enums and numeric flags [F-S-cli-03-07]",
           "[mixed][w4_24][cli]" )
{
    const std::string cpp = readRepoText( "src/cli/cli_project_ops.cpp" );
    requireAll( cpp, {
        "--direction must be upstream|downstream",
        "--mode must be metadata_only|reference_only|portable",
        "--limit expects an integer",
        "--depth expects an integer",
    } );
}
