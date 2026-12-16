// test_r33_t04_teaching_readiness_types.cpp — R33-T04 / WP12 (#1953
// residuals):
//
//   * LabReadiness treated a passport with a present-but-non-bool ok as a
//     PASS (fail-open), and a passport object without ok was silently
//     swallowed. Every shape must land on an explicit outcome: true → pass,
//     false → block, missing/null/string/object → unknown.
//   * CourseHomeViewModel clamped AFTER the int cast —
//     static_cast<int>(1e300) is UB, not a clamp. The bound must be applied
//     in the double domain first.
#include "teaching/course_home_view_model.h"
#include "teaching/lab_readiness.h"

#include <catch2/catch_test_macros.hpp>

#include <json/json.h>

#include <cmath>
#include <limits>
#include <sstream>
#include <string>

using namespace sicnu::teaching;

namespace
{

Json::Value parse( const std::string &text )
{
    Json::Value root;
    Json::CharReaderBuilder b;
    std::string errs;
    std::istringstream ss( text );
    REQUIRE( Json::parseFromStream( b, ss, &root, &errs ) );
    return root;
}

/// Lab-less curriculum: the only shape where the reported overall_percent
/// hint survives (the completed-lab ratio needs a denominator).
Json::Value labLessManifest()
{
    return parse( R"({
    "schema": "sicnu.curriculum/1",
    "id": "empty_course",
    "title_zh": "空课程",
    "modules": [
      { "id": "m01", "index": 1, "title_zh": "基础", "summary_zh": "s",
        "learning_outcomes": [], "prerequisite_modules": [],
        "estimated_effort_minutes": 30, "optional": false, "labs": [] }
    ]
  })" );
}

Json::Value availabilityOk()
{
    return parse( R"({
    "schema": "sicnu.curriculum.availability/1",
    "modules": [
      { "module_id": "m01", "labs": [] }
    ]
  })" );
}

Json::Value oneLabManifest()
{
    return parse( R"({
    "schema": "sicnu.curriculum/1",
    "id": "course_continue",
    "title_zh": "继续学习",
    "modules": [
      { "id": "m01", "index": 1, "title_zh": "基础", "summary_zh": "s",
        "learning_outcomes": [], "prerequisite_modules": [],
        "estimated_effort_minutes": 30, "optional": false,
        "labs": [
          { "lab_id": "lab01", "role": "core", "estimated_effort_minutes": 20,
            "required_data_packs": [] }
        ] }
    ]
  })" );
}

Json::Value oneLabAvailability()
{
    return parse( R"({
    "schema": "sicnu.curriculum.availability/1",
    "modules": [
      { "module_id": "m01", "labs": [
        { "lab_id": "lab01", "resolvable": "labspec", "operators": [], "data_packs": [] }
      ] }
    ]
  })" );
}

Json::Value emptyProgress()
{
    Json::Value p( Json::objectValue );
    p["schema"] = "sicnu.curriculum.progress.summary/1";
    p["overall_percent"] = 0;
    p["completed_lab_ids"] = Json::Value( Json::arrayValue );
    return p;
}

const ReadinessItem *findItem( const LabReadiness &r, const std::string &id )
{
    for ( const auto &it : r.items )
        if ( it.id == id )
            return &it;
    return nullptr;
}
} // namespace

