// tests/test_descriptor_outputs.cpp
//
// AlgorithmDescriptor 2.0: real input/output port extraction from operator
// schemas. Statistics-only, multi-output, array and string outputs must not be
// flattened into a single Raster "output" port.
#include <catch2/catch_approx.hpp>
#include <catch2/catch_test_macros.hpp>

#include "processing/framework/atomic_algorithm_adapter.h"
#include "processing/framework/algorithm_descriptor_validator.h"
#include "operators/rs/rs_segment_stats_operator.h"
#include "operators/rs/rs_endmember_extraction_operator.h"
#include "operators/rs/rs_spectral_index_operator.h"
#include "operators/rs/rs_change_detection_operator.h"
#include "operators/rs/rs_band_tools_operators.h"

using namespace sicnu::processing;
using namespace sicnu::operators;
using namespace sicnu::operators::rs;

TEST_CASE( "Descriptor parses real outputs from operator schema", "[processing][descriptor][outputs]" )
{
  SECTION( "statistics-only operator (segment_stats) exposes Table + Numeric outputs" )
  {
    auto op = std::make_unique<RsSegmentStatsOperator>();
    const AlgorithmDescriptor desc = AlgorithmDescriptorBuilder::buildFromRsOperator( *op );

    REQUIRE( !desc.outputs.empty() );
    REQUIRE( desc.outputs.size() >= 2 );

    const PortDescriptor *csvOut = nullptr;
    const PortDescriptor *segmentsOut = nullptr;
    for ( const auto &out : desc.outputs )
    {
      if ( out.name == "output" ) csvOut = &out;
      else if ( out.name == "segments" ) segmentsOut = &out;
    }

    REQUIRE( csvOut != nullptr );
    REQUIRE( csvOut->type == DataType::Table );
    REQUIRE( csvOut->fileFormat == "csv" );

    REQUIRE( segmentsOut != nullptr );
    REQUIRE( segmentsOut->type == DataType::Integer );
  }

  SECTION( "multi-method facade (change_detection) exposes numeric auxiliary outputs" )
  {
    auto op = std::make_unique<RsChangeDetectionOperator>();
    const AlgorithmDescriptor desc = AlgorithmDescriptorBuilder::buildFromRsOperator( *op );

    REQUIRE( desc.outputs.size() >= 4 );
    bool hasRaster = false;
    bool hasMean = false;
    bool hasChangedPixels = false;
    for ( const auto &out : desc.outputs )
    {
      if ( out.name == "output" ) hasRaster = ( out.type == DataType::Raster );
      else if ( out.name == "mean" ) hasMean = ( out.type == DataType::Numeric );
      else if ( out.name == "changedPixels" ) hasChangedPixels = ( out.type == DataType::Integer );
    }
    REQUIRE( hasRaster );
    REQUIRE( hasMean );
    REQUIRE( hasChangedPixels );
  }

  SECTION( "string auxiliary output (spectral_index) is not a raster" )
  {
    auto op = std::make_unique<RsSpectralIndexOperator>();
    const AlgorithmDescriptor desc = AlgorithmDescriptorBuilder::buildFromRsOperator( *op );

    REQUIRE( desc.outputs.size() >= 1 );
    bool hasIndexString = false;
    for ( const auto &out : desc.outputs )
      if ( out.name == "index" && out.type == DataType::String )
        hasIndexString = true;
    REQUIRE( hasIndexString );
  }

  SECTION( "output schema round-trips through toOutputSchema()" )
  {
    auto op = std::make_unique<RsSegmentStatsOperator>();
    const AlgorithmDescriptor desc = AlgorithmDescriptorBuilder::buildFromRsOperator( *op );
    const Json::Value outSchema = desc.toOutputSchema();

    REQUIRE( outSchema.isObject() );
    REQUIRE( outSchema["properties"].isObject() );
    REQUIRE( outSchema["properties"].isMember( "output" ) );
    REQUIRE( outSchema["properties"]["output"].isMember( "x-ui-type" ) );
    REQUIRE( outSchema["properties"]["output"]["x-ui-type"].asString() == "table" );
  }
}

