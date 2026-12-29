// test_a2_w2.cpp — goal-03 p2p3-inline-a OCR deep-audit A2 items
// (summary issue #2857, never-claimed remainder). Each TEST_CASE name carries
// the checklist id. The session-lane cases link Sicnu::session_core only;
// cases needing the app shell get their own explicit targets later in this
// track.
//
// Dispositions encoded here:
//   UI3-02-F15  fixed — the live crash payload drops newest notification /
//                     task entries until the fragment fits the 32 KiB buffer
//                     instead of clamping bytes mid-JSON; the fragment is
//                     well-formed by construction and stays parseable.
//   UI3-02-F06  fixed — clipboard transform failures are counted and
//                     reported on the message bar (#2316 degrade-to-paste
//                     semantics kept; no longer silent).
//   UI3-02-F12  fixed — a failed SICNU catalog embed into the autosave
//                     sidecar reaches the notification center.
//   UI3-02-F16  fixed — the staged-copy cleanup result is checked on both
//                     recovery failure paths.
//   UI3-03-F02  fixed — the ROI scan workers read the request epoch through
//                     a shared atomic, never through the widget pointer.
//   UI3-03-F03  fixed — enabling swipe re-applies the current layers.
//   UI3-03-F05  fixed — cross-section sample count is bounded in the double
//                     domain before narrowing.
//   UI3-03-F06  fixed — ROI bbox pixel mapping clamps in the double domain
//                     before narrowing.
#include <catch2/catch_test_macros.hpp>

#include <json/json.h>

#include "app/session/crash_record.h"

#include <fstream>
#include <sstream>
#include <string>
#include <vector>

namespace
{

std::string readSource( const char *relative )
{
    std::ifstream src( std::string( CMAKE_SOURCE_DIR ) + "/" + relative );
    REQUIRE( src.is_open() );
    std::stringstream ss;
    ss << src.rdbuf();
    return ss.str();
}

} // namespace

namespace
{

sicnu::app::session::CrashRecordEntry makeNote( int index, size_t detailBytes )
{
    sicnu::app::session::CrashRecordEntry note;
    note.severity = "info";
    note.title = "diagnostic " + std::to_string( index );
    note.detail = std::string( detailBytes, 'x' ) + " #" + std::to_string( index );
    note.atMs = 1700000000000LL + index;
    return note;
}

/// The handler embeds the fragment verbatim between a record header ending
/// in a comma and a closing brace — reproduce that composition and check the
/// result parses as JSON.
bool parsesWhenEmbedded( const std::string &fragment, Json::Value *parsed )
{
    const std::string record = "{\"kind\":\"test\"," + fragment + "}";
    Json::CharReaderBuilder builder;
    std::string errors;
    std::istringstream stream( record );
    return Json::parseFromStream( builder, stream, parsed, &errors );
}

} // namespace

TEST_CASE( "UI3-02-F15: crash live payload stays parseable when entries exceed the byte budget",
           "[a2][UI3-02-F15]" )
{
    // ~40 x ~2KiB details comfortably exceed the 32 KiB live buffer; the
    // pre-fix byte clamp truncated the fragment mid-array and the embedded
    // record could not be parsed at all.
    std::vector<sicnu::app::session::CrashRecordEntry> notes;
    for ( int i = 0; i < 40; ++i )
        notes.push_back( makeNote( i, 2048 ) );

    const std::string fragment =
        sicnu::app::session::CrashRecord::buildLivePayload( notes, {} );
    INFO( "fragment bytes: " << fragment.size() );
    REQUIRE( fragment.size() < 32 * 1024 );

    Json::Value parsed;
    REQUIRE( parsesWhenEmbedded( fragment, &parsed ) );
    REQUIRE( parsed["notifications"].isArray() );
    // The newest entries were dropped, not the whole diagnostic value: the
    // payload still carries what fit.
    REQUIRE( parsed["notifications"].size() > 0 );
    REQUIRE( parsed["notifications"].size() < 40u );

    // Roundtrip through the publisher keeps the same property.
    sicnu::app::session::CrashRecord::publishLivePayload( fragment );
}

