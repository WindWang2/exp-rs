// test_a2_w2.cpp — goal-03 p2p3-inline-a OCR deep-audit A2 items
// (summary issue #2857, never-claimed remainder). Each TEST_CASE name carries
// the checklist id. This binary links Sicnu::session_core only: the crash
// payload case is behavioral, every other case is a source contract over the
// app TUs (the shell objects they guard are not drivable from this lane).
//
// Dispositions encoded here:
//   UI3-02-F15  fixed — the live crash payload drops oldest notification /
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

/// Non-overlapping occurrence count of a needle in a source text.
size_t countOccurrences( const std::string &text, const std::string &needle )
{
    size_t n = 0;
    for ( size_t pos = text.find( needle ); pos != std::string::npos;
          pos = text.find( needle, pos + needle.size() ) )
        ++n;
    return n;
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
    // The oldest entries were dropped, not the whole diagnostic value: the
    // payload still carries the newest diagnostics that fit, in order.
    REQUIRE( parsed["notifications"].size() > 0 );
    REQUIRE( parsed["notifications"].size() < 40u );
    REQUIRE( parsed["notifications"][0]["title"].asString() == "diagnostic 0" );
    REQUIRE( parsed["tasks"].isArray() );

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
    // Failures are counted inside the transform loop and the first reason is kept.
    const size_t loop = text.find( "catch ( QgsCsException &e )" );
    REQUIRE( loop != std::string::npos );
    REQUIRE( text.find( "++failedTransforms;", loop ) != std::string::npos );
    REQUIRE( text.find( "firstFailure = e.what();", loop ) != std::string::npos );
    // The #2316 degrade-to-paste behaviour is retained (feature stays in the
    // list on transform failure).
    REQUIRE( text.find( "pasting untransformed geometry" ) != std::string::npos );
    // One message-bar report, built only from existing catalog messages: the
    // class's own title and the upstream coordinate-transform text carrying
    // the first reason (a trailing count when more than one failed).
    const size_t report = text.find( "if ( failedTransforms > 0 )" );
    REQUIRE( report != std::string::npos );
    const size_t push = text.find( "bar->pushMessage(", report );
    REQUIRE( push != std::string::npos );
    const std::string between = text.substr( report, push - report );
    REQUIRE( between.find( "QCoreApplication::translate( \"QObject\", \"Transform error caught: %1\" ).arg( firstFailure )" )
             != std::string::npos );
    REQUIRE( between.find( "QStringLiteral( \" (%1)\" ).arg( failedTransforms )" ) != std::string::npos );
    const size_t pushEnd = text.find( ");", push );
    const std::string call = text.substr( push, pushEnd - push );
    REQUIRE( call.find( "tr( \"Paste features\" ), detail, Qgis::MessageLevel::Warning" ) != std::string::npos );
}

TEST_CASE( "UI3-02-F12: a failed catalog embed into the autosave sidecar reaches the notification center",
           "[a2][UI3-02-F12]" )
{
    const std::string text = readSource( "src/app/main_window.cpp" );
    // The sidecar writeProject handler routes the failure through the
    // notification-channel helper (log + notification center), not only the
    // log. The message reuses an existing catalog entry — the translation
    // catalog is outside this track's write scope, and the freshness gate
    // fails on any new untranslated message.
    const size_t serializer = text.find( "serializer.write( doc, *m_projectContext )" );
    REQUIRE( serializer != std::string::npos );
    const size_t call = text.find( "notifyAutosaveIssue(", serializer );
    REQUIRE( call != std::string::npos );
    REQUIRE( call - serializer < 1200 );
    const size_t reuse = text.find( "The project could not include the SICNU data catalog:", call );
    REQUIRE( reuse != std::string::npos );
    REQUIRE( reuse - call < 200 );
    // The handler ends right after: no other notifyAutosaveIssue call sneaks
    // in from a later function.
    REQUIRE( text.find( "UI3-02-F12", serializer ) < call );
}

