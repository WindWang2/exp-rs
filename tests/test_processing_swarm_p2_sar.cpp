// test_processing_swarm_p2_sar.cpp — regression case for the SAR speckle P2
// finding (issue #2160, goal-01 R5):
//   F-S-processing-05-02 — the streaming Lee/Kuan/Gamma-MAP kernels accept a
//                     negative noiseVariance: the weight term sqrt()s it (NaN)
//                     or pushes weights > 1, diverging from the full-frame
//                     kernels. The parameter surface must refuse it.
#include <catch2/catch_test_macros.hpp>
#include <catch2/matchers/catch_matchers_string.hpp>

#include "operators/framework/rs_operator_context.h"
#include "operators/framework/rs_operator_registry.h"

#include "processing/algorithms/image_enhancement_streaming.h"

#include <gdal_priv.h>

#include <QTemporaryDir>

#include <memory>
#include <vector>

using Catch::Matchers::ContainsSubstring;

namespace
{

bool createIntensityRaster( const QString &path )
{
    GDALAllRegister();
    GDALDriver *driver = GetGDALDriverManager()->GetDriverByName( "GTiff" );
    if ( !driver )
        return false;
    GDALDataset *ds = driver->Create( path.toUtf8().constData(), 16, 16, 1, GDT_Float32, nullptr );
    if ( !ds )
        return false;
    double gt[6] = { 0.0, 1.0, 0.0, 0.0, 0.0, -1.0 };
    ds->SetGeoTransform( gt );
    std::vector<float> values( 16 * 16, 0.5f );
    const bool ok = ds->GetRasterBand( 1 )->RasterIO( GF_Write, 0, 0, 16, 16, values.data(), 16,
                                                      16, GDT_Float32, 0, 0 ) == CE_None;
    GDALClose( ds );
    return ok;
}

} // namespace

TEST_CASE( "F-S-processing-05-02: negative noiseVariance is refused before filtering",
           "[processing][swarm_p2][sar]" )
{
    QTemporaryDir tmp;
    REQUIRE( tmp.isValid() );
    REQUIRE( createIntensityRaster( tmp.filePath( QStringLiteral( "intensity.tif" ) ) ) );

    auto op = sicnu::operators::RSOperatorRegistry::instance().create( "rs:sar_speckle" );
    REQUIRE( op != nullptr );

    Json::Value params( Json::objectValue );
    params["input"] = tmp.filePath( QStringLiteral( "intensity.tif" ) ).toStdString();
    params["output"] = tmp.filePath( QStringLiteral( "filtered.tif" ) ).toStdString();
    params["method"] = "lee";
    params["noiseVariance"] = -0.1;

    sicnu::operators::RSOperatorContext ctx;
    // Master behavior (red): the negative variance flows into sqrt() and the
    // filter emits NaN/garbage with success. Fixed: typed refusal.
    REQUIRE_THROWS_WITH( op->run( params, ctx ),
                         ContainsSubstring( "noiseVariance must be positive" ) );

    params["noiseVariance"] = 0.25;
    const Json::Value result = op->run( params, ctx );
    CHECK( !result.isNull() );
}

TEST_CASE( "F-S-processing-algorithms-05-02: streaming speckle kernels refuse a negative variance",
           "[processing][swarm_p2][sar]" )
{
    // The issue targets the STREAMING kernels specifically (full-frame kernels
    // already share the operator-side guard). A tile with a negative variance
    // must refuse before any weight math.
    GdalBlockStream::Tile tile; // default-constructed handle is enough:
    // the guard fires before the tile is read.
    std::vector<float> halo( 64, 1.0f );
    std::vector<float> core( 64, 0.0f );
    CHECK_THROWS_WITH( ImageEnhancementStreaming::speckleTileLee( tile, halo.data(), core.data(), 3, -0.2f ),
                       ContainsSubstring( "noiseVariance must be positive" ) );
    CHECK_THROWS_WITH( ImageEnhancementStreaming::speckleTileKuan( tile, halo.data(), core.data(), 3, -0.2f ),
                       ContainsSubstring( "noiseVariance must be positive" ) );
    CHECK_THROWS_WITH( ImageEnhancementStreaming::speckleTileGammaMap( tile, halo.data(), core.data(), 3, -0.2f ),
                       ContainsSubstring( "noiseVariance must be positive" ) );
}