TEST_CASE( "LabReadiness passport ok shapes: true/false/missing/null/string each land on an explicit outcome",
           "[teaching][r33t04]" )
{
    const Json::Value slice;      // not an object → avail.missing (unknown)
    const Json::Value inspector;  // not an object → inspector.missing (unknown)
    const Json::Value sci;        // not an object → scientific unknown
    const bool offline = false;

    SECTION( "ok=true is the only pass" )
    {
        Json::Value passport( Json::objectValue );
        passport["ok"] = true;
        const auto r = LabReadiness::aggregate( "lab_x", slice, passport, inspector, sci, offline );
        const auto *item = findItem( r, "passport.ok" );
        REQUIRE( item );
        CHECK( item->severity == "info" );
        CHECK( item->ok );
    }

    SECTION( "ok=false blocks" )
    {
        Json::Value passport( Json::objectValue );
        passport["ok"] = false;
        const auto r = LabReadiness::aggregate( "lab_x", slice, passport, inspector, sci, offline );
        const auto *item = findItem( r, "passport.fail" );
        REQUIRE( item );
        CHECK( item->severity == "block" );
        CHECK_FALSE( item->ok );
        CHECK( r.level == ReadinessLevel::Blocked );
    }

    SECTION( "ok missing is unknown, not a silent pass" )
    {
        Json::Value passport( Json::objectValue );
        passport["revision"] = "1";
        const auto r = LabReadiness::aggregate( "lab_x", slice, passport, inspector, sci, offline );
        const auto *item = findItem( r, "passport.ok_missing" );
        REQUIRE( item );
        CHECK( item->severity == "unknown" );
        CHECK_FALSE( item->ok );
    }

    SECTION( "ok null is unknown" )
    {
        Json::Value passport( Json::objectValue );
        passport["ok"] = Json::Value();
        const auto r = LabReadiness::aggregate( "lab_x", slice, passport, inspector, sci, offline );
        const auto *item = findItem( r, "passport.ok_type" );
        REQUIRE( item );
        CHECK( item->severity == "unknown" );
        CHECK_FALSE( item->ok );
    }

    SECTION( "ok string/object are unknown — the old fail-open pass" )
    {
        Json::Value withString( Json::objectValue );
        withString["ok"] = "yes";
        const auto r1 = LabReadiness::aggregate( "lab_x", slice, withString, inspector, sci, offline );
        const auto *item1 = findItem( r1, "passport.ok_type" );
        REQUIRE( item1 );
        CHECK( item1->severity == "unknown" );
        CHECK_FALSE( item1->ok ); // previously passport.ok/pass=true (fail-open)

        Json::Value withObject( Json::objectValue );
        withObject["ok"] = Json::Value( Json::objectValue );
        const auto r2 = LabReadiness::aggregate( "lab_x", slice, withObject, inspector, sci, offline );
        const auto *item2 = findItem( r2, "passport.ok_type" );
        REQUIRE( item2 );
        CHECK( item2->severity == "unknown" );
        CHECK_FALSE( item2->ok );

        // And neither shape may register the pass item.
        CHECK_FALSE( findItem( r1, "passport.ok" ) );
        CHECK_FALSE( findItem( r2, "passport.ok" ) );
    }
}

TEST_CASE( "LabReadiness mistyped inspector and scientific facts are unknown, not clean passes",
           "[teaching][r33t04]" )
{
    const Json::Value slice = parse( R"({
      "resolvable": "labspec",
      "operators": [],
      "data_packs": []
    })" );
    Json::Value passport( Json::objectValue );
    passport["ok"] = true;

    SECTION( "non-bool inspector blocking does not become inspector.ok" )
    {
        Json::Value inspector( Json::objectValue );
        inspector["blocking"] = "false";
        const auto r = LabReadiness::aggregate( "lab_x", slice, passport, inspector,
                                                Json::Value(), false );
        const auto *item = findItem( r, "inspector.blocking_type" );
        REQUIRE( item );
        CHECK( item->severity == "unknown" );
        CHECK_FALSE( item->ok );
        CHECK_FALSE( findItem( r, "inspector.ok" ) );
    }

    SECTION( "non-array inspector warnings do not become inspector.ok" )
    {
        Json::Value inspector( Json::objectValue );
        inspector["warnings"] = "none";
        const auto r = LabReadiness::aggregate( "lab_x", slice, passport, inspector,
                                                Json::Value(), false );
        const auto *item = findItem( r, "inspector.warnings_type" );
        REQUIRE( item );
        CHECK( item->severity == "unknown" );
        CHECK_FALSE( findItem( r, "inspector.ok" ) );
    }

    SECTION( "non-bool scientific conflict is explicit unknown evidence" )
    {
        Json::Value inspector( Json::objectValue );
        Json::Value sci( Json::objectValue );
        sci["conflict"] = "false";
        const auto r = LabReadiness::aggregate( "lab_x", slice, passport, inspector, sci, false );
        const auto *item = findItem( r, "sci.conflict_type" );
        REQUIRE( item );
        CHECK( item->severity == "unknown" );
        CHECK_FALSE( findItem( r, "sci.ok" ) );
    }

    SECTION( "non-bool scientific unknown is explicit unknown evidence" )
    {
        Json::Value inspector( Json::objectValue );
        Json::Value sci( Json::objectValue );
        sci["unknown"] = 0;
        const auto r = LabReadiness::aggregate( "lab_x", slice, passport, inspector, sci, false );
        const auto *item = findItem( r, "sci.unknown_type" );
        REQUIRE( item );
        CHECK( item->severity == "unknown" );
        CHECK_FALSE( findItem( r, "sci.ok" ) );
    }

    SECTION( "a present scalar scientific-facts value is malformed, while null stays absent" )
    {
        Json::Value inspector( Json::objectValue );
        const auto malformed = LabReadiness::aggregate( "lab_x", slice, passport, inspector,
                                                        Json::Value( true ), false );
        const auto *item = findItem( malformed, "sci.input_type" );
        REQUIRE( item );
        CHECK( item->severity == "unknown" );

        const auto absent = LabReadiness::aggregate( "lab_x", slice, passport, inspector,
                                                     Json::Value(), false );
        CHECK_FALSE( findItem( absent, "sci.input_type" ) );
        CHECK_FALSE( findItem( absent, "sci.ok" ) );
    }

    SECTION( "well-typed flags keep their existing outcomes" )
    {
        Json::Value inspector( Json::objectValue );
        inspector["blocking"] = false;
        inspector["warnings"] = Json::Value( Json::arrayValue );
        Json::Value sci( Json::objectValue );
        sci["conflict"] = false;
        sci["unknown"] = false;
        const auto r = LabReadiness::aggregate( "lab_x", slice, passport, inspector, sci, false );
        REQUIRE( findItem( r, "inspector.ok" ) );
        REQUIRE( findItem( r, "sci.ok" ) );
    }
}