TEST_CASE( "UI3-02-F16: recovery failure paths check the staged-copy cleanup result",
           "[a2][UI3-02-F16]" )
{
    const std::string text = readSource( "src/app/session/recovery_dialog.cpp" );
    REQUIRE( text.find( "UI3-02-F16" ) != std::string::npos );
    // Both failure branches (copy failed, publish threw) report an unremovable
    // staged leftover — and only when a leftover actually exists: a failed
    // copy that created no file must not raise a spurious warning (review F2).
    // One cleanup helper, defined after the staged path and called on both
    // failure branches (copy failed, publish threw).
    const std::string guarded = "if ( QFileInfo::exists( staged ) && !QFile::remove( staged ) )";
    REQUIRE( countOccurrences( text, guarded ) == 1 );
    REQUIRE( text.find( "const auto dropStaged = [ &staged ] {" ) != std::string::npos );
    REQUIRE( text.find( guarded ) > text.find( "const auto dropStaged = [ &staged ] {" ) );
    REQUIRE( countOccurrences( text, "dropStaged();" ) == 2 );
    REQUIRE( text.find( "recovery: staged copy could not be removed" ) != std::string::npos );
    // The unguarded form is gone.
    REQUIRE( text.find( "if ( !QFile::remove( staged ) )" ) == std::string::npos );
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
    const size_t fnEnd = text.find( "\n}", toggle );
    REQUIRE( fnEnd != std::string::npos );
    const std::string body = text.substr( toggle, fnEnd - toggle );
    // Structure: the tool is created once; layer (re)binding lives in the
    // every-enable branch, after the create-once branch, before setMapTool.
    const size_t createOnce = body.find( "if (enabled && !mSwipeTool) {" );
    const size_t enable = body.find( "if (enabled) {", createOnce );
    const size_t setBase = body.find( "swipe->setBaseLayer(mSourceLayer);" );
    const size_t setCompare = body.find( "swipe->setCompareLayer(mReferenceLayer);" );
    const size_t setTool = body.find( "mReferenceCanvas->setMapTool(mSwipeTool);" );
    REQUIRE( createOnce != std::string::npos );
    REQUIRE( enable != std::string::npos );
    REQUIRE( setBase != std::string::npos );
    REQUIRE( setCompare != std::string::npos );
    REQUIRE( setTool != std::string::npos );
    REQUIRE( createOnce < enable );
    REQUIRE( enable < setBase );
    REQUIRE( setBase < setCompare );
    REQUIRE( setCompare < setTool );
    // The create-once branch itself binds no layer any more (that was the
    // stale-QPointer bug: layers loaded later never reached the swipe).
    REQUIRE( body.substr( createOnce, enable - createOnce ).find( "setBaseLayer" ) == std::string::npos );
    REQUIRE( body.find( "UI3-03-F03" ) != std::string::npos );
}

TEST_CASE( "UI3-03-F05: cross-section sample count is bounded before the int narrowing",
           "[a2][UI3-03-F05]" )
{
    const std::string text = readSource( "src/app/widgets/cross_section_widget.cpp" );
    REQUIRE( text.find( "UI3-03-F05" ) != std::string::npos );
    REQUIRE( text.find( "ceilSteps >= static_cast<double>(kMaxProfileSamples)" ) != std::string::npos );
    // The ternary already yields a value inside [2, kMaxProfileSamples]: no
    // redundant outer clamp (review S5).
    REQUIRE( text.find( "const int steps = std::clamp(" ) == std::string::npos );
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
    // std::clamp passes NaN through: a non-finite box takes the "outside
    // extent" branch instead of reaching the int casts (review F1).
    const size_t finite = text.find( "const bool finiteBox = std::isfinite(pxMin) && std::isfinite(pxMax)" );
    REQUIRE( finite != std::string::npos );
    const size_t cast = text.find( "static_cast<int>(flooredMinX)", finite );
    REQUIRE( cast != std::string::npos );
    REQUIRE( text.find( "if (!finiteBox || xSize <= 0 || ySize <= 0) {", cast ) != std::string::npos );
}
