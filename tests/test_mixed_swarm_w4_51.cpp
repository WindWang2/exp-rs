// tests/test_mixed_swarm_w4_51.cpp — W4-51 regression lanes.
//
// The sweep registration for this target intentionally uses the generic W4
// helper and does not link the study/teaching-admin/verification libraries.
// These cases therefore pin the corrected production seams as source contracts.
// Each needle names the exact fail-closed mechanism whose removal would
// reintroduce the reported user-visible false fact.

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

TEST_CASE( "study trend labels require strict movement and narratives do not call flat a rise [F-S-study-01-02]",
           "[study][w4-51]" )
{
    requireAll( readRepoText( "src/study/study_analysis.cpp" ), {
        "strictlyIncreased",
        "strictlyDecreased",
        "increasing && strictlyIncreased",
        "decreasing && strictlyDecreased",
        "only a strict step may justify a rise/fall label",
    } );
    requireAll( readRepoText( "src/study/study_export.cpp" ), {
        "remains constant at",
        "varies non-monotonically",
    } );
}

TEST_CASE( "study output rows read recorded output artifacts rather than absent sampler parameters [F-S-study-01-06]",
           "[study][w4-51]" )
{
    requireAll( readRepoText( "src/study/study_export.cpp" ), {
        "runById( row.runId )",
        "artifact.role == QStringLiteral( \"output\" )",
        "row.outputAssetPath = artifact.path",
        "sampler's point parameters do not carry the runner-injected output",
    } );
}

TEST_CASE( "non-LHS spatial baselines cannot fall back to the first arbitrary output [F-S-study-01-07]",
           "[study][w4-51]" )
{
    requireAll( readRepoText( "src/study/study_export.cpp" ), {
        "baselineOutput.isEmpty() && spec.strategy == SamplingStrategy::LatinHypercube",
        "Only LHS has no guaranteed reference cell",
        "study.spatial_no_baseline",
    } );
}

TEST_CASE( "spatial summaries reject fractional counts and impossible count relations [F-S-study-01-04]",
           "[study][w4-51]" )
{
    requireAll( readRepoText( "src/study/study_spatial.cpp" ), {
        "strictIntegerMember",
        "strictDoubleMember",
        "std::floor( value.toDouble() ) != value.toDouble()",
        "summary.validPixels > summary.totalPixels",
        "summary.changedPixels > summary.validPixels",
        "study.spatial_invalid_type",
    } );
}

TEST_CASE( "spatial nodata masks compare the Float32 value RasterIO actually decoded [F-S-study-01-05]",
           "[study][w4-51]" )
{
    requireAll( readRepoText( "src/study/study_spatial.cpp" ), {
        "nodataAsFloat",
        "static_cast<double>( out ) == value",
        "useBaselineNodata",
        "useRunNodata",
        "forced every sample through Float32",
    } );
}

TEST_CASE( "study spec scalar fields refuse JSON boolean integer and number coercion [F-S-study-01-03]",
           "[study][w4-51]" )
{
    requireAll( readRepoText( "src/study/study_spec.cpp" ), {
        "strictIntegerMember",
        "strictBoolMember",
        "strictDoubleMember",
        "study.spec_invalid_type",
        "9007199254740991.0",
        "%1 must be a boolean",
        "%1 must be an integer",
    } );
}

TEST_CASE( "teaching preflight digests process rubric input [F-S-teaching-admin-02-02]",
           "[teaching-admin][w4-51]" )
{
    requireAll( readRepoText( "src/teaching_admin/release_preflight.cpp" ), {
        "input_digest",
        "canonicalBytes() serializes",
        "sha256Hex( canonicalJsonBytes( sortKeys( in.processRubric ) ) )",
    } );
}

TEST_CASE( "student projection scans nested objects and arrays for forbidden teacher keys [F-S-teaching-admin-02-04]",
           "[teaching-admin][w4-51]" )
{
    requireAll( readRepoText( "src/teaching_admin/student_projection.cpp" ), {
        "hasKeyRecursive",
        "value.isArray()",
        "object.contains( key )",
        "contains() is not the boundary",
    } );
}

TEST_CASE( "verification parsing refuses foreign schema versions and negative depth budgets [F-S-verification-02-05 R1-_longtail-P3-05]",
           "[verification][w4-51]" )
{
    requireAll( readRepoText( "src/verification/report.cpp" ), {
        "unsupported report schema_version",
        "loaded.schemaVersion != kVerificationReportSchemaVersion",
    } );
    requireAll( readRepoText( "src/verification/verification_types.cpp" ), {
        "loaded.maxDepth < 0",
        "member 'max_depth' must be non-negative",
    } );
}

TEST_CASE( "artifact and reproducibility comparisons normalize authority ids and hex digests [F-S-verification-01-04]",
           "[verification][w4-51]" )
{
    requireAll( readRepoText( "src/verification/checks_artifact.cpp" ), {
        "normalizedAuthId",
        "std::toupper",
        "non-empty array of fact keys",
    } );
    requireAll( readRepoText( "src/verification/checks_reproducibility.cpp" ), {
        "lowerAscii",
        "lowerAscii( observed.digest ) == lowerAscii( declaredDigest )",
    } );
}

TEST_CASE( "cross output and relational numeric comparisons use the shared finite numeric contract [F-S-verification-01-03 R1-_longtail-P3-04]",
           "[verification][w4-51]" )
{
    requireAll( readRepoText( "src/verification/checks_cross_output.cpp" ), {
        "!numericSame( values[0], values[1], tolerance )",
    } );
    requireAll( readRepoText( "src/verification/checks_relational.cpp" ), {
        "combination_non_finite",
        "overflow their combination",
        "kNumericNotFinite",
    } );
}

TEST_CASE( "state consequence prose stays generic for non-SAR future vocabularies [F-S-verification-01-02]",
           "[verification][w4-51]" )
{
    requireAll( readRepoText( "src/verification/checks_state.cpp" ), {
        "sarDomains",
        "sarRadiometry",
        "not interchangeable with",
        "radiometric states are calibration contracts",
    } );
}

TEST_CASE( "oversized evidence cannot launder a computed verification failure into indeterminate [F-S-verification-01-05]",
           "[verification][w4-51]" )
{
    requireAll( readRepoText( "src/verification/check_runner.cpp" ), {
        "result.status == CheckStatus::Fail",
        "reason to erase a computed failure",
        "budget_exceeded",
        "evidence_bytes_exceeded",
    } );
}

TEST_CASE( "late outcome failure codes rederive replan classes [F-S-verification-02-04]",
           "[verification][w4-51]" )
{
    requireAll( readRepoText( "src/verification/check_runner.cpp" ), {
        "report.outcome.replanClasses.clear",
        "replanClassForCode( code )",
        "codes were added. Re-derive",
    } );
}

TEST_CASE( "empty verification reports render an explicit empty headline and duplicate ids keep every code [F-S-verification-02-03 R1-_longtail-P3-01 R1-_longtail-P3-02 R1-_longtail-P3-06]",
           "[verification][w4-51]" )
{
    requireAll( readRepoText( "src/verification/render_teaching.cpp" ), {
        "no verification evidence was recorded",
        "if ( emptyReport )",
    } );
    requireAll( readRepoText( "src/verification/report.cpp" ), {
        "Worst-wins above already folds every duplicate carrying this id",
        "addUniqueSorted( outcome.failureCodes, result.failureCode );",
    } );
}