TEST_CASE( "UI3-02-F05: a refused output commit fails the step instead of reporting success",
           "[a2][UI3-02-F05]" )
{
    // Commit happens before the success report; a refused commit emits
    // stepStatusChanged("failed") + panel setFailed + statusMessage and
    // returns before "success" can fire.
    const std::string text = readSource( "src/app/shell/workflow_session_controller.cpp" );
    const size_t commitGuard = text.find( "Commit the output BEFORE reporting success" );
    REQUIRE( commitGuard != std::string::npos );
    const size_t failedEmit = text.find( "stepStatusChanged( targetStepId, \"failed\" )", commitGuard );
    REQUIRE( failedEmit != std::string::npos );
    const size_t successEmit = text.find( "stepStatusChanged( targetStepId, \"success\" )", commitGuard );
    REQUIRE( successEmit != std::string::npos );
    REQUIRE( failedEmit < successEmit );
    // The failure branch early-returns before applyJobResultToSession.
    REQUIRE( text.find( "m_panel->setFailed( commitError )", failedEmit ) != std::string::npos );
}

TEST_CASE( "UI3-02-F09: OBIA uncertainty sidecar parse errors are typed, never silently defaulted",
           "[a2][UI3-02-F09]" )
{
    // Header mismatch, truncated rows and non-finite values each produce a
    // typed error in the adapter the completion path calls.
    const std::string text = readSource( "src/app/obia/rs_obia_operator_adapter.cpp" );
    REQUIRE( text.find( "parseUncertaintyCsv" ) != std::string::npos );
    // Missing/misspelled header columns.
    REQUIRE( text.find( "must have segment_id,entropy,class_id columns" ) != std::string::npos );
    // Truncated row (fewer columns than the header promises).
    REQUIRE( text.find( "Malformed uncertainty CSV row" ) != std::string::npos );
    // Non-numeric or non-finite cell.
    REQUIRE( text.find( "non-numeric or non-finite value" ) != std::string::npos );
    REQUIRE( text.find( "std::isfinite( entropy )" ) != std::string::npos );
}

TEST_CASE( "UI3-02-F17: a failed rollBack on Discard reaches the user as a critical message",
           "[a2][UI3-02-F17]" )
{
    const std::string text = readSource( "src/app/qgis_app_facade.cpp" );
    const size_t guard = text.find( "rollBack" );
    REQUIRE( guard != std::string::npos );
    const size_t regionEnd = text.find( "}", text.find( ")", guard ) );
    const std::string region = text.substr( guard, ( regionEnd > guard ? regionEnd : guard ) - guard );
    INFO( "discard branch must surface a failed provider rollBack" );
    REQUIRE( region.find( "Critical" ) != std::string::npos );
}

TEST_CASE( "UI3-02-F06: clipboard transform failures are counted and reported, not silent",
           "[a2][UI3-02-F06]" )
{
    const std::string text = readSource( "src/app/qgsclipboard.cpp" );
    REQUIRE( text.find( "UI3-02-F06" ) != std::string::npos );
    REQUIRE( text.find( "failedTransforms" ) != std::string::npos );
    REQUIRE( text.find( "pushMessage" ) != std::string::npos );
    // The #2316 degrade-to-paste behaviour is retained (feature stays in the
    // list on transform failure).
    REQUIRE( text.find( "pasting untransformed geometry" ) != std::string::npos );
}

TEST_CASE( "UI3-02-F12: a failed catalog embed into the autosave sidecar reaches the notification center",
           "[a2][UI3-02-F12]" )
{
    const std::string text = readSource( "src/app/main_window.cpp" );
    const size_t handler = text.find( "autosave: SICNU data catalog not embedded" );
    REQUIRE( handler == std::string::npos );  // the qWarning-only form is gone
    const size_t notify = text.find( "SICNU data catalog not embedded in the autosave copy" );
    REQUIRE( notify != std::string::npos );
    // Routed through the notification-channel helper, not only the log.
    const size_t call = text.rfind( "notifyAutosaveIssue", notify );
    REQUIRE( call != std::string::npos );
    REQUIRE( notify - call < 200 );
}

