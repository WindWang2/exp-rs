/***************************************************************************
  tests/test_processing_swarm_w1_42.cpp — Cluster W1-42 regression cases.

  This cluster's cited files are owned by other clusters (or are vendored
  QGIS paths absent from this tree). These cases pin the repairs that are
  observable from public seams:
    * the Haralick wrapper declares TEXTURE and forwards -texture (W1-35);
    * the morphology open/close/erodeN/dilateN entry points reject an aliased
      mask/scratch pair instead of issuing an overlapping memcpy.
 ***************************************************************************/

#include <catch2/catch_test_macros.hpp>

#include "processing/providers/otb_tools/algorithms/otb_haralick_texture.h"
#include "processing/algorithms/primitives/morphology.h"

#include <QString>
#include <QStringList>
#include <QVariantMap>

#include <cstdint>
#include <vector>

namespace
{

class TestableHaralick : public OtbHaralickTextureAlgorithm
{
  public:
    QStringList testBuildArgs( const QVariantMap &parameters )
    {
        QgsProcessingContext context;
        return buildArgs( parameters, context, nullptr );
    }
};

} // namespace

TEST_CASE( "the Haralick wrapper declares TEXTURE and forwards -texture",
           "[mixed][w1_42][otb]" )
{
    OtbHaralickTextureAlgorithm algorithm;
    algorithm.initAlgorithm();
    bool sawTexture = false;
    for ( const auto *parameter : algorithm.parameterDefinitions() )
        if ( parameter->name() == QStringLiteral( "TEXTURE" ) )
            sawTexture = true;
    CHECK( sawTexture );

    TestableHaralick exposer;
    QVariantMap parameters;
    parameters["INPUT"] = QStringLiteral( "/tmp/in.tif" );
    parameters["OUTPUT"] = QStringLiteral( "/tmp/out.tif" );
    parameters["TEXTURE"] = 1; // advanced
    const QStringList args = exposer.testBuildArgs( parameters );
    const int index = args.indexOf( QStringLiteral( "-texture" ) );
    REQUIRE( index >= 0 );
    REQUIRE( index + 1 < args.size() );
    CHECK( args.at( index + 1 ) == QStringLiteral( "advanced" ) );
}

TEST_CASE( "morphology kernels reject an aliased scratch buffer",
           "[mixed][w1_42][morphology]" )
{
    using namespace sicnu::rs::primitives;
    constexpr int w = 8;
    constexpr int h = 8;
    std::vector<uint8_t> buffer( static_cast<std::size_t>( w ) * h, 7 );
    const std::vector<uint8_t> original = buffer;

    // mask == scratch must be refused (false / no-op), never memcpy a buffer
    // onto itself.
    CHECK_FALSE( erodeN( buffer.data(), buffer.data(), w, h, 1, Connectivity::Four ) );
    CHECK_FALSE( dilateN( buffer.data(), buffer.data(), w, h, 1, Connectivity::Four ) );
    open( buffer.data(), buffer.data(), w, h, Connectivity::Four );
    close( buffer.data(), buffer.data(), w, h, Connectivity::Four );

    CHECK( buffer == original );
}
