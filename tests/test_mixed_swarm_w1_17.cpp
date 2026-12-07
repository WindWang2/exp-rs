// tests/test_mixed_swarm_w1_17.cpp
//
// Regression corpus for code-review cluster W1-17 (faultlab/geospatial).
// The guard/resampling-policy wiring is exercised through the pure seams;
// the staged-close error path needs a failing GDAL driver and is covered by
// the code review + the existing convert suites' happy paths.

#include <catch2/catch_test_macros.hpp>

#include "faultlab/fault_transforms.h"
#include "geospatial/common.h"
#include "geospatial/crs/grid_descriptor.h"

#include <limits>

using namespace sicnu::faultlab;

namespace
{

FaultGrid gridWithRole( const std::string &role,
                        const std::vector<double> &samples )
{
    FaultGrid grid;
    grid.width = static_cast<int>( samples.size() );
    grid.height = 1;
    grid.hasNoData = true;
    grid.noDataValue = -9999.0;
    BandSpec band;
    band.role = role;
    band.samples = samples;
    grid.bands.push_back( band );
    return grid;
}

} // namespace

TEST_CASE( "Fault transforms refuse identity and empty-target no-ops [F-S-faultlab-01-01]",
           "[faultlab][swarm_w1_17]" )
{
    FaultGrid grid = gridWithRole( "red", { 1.0, 2.0, 3.0 } );

    FaultSpec identity;
    identity.familyId = "wrong_scale_offset";
    identity.params["role"] = "red";
    identity.params["gain"] = 1.0;
    const FaultOutcome noop = applyFault( grid, identity );
    CHECK_FALSE( noop.ok );
    REQUIRE( noop.firstError() != nullptr );
    CHECK( noop.firstError()->code == "faultlab.fault_unsupported_params" );

    FaultSpec realFault = identity;
    realFault.params["gain"] = 2.0;
    const FaultOutcome applied = applyFault( grid, realFault );
    CHECK( applied.ok );
    CHECK( applied.mutations == 3 );

    // No NaN sample: nothing for nodata_as_data to convert.
    FaultGrid finite = gridWithRole( "red", { 1.0, 2.0 } );
    FaultSpec nodata;
    nodata.familyId = "nodata_as_data";
    const FaultOutcome empty = applyFault( finite, nodata );
    CHECK_FALSE( empty.ok );
    REQUIRE( empty.firstError() != nullptr );
    CHECK( empty.firstError()->code == "faultlab.fault_unsafe_target" );

    FaultGrid withNan = gridWithRole( "red", { 1.0, std::numeric_limits<double>::quiet_NaN() } );
    const FaultOutcome converted = applyFault( withNan, nodata );
    CHECK( converted.ok );
    CHECK( converted.mutations == 1 );
}

TEST_CASE( "Resampling policy refuses interpolation for categorical rasters "
           "[F-S-geospatial-02-09]",
           "[geospatial][resampling][swarm_w1_17]" )
{
    sicnu::geo::RasterMetadata categorical;
    sicnu::geo::BandInfo band;
    band.colorInterpretation = "Palette";
    categorical.bands.push_back( band );

    try
    {
        sicnu::geo::checkResamplingPolicy( categorical, "bilinear" );
        FAIL( "categorical + bilinear must throw" );
    }
    catch ( const sicnu::geo::GeoError &error )
    {
        CHECK( error.code() == sicnu::geo::ErrorCode::FidelityLoss );
    }

    // Class-safe kernels and continuous sources pass.
    CHECK_NOTHROW( sicnu::geo::checkResamplingPolicy( categorical, "near" ) );

    sicnu::geo::RasterMetadata continuous;
    sicnu::geo::BandInfo floatBand;
    floatBand.dtype = "Float32";
    continuous.bands.push_back( floatBand );
    CHECK_NOTHROW( sicnu::geo::checkResamplingPolicy( continuous, "bilinear" ) );
}
