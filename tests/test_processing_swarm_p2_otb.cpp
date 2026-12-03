// test_processing_swarm_p2_otb.cpp — regression cases for the OTB wrapper
// declaration P2 findings (issue #2160, goal-01 R3):
//   F-S-processing-11-03 — gray-scale morphological and Haralick wrappers
//                     read -channel / -minsize from CHANNEL and
//                     MIN_REGION_SIZE parameters they never declare; GUI
//                     users cannot configure them.
//   F-S-processing-11-04 — otb_multi_resolution_pyramid advertises a METHOD
//                     (resampling) choice it never forwards, while its
//                     -sfactor comes from an undeclared SFACTOR.
//   F-S-processing-11-06 — otb_concatenate_images declares a single-layer
//                     RasterLayer INPUT while buildArgs consumes a LIST, so
//                     the GUI can only pick one image and the "concatenate"
//                     returns the input verbatim.
#include <catch2/catch_test_macros.hpp>

#include "processing/providers/otb_tools/algorithms/otb_concatenate_images.h"
#include "processing/providers/otb_tools/algorithms/otb_gray_scale_morphological.h"
#include "processing/providers/otb_tools/algorithms/otb_haralick_texture.h"
#include "processing/providers/otb_tools/algorithms/otb_lsms.h"
#include "processing/providers/otb_tools/algorithms/otb_multi_resolution_pyramid.h"
#include "processing/providers/otb_tools/algorithms/otb_radiometric_indices.h"

#include <QStringList>

#include <processing/qgsprocessingparameters.h>

namespace
{

bool hasParameter( const QgsProcessingAlgorithm &algorithm, const QString &name )
{
    for ( const QgsProcessingParameterDefinition *def : algorithm.parameterDefinitions() )
        if ( def->name() == name )
            return true;
    return false;
}

} // namespace

TEST_CASE( "F-S-processing-11-03: wrappers declare every parameter buildArgs consumes",
           "[processing][swarm_p2][otb]" )
{
    // gray-scale morphology reads -channel from CHANNEL.
    OtbGrayScaleMorphologicalAlgorithm morph;
    morph.initAlgorithm();
    CHECK( hasParameter( morph, QStringLiteral( "CHANNEL" ) ) );

    // Haralick texture reads -channel from CHANNEL.
    OtbHaralickTextureAlgorithm haralick;
    haralick.initAlgorithm();
    CHECK( hasParameter( haralick, QStringLiteral( "CHANNEL" ) ) );

    // LSMS reads -minsize from MIN_REGION_SIZE.
    OtbLsmsAlgorithm lsms;
    lsms.initAlgorithm();
    CHECK( hasParameter( lsms, QStringLiteral( "MIN_REGION_SIZE" ) ) );
}

TEST_CASE( "F-S-processing-11-04: mrp declares SFACTOR and stops advertising a dead METHOD",
           "[processing][swarm_p2][otb]" )
{
    OtbMultiResolutionPyramidAlgorithm mrp;
    mrp.initAlgorithm();
    CHECK( hasParameter( mrp, QStringLiteral( "SFACTOR" ) ) );
    // Master behavior (red): METHOD is declared but never reaches the args —
    // the user's resampling choice is silently dropped. Fixed: the dead
    // choice is gone (the OTB application exposes no resampling method).
    CHECK_FALSE( hasParameter( mrp, QStringLiteral( "METHOD" ) ) );
}

TEST_CASE( "F-S-processing-11-06: concatenate declares a multi-layer INPUT",
           "[processing][swarm_p2][otb]" )
{
    OtbConcatenateImagesAlgorithm concat;
    concat.initAlgorithm();
    const QgsProcessingParameterDefinition *input = nullptr;
    for ( const QgsProcessingParameterDefinition *def : concat.parameterDefinitions() )
        if ( def->name() == QStringLiteral( "INPUT" ) )
            input = def;
    REQUIRE( input != nullptr );

    // Master behavior (red): INPUT is a QgsProcessingParameterRasterLayer, so
    // the GUI can select exactly one raster while buildArgs expects a list.
    CHECK( dynamic_cast<const QgsProcessingParameterMultipleLayers *>( input ) != nullptr );
}

TEST_CASE( "F-S-processing-11-02: radiometric indices declare the band mapping parameters",
           "[processing][swarm_p2][otb]" )
{
    OtbRadiometricIndicesAlgorithm indices;
    indices.initAlgorithm();
    // Master behavior (red): BLUE_CHANNEL..MIR_CHANNEL are consumed by
    // buildArgs but never declared — the 1..5 band order is forced.
    for ( const char *name : { "BLUE_CHANNEL", "GREEN_CHANNEL", "RED_CHANNEL", "NIR_CHANNEL",
                              "MIR_CHANNEL" } )
        CHECK( hasParameter( indices, QString::fromLatin1( name ) ) );
}