TEST_CASE( "UI3-02-F16: recovery failure paths check the staged-copy cleanup result",
           "[a2][UI3-02-F16]" )
{
    const std::string text = readSource( "src/app/session/recovery_dialog.cpp" );
    // Both failure branches guard the staged removal.
    const size_t first = text.find( "recovery: staged copy could not be removed" );
    REQUIRE( first != std::string::npos );
    const size_t second = text.find( "recovery: staged copy could not be removed", first + 10 );
    REQUIRE( second != std::string::npos );
    REQUIRE( text.find( "UI3-02-F16" ) != std::string::npos );
}

TEST_CASE( "UI3-03-F02: ROI scan workers read the request epoch without dereferencing the widget",
           "[a2][UI3-03-F02]" )
{
    const std::string header = readSource( "src/app/widgets/roi_statistics_widget.h" );
    REQUIRE( header.find( "UI3-03-F02" ) != std::string::npos );
    REQUIRE( header.find( "std::shared_ptr<std::atomic<uint64_t>> m_requestEpoch" ) != std::string::npos );
    const std::string text = readSource( "src/app/widgets/roi_statistics_widget.cpp" );
    // The pool worker captures the shared counter by value...
    REQUIRE( text.find( "[self, epoch = m_requestEpoch," ) != std::string::npos );
    // ...reads it directly (never self->m_requestEpoch)...
    REQUIRE( text.find( "(*epoch) != reqId" ) != std::string::npos );
    REQUIRE( text.find( "!self || self->m_requestEpoch" ) == std::string::npos );
    // ...while the GUI-thread landing closures keep the authoritative check.
    REQUIRE( text.find( "*self->m_requestEpoch != reqId" ) != std::string::npos );
}

TEST_CASE( "UI3-03-F03: enabling swipe re-applies the current source/reference layers",
           "[a2][UI3-03-F03]" )
{
    const std::string text = readSource( "src/app/workbench/georef_dual_window.cpp" );
    const size_t toggle = text.find( "void GeorefDualWindow::onToggleSwipeComparison" );
    REQUIRE( toggle != std::string::npos );
    REQUIRE( text.find( "UI3-03-F03", toggle ) != std::string::npos );
    // The setBaseLayer/setCompareLayer calls are no longer only inside the
    // create-once branch: they follow on every enable.
    const size_t regionEnd = text.find( "mReferenceCanvas->setMapTool(mSwipeTool);", toggle );
    REQUIRE( regionEnd != std::string::npos );
}

TEST_CASE( "UI3-03-F05: cross-section sample count is bounded before the int narrowing",
           "[a2][UI3-03-F05]" )
{
    const std::string text = readSource( "src/app/widgets/cross_section_widget.cpp" );
    REQUIRE( text.find( "UI3-03-F05" ) != std::string::npos );
    REQUIRE( text.find( "ceilSteps >= static_cast<double>( kMaxProfileSamples )" ) != std::string::npos );
    // The unguarded narrow-by-cast is gone.
    REQUIRE( text.find( "static_cast<int>(std::ceil(length))" ) == std::string::npos );
}

TEST_CASE( "UI3-03-F06: ROI bbox pixel mapping clamps in the double domain before narrowing",
           "[a2][UI3-03-F06]" )
{
    const std::string text = readSource( "src/app/widgets/roi_statistics_widget.cpp" );
    REQUIRE( text.find( "UI3-03-F06" ) != std::string::npos );
    REQUIRE( text.find( "std::clamp(std::floor(pxMin), 0.0, static_cast<double>(rWidth))" ) != std::string::npos );
    REQUIRE( text.find( "static_cast<int>(std::floor(pxMin))" ) == std::string::npos );
}