TEST_CASE( "CourseHomeViewModel never continues into an unknown-coverage lab",
           "[teaching][r33t04]" )
{
    SECTION( "missing availability evidence means no continue target" )
    {
        const Json::Value missingAvailability;
        const auto vm = CourseHomeViewModel::fromDocuments( oneLabManifest(), emptyProgress(),
                                                            missingAvailability );
        REQUIRE( vm.ok );
        REQUIRE( vm.modules.size() == 1 );
        REQUIRE( vm.modules[0].labs.size() == 1 );
        CHECK( vm.modules[0].labs[0].status == LabUiStatus::Unknown );
        CHECK( vm.continueLabId.empty() );
        CHECK( vm.continueModuleId.empty() );
    }

    SECTION( "a coverage gap inside the availability report is also not continuable" )
    {
        const auto vm = CourseHomeViewModel::fromDocuments( oneLabManifest(), emptyProgress(),
                                                            availabilityOk() );
        REQUIRE( vm.ok );
        CHECK( vm.modules[0].labs[0].status == LabUiStatus::Unknown );
        CHECK( vm.continueLabId.empty() );
    }

    SECTION( "a ready lab remains the continue target" )
    {
        const auto vm = CourseHomeViewModel::fromDocuments( oneLabManifest(), emptyProgress(),
                                                            oneLabAvailability() );
        REQUIRE( vm.ok );
        CHECK( vm.modules[0].labs[0].status == LabUiStatus::Ready );
        CHECK( vm.continueLabId == "lab01" );
        CHECK( vm.continueModuleId == "m01" );
    }
}