TEST_CASE( "Descriptor input ports carry type/range/array constraints", "[processing][descriptor][inputs]" )
{
  SECTION( "enum parameters are typed as Enum with options" )
  {
    auto op = std::make_unique<RsChangeDetectionOperator>();
    const AlgorithmDescriptor desc = AlgorithmDescriptorBuilder::buildFromRsOperator( *op );

    const PortDescriptor *method = nullptr;
    for ( const auto &in : desc.inputs )
      if ( in.name == "method" ) method = &in;
    REQUIRE( method != nullptr );
    REQUIRE( method->type == DataType::Enum );
    REQUIRE( !method->enumOptions.empty() );
    REQUIRE( std::find( method->enumOptions.begin(), method->enumOptions.end(), "mad" )
             != method->enumOptions.end() );
  }

  SECTION( "numeric range constraints survive into the JSON schema" )
  {
    // RsContrastStretchOperator declares clipPercent with setRange(0.0, 50.0)
    // — one of the few rs: schemas carrying a machine-readable range. Pin the
    // whole propagation chain, not just key presence: schema minimum/maximum
    // must reach BOTH the PortDescriptor (hasMinimum/minimum) and the emitted
    // input schema. (change_detection's percentile was the original probe but
    // declares no range at all, so nothing about constraint propagation could
    // ever fail there.)
    auto op = std::make_unique<RsContrastStretchOperator>();
    const AlgorithmDescriptor desc = AlgorithmDescriptorBuilder::buildFromRsOperator( *op );

    const PortDescriptor *clipPercent = nullptr;
    for ( const auto &in : desc.inputs )
      if ( in.name == "clipPercent" ) clipPercent = &in;
    REQUIRE( clipPercent != nullptr );
    REQUIRE( clipPercent->hasMinimum );
    REQUIRE( clipPercent->hasMaximum );
    CHECK( clipPercent->minimum == Catch::Approx( 0.0 ) );
    CHECK( clipPercent->maximum == Catch::Approx( 50.0 ) );

    const Json::Value inputSchema = desc.toInputSchema();
    REQUIRE( inputSchema["properties"].isMember( "clipPercent" ) );
    CHECK( inputSchema["properties"]["clipPercent"]["minimum"].asDouble() == Catch::Approx( 0.0 ) );
    CHECK( inputSchema["properties"]["clipPercent"]["maximum"].asDouble() == Catch::Approx( 50.0 ) );

    // The percentile port stays present on the change_detection descriptor
    // (the pre-strengthening probe), and the day its schema declares the
    // documented 0-100 range this block should grow minimum/maximum pins here.
    auto changeOp = std::make_unique<RsChangeDetectionOperator>();
    const AlgorithmDescriptor changeDesc = AlgorithmDescriptorBuilder::buildFromRsOperator( *changeOp );
    const Json::Value changeSchema = changeDesc.toInputSchema();
    REQUIRE( changeSchema["properties"].isMember( "percentile" ) );
  }
}

TEST_CASE( "Task-family vocabulary accepts families in descriptor/sidecar use",
           "[processing][descriptor][taskfamily]" )
{
  // Minimal descriptor: identity plus the agent task family under test. All
  // other validator checks stay in their default (passing) state.
  auto probe = []( const char *family )
  {
    AlgorithmDescriptor desc;
    desc.id = "rs:vocab_probe";
    desc.agentMetadata.taskFamily = family;
    return AlgorithmDescriptorValidator::validateDescriptor( desc, false );
  };

  SECTION( "canonical families used by shipped descriptors validate" )
  {
    for ( const char *family : { "sar-insar", "raster_cleanup", "target-detection",
                                 "conversion", "texture-analysis", "change-detection" } )
    {
      const auto report = probe( family );
      INFO( "family: " << family );
      for ( const auto &issue : report.issues )
        INFO( "issue: " << issue.message );
      REQUIRE( report.ok );
    }
  }

  SECTION( "spelling-twin aliases normalize to their canonical family" )
  {
    REQUIRE( probe( "change_detection" ).ok );   // -> change-detection
    REQUIRE( probe( "raster-cleanup" ).ok );     // -> raster_cleanup
    REQUIRE( probe( "CHANGE-DETECTION" ).ok );   // case-folded lookup
  }

  SECTION( "unknown junk families stay rejected (closed vocabulary)" )
  {
    // Misspelled and never used by any descriptor/sidecar: still fail-closed.
    REQUIRE_FALSE( probe( "clsasification" ).ok );
  }
}
