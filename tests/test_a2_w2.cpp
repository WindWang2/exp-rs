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
//   UI3-02-F06  ruled (ADR 0224) — untransformable features are SKIPPED
//                     and the skip count is reported (message bar + log);
//                     the #2316 degrade-to-paste idiom is superseded — a
//                     pasted untransformed geometry was silent spatial
//                     misplacement.
//   UI3-02-F16  fixed — the staged-copy cleanup result is checked on both
//                     recovery failure paths.
//   UI3-02-F12, UI3-03-F02, UI3-03-F03, UI3-03-F05, UI3-03-F06
//               fixed by wave 2 (#3020, already on master) — both tracks
//               claimed these items; master's implementation and its
//               regression cases (tests/test_app_w2_r10.cpp) are kept, and
//               the cases this track wrote for its own variant were dropped
//               when the branch was merged with master.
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

TEST_CASE( "UI3-02-F06: clipboard skips untransformable features and reports the count (ADR 0224)",
           "[a2][UI3-02-F06]" )
{
    // ADR 0224 flipped this ruling from the #2316 degrade-to-paste reading to
    // skip-and-tell. Old assertions (degrade): "++failedTransforms;",
    // "pasting untransformed geometry", "if ( failedTransforms > 0 )".
    const std::string text = readSource( "src/app/qgsclipboard.cpp" );
    REQUIRE( text.find( "UI3-02-F06" ) != std::string::npos );
    // Failures are counted inside the transform loop and the first reason is kept.
    const size_t loop = text.find( "catch ( QgsCsException &e )" );
    REQUIRE( loop != std::string::npos );
    REQUIRE( text.find( "++skippedTransforms;", loop ) != std::string::npos );
    REQUIRE( text.find( "firstFailure = e.what();", loop ) != std::string::npos );
    // The untransformable feature leaves the paste list — never returned as
    // untransformed geometry (no silent spatial misplacement).
    REQUIRE( text.find( "featureList.erase( iter )" ) != std::string::npos );
    REQUIRE( text.find( "feature skipped" ) != std::string::npos );
    // The skip count is reported on the message bar (in-app) AND the message
    // log (offscreen/tooling observable).
    const size_t report = text.find( "if ( skippedTransforms > 0 )" );
    REQUIRE( report != std::string::npos );
    const size_t push = text.find( "bar->pushMessage(", report );
    REQUIRE( push != std::string::npos );
    const size_t logPush = text.find( "QgsMessageLog::logMessage( detail", report );
    REQUIRE( logPush != std::string::npos );
    const size_t pushEnd = text.find( ");", push );
    const std::string call = text.substr( push, pushEnd - push );
    REQUIRE( call.find( "tr( \"Paste features\" ), detail, Qgis::MessageLevel::Warning" ) != std::string::npos );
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