TEST_CASE( "CourseHomeViewModel clamps the percent hint in the double domain before the int cast",
           "[teaching][r33t04]" )
{
    const auto makeProgress = []( double value )
    {
        Json::Value p( Json::objectValue );
        p["schema"] = "sicnu.curriculum.progress.summary/1";
        p["overall_percent"] = value;
        p["completed_lab_ids"] = Json::Value( Json::arrayValue );
        return p;
    };

    SECTION( "1e300 clamps to 100 without UB" )
    {
        const auto vm = CourseHomeViewModel::fromDocuments( labLessManifest(),
                                                            makeProgress( 1e300 ),
                                                            availabilityOk() );
        REQUIRE( vm.ok );
        CHECK( vm.overallPercent == 100 );
    }

    SECTION( "-1e300 clamps to 0" )
    {
        const auto vm = CourseHomeViewModel::fromDocuments( labLessManifest(),
                                                            makeProgress( -1e300 ),
                                                            availabilityOk() );
        REQUIRE( vm.ok );
        CHECK( vm.overallPercent == 0 );
    }

    SECTION( "in-range hint is truncated, boundaries exact" )
    {
        CHECK( CourseHomeViewModel::fromDocuments( labLessManifest(), makeProgress( 99.9 ),
                                                   availabilityOk() )
                   .overallPercent == 99 );
        CHECK( CourseHomeViewModel::fromDocuments( labLessManifest(), makeProgress( 100.0 ),
                                                   availabilityOk() )
                   .overallPercent == 100 );
        CHECK( CourseHomeViewModel::fromDocuments( labLessManifest(), makeProgress( 0.0 ),
                                                   availabilityOk() )
                   .overallPercent == 0 );
    }

    SECTION( "NaN hint is not usable and falls back to 0" )
    {
        const auto vm = CourseHomeViewModel::fromDocuments( labLessManifest(),
                                                            makeProgress(
                                                                std::numeric_limits<double>::quiet_NaN() ),
                                                            availabilityOk() );
        REQUIRE( vm.ok );
        CHECK( vm.overallPercent == 0 );
    }
}

TEST_CASE( "CourseHomeViewModel rejects fractional and out-of-range integer fields",
           "[teaching][r33t04]" )
{
    Json::Value progress( Json::objectValue );
    progress["schema"] = "sicnu.curriculum.progress.summary/1";
    progress["overall_percent"] = 0;
    progress["completed_lab_ids"] = Json::Value( Json::arrayValue );

    SECTION( "fractional index and effort fall back instead of narrowing" )
    {
        Json::Value manifest = labLessManifest();
        manifest["modules"][0]["index"] = 1.5;
        manifest["modules"][0]["estimated_effort_minutes"] = 30.5;
        const auto vm = CourseHomeViewModel::fromDocuments( manifest, progress, availabilityOk() );
        REQUIRE( vm.ok );
        REQUIRE( vm.modules.size() == 1 );
        CHECK( vm.modules[0].index == 0 );
        CHECK( vm.modules[0].estimatedMinutes == 0 );
    }

    SECTION( "out-of-range numeric values fall back instead of clamping" )
    {
        Json::Value manifest = labLessManifest();
        manifest["modules"][0]["index"] = -1e300;
        manifest["modules"][0]["estimated_effort_minutes"] = 1e300;
        const auto vm = CourseHomeViewModel::fromDocuments( manifest, progress, availabilityOk() );
        REQUIRE( vm.ok );
        REQUIRE( vm.modules.size() == 1 );
        CHECK( vm.modules[0].index == 0 );
        CHECK( vm.modules[0].estimatedMinutes == 0 );
    }

    SECTION( "integral numeric values remain accepted" )
    {
        Json::Value manifest = labLessManifest();
        manifest["modules"][0]["index"] = 2.0;
        manifest["modules"][0]["estimated_effort_minutes"] = 45.0;
        const auto vm = CourseHomeViewModel::fromDocuments( manifest, progress, availabilityOk() );
        REQUIRE( vm.ok );
        REQUIRE( vm.modules.size() == 1 );
        CHECK( vm.modules[0].index == 2 );
        CHECK( vm.modules[0].estimatedMinutes == 45 );
    }
}

TEST_CASE( "LabReadiness missing scientific flags are explicit unknown evidence",
           "[teaching][r33t04][readiness]" )
{
    const Json::Value slice = parse( R"({
      "resolvable": "labspec",
      "operators": [],
      "data_packs": []
    })" );
    Json::Value passport( Json::objectValue );
    passport["ok"] = true;
    const Json::Value inspector( Json::objectValue );
    const Json::Value scientificFlags; // null: evidence was not injected

    const auto r = LabReadiness::aggregate( "lab_x", slice, passport, inspector,
                                            scientificFlags, false );
    const auto *item = findItem( r, "sci.missing" );
    REQUIRE( item );
    CHECK( item->severity == "unknown" );
    CHECK( r.level == ReadinessLevel::Unknown );
}
